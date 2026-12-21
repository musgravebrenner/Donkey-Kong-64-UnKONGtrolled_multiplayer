# Splitscreen architecture — why the bugs exist

This document explains the *shape* of every remaining problem in this fork, so that a new
investigation starts from the right model instead of re-deriving it. If you are diagnosing a
specific symptom, start with [DEBUGGING_PLAYBOOK.md](DEBUGGING_PLAYBOOK.md) and come back here for
the underlying reason.

---

## The one idea that explains almost everything

DK64's Adventure code keeps **"the player's current interaction" in single global variables**,
because on these maps there was only ever one player. Kong Battle exercises a different, already
multiplayer-aware path — which is exactly why Kong Battle works and Adventure does not.

So the recurring bug shape is:

> The game does the right thing for player 1 (because vanilla *means* player 1 wherever it says
> "the player") and something wrong, stale, or shared for players 2-4.

This has a direct practical consequence: **there is rarely a central fix.** Each site has to resolve
its own owner. Read on for the two proven instances and the one attempt at a central fix that had
to be reverted.

---

## Shared state, catalogued

### 1. `gPlayerPointer` is permanently player 1

Written in exactly **one** place in the entire game:

```c
if (i == 0) { gPlayerPointer = gCurrentPlayer; }   // code_CC800.c:143-145
```

So every one of its uses means "player 1". `gCurrentPlayer`, by contrast, *is* reassigned per player
by `func_global_asm_8067B100` (`code_7CA80.c:1353`), which `func_global_asm_80678BBC` calls at the
top of every **player** actor's tick (gated on `interactable & 1`, `code_7CA80.c:489-493`).

`mods/dk64_splitscreen_main_game/tools/gplayerpointer_sweep.py` classifies every use on
splitscreen-reachable maps: **406 uses across 105 functions** — 59 player-context, 164
actor-behaviour, 98 mixed, 85 unclear.

> **A central fix was tried and reverted. Do not retry it.**
> Setting `gPlayerPointer = gCurrentPlayer` inside `func_global_asm_8067B100` looks ideal and breaks
> the game. Actors tick *after* players within a frame, so it leaves the last player latched for the
> whole actor pass. The per-frame callback runs at the **top** of the frame
> (`boot_logos_patches.c:308`), so it cannot reset the value between the two passes. Observed
> result: player 1's bananaport broke (it had worked *precisely because* the value was player 1),
> and player 2 got stuck in the Tag Barrel.

Sites in actor-behaviour context must each resolve their own owner. Several already have one
available — the camera actor carries `CaaD->unkFB`, which is what fixed the analog camera.

`SS_INV_GPLAYER_P0` watches this: if `gPlayerPointer` ever stops equalling player 0's Actor, all 406
call sites silently changed meaning.

### 2. Pads are MESSAGES addressed to one actor — not a shared record

*Rewritten 2026-10-26. The earlier version of this section ("one record, filled and then spent by
whoever asks first") was wrong, and the measurement it rested on came from a probe that covered
only one of the consumer's two callers.*

`D_global_asm_807FBB70` is a single global, but it is **not** where pads are shared. A pad is
delivered as an interaction message queued on one specific actor:

```
prop-script opcode 0x49 / Monkey Smash pad fn
  -> func_global_asm_8067ABC0(NULL, player, type, ...)      code_7CA80.c
     -> func_global_asm_80679200(player, NULL, 0x800000, type, payload)   queue on THAT actor
each actor's own tick: func_global_asm_806794EC drains ITS queue into D_global_asm_807FBB70
  -> action dispatch -> func_global_asm_806E56EC reads it -> setAction(0x1C | 0x1E)
```

So the record is effectively per actor, and a pad works for exactly the player the message was
addressed to. The whole bananaport bug is **who the message is addressed to**.

Only two functions in the game send a pad message, and they are the Monkey Smash / Adventure
contrast in its purest form:

| Mode | Sender | Addressee |
|---|---|---|
| Monkey Smash (type 9) | `func_global_asm_8064BD2C` (`propScripts.c:2308`) | asks `func_global_asm_8064BCB0` who has `locked_to_pad == 1 && unk10C == pad && unk10E == sub-id` |
| Adventure (type 5) | opcode `0x49` in `func_global_asm_8063FA48` (`code_42630.c:1754`) | `character_change_array[0]`, hardcoded |

Pad types: type 9 → `setAction(0x1E)` → `806EE700` (`control_state 0x54`); type 5 →
`setAction(0x1C)` → `806EE660` (`control_state 0x52`). Indices read from
`action_initiation_function_list` in the ROM (vram `0x80752C70`).

### 3. The bananaport emitter — and why the first identity fix never matched

`0x49` hardcodes player 0 (`lw $a1, 0x4($t9)` at `0x8064156C`, no index scaling). The first fix
(`us.toml` hook at `0x80641578`) re-ran the Monkey Smash identity test against **the object whose
script is running**. Every offset in it is right. The object is wrong: in the Sep 26 capture all 9
emissions came from object **19** while the player on the bananaport read `padid=21`. Nobody ever
stands on 19, so the test matched no one — player 1 included.

Hypothesis of 2026-10-26, **disproven the same day** (the `0x01(20,0,0)` capture in `us.toml`
replaced it with the state write described below): the warp block on 19 is gated by condition
`0x31`, which reads another object's script state via the slot table `D_global_asm_807F6240`
(`s16[600]`). The hook now also matches players standing on any object a `0x31` condition in the
block points at, and logs the block's conditions once per object per map (`ev=propblock`), so the
log states the trigger chain outright. The block is readable because the runner
`func_global_asm_8063E0D4` keeps it in `$s2` and `8063FA48` never writes `$s2`.

**The pad pair is a state machine, and it assumed one player (2026-12-18).** The scripts of all
ten DK Isles pads, dumped whole, are the same apart from ids, flags and partner slot (listed at
`ss_bp_arm_override`, `src/game/recomp_api.cpp`). A player locked on pad A, with A in state 1,
makes A's script write 20 **directly** into partner B's state (`0x05` -> `806418E8`, every frame).
B in state 20 mails the warp to that player and drops to 0, then back to 1. With a Kong waiting on
19, pad 19 re-armed 21 every frame. Pad 21 ticks first, so it began every run in state 20 and never
in state 1, which meant it could not arm 19 for a second Kong standing on 21: that Kong's Z was a
crouch (`coop_bananaport_stacked`). Two fixes, Adventure co-op only:

- **The `8063EA14` entry hook** lets the block that arms the partner treat state 20 as 1. It
  recognises the block by its `0x05(slot, 20, 0)` execution, so no other script's state test
  changes. Both pads of a pair can then be armed at once, each for the Kong on the other.
- **The `0x80641578` routing hook** ranks the links. A linked pad beats the emitter itself
  unless the gating block asks for a player on the emitter (`0x02`/`0x0D`). Without that, the
  Kong waiting on 19 received 19's own warp. A type-5 warp also goes to every other player in
  the top tier (`ev=padwarp_also`), because each actor drains its message queue every tick and
  the Z handler reads it only on the press frame. Two Kongs sharing a pad therefore each get it.

Measured: `coop_bananaport`, `_stacked` and `_shared` pass in 1P-4P. Every warp starts 3 ticks
after Z, and the waiting Kongs move 0 units.

Other prop-script sites that also mean "player 1" and are worth checking against Funky/Cranky and
the Tag Barrel: opcode sending `0x400000` (`code_42630.c:1638`), and conditions `0x19 0x1A 0x1B
0x26 0x27 0x30 0x33 0x35 0x39 0x3C`, which read `gPlayerPointer` or `character_change_array[0]`.

### 4. Other shared state

| What | Where | Consequence |
|---|---|---|
| `getFlagBlockAddress` scratch buffer | `code_*` | Flag reads/writes collide; patched mod-side, gated on map |
| `PlayerProgress D_global_asm_807FC950[4]` | `variables.h:45` | Inventory. Deliberately forced to record 0 so inventory is *shared* — `SS_INV_MELON_PARITY` watches for it drifting |
| `not_in_zone` per trigger | `triggers.c:247-289` | ORed over all players then collapsed; a Kong parked on a foreign door's pad kills that entrance for everyone |
| `global_properties_bitfield` bit `0x400` | cleared only in `func_global_asm_806C90C4` | Gates every map-changing loading-zone message except `0xB` (back to the level's lobby, `D_80744700`), and nothing outside the loading-zone controller: a prop script's `0x8D` (leave the level) ignores it. Runs per player with clear-then-maybe-set, so the last player's exit can latch it |
| `D_global_asm_807FD710` | autowalk completion test | Last-writer-wins, so it holds the *last* player's Kong |
| `cc_player_index` | `0x807FC929` | Only valid during the player pass; **stale during actor ticks**. Using it in actor context is a recurring mistake |
| Segment-2 camera block `Struct805FD088` (`D_2000000` persp, `D_2000200` view) | filled ONCE per frame from `character_change_array[0]` (code_450.c:658-678) | Anything projecting through it drew player 1's view inside player 2's viewport - the Isles waterfall streak (`80697230`) and critters/butterflies (`func_critter_800257D4`). Fixed 2026-10-26: `8062C29C` patched (patches_main.c) to re-point segment 2 per viewport at a copy with that player's `unk88`/`unk8` (`ss_seg2_per_viewport`, patches_ui.c). **User-confirmed fixed 2026-10-26** |
| Fluid latch `GlobalASMStruct58.unk4C` + scissor `unk40..46` | `8065F614` clears per **frame**; `8065F678` skips if `& 1` | Only the first viewport that sees a fluid computes its clip rect; later viewports drew with it. Fixed 2026-10-26 in the `8065FD88` patch (`patches_matrix.c`) by re-emitting the current viewport's `unk270` scissor |
| Screen-space weather/spray overlay `D_global_asm_807550E0` | one particle pool; drawn once by `8068C20C(dl,1)` after the viewport loop | Full-screen, driven by player 1's camera (`8070FA58` drift, `D_global_asm_807FDA1E` slant, `D_global_asm_807F5D10`); showed across every viewport. Clipped to player 1's viewport 2026-10-26; player 2 gets no spray (per-player weather not attempted) |

**A second class beside "means player 1": once-per-frame latches.** Some per-object work is
guarded by a flag cleared at frame start rather than per viewport, so the first viewport's camera
wins for the whole frame. Look for `unk4C`-style "already processed" bits whenever an effect
depends on *which* viewport sees it first. The render loop (`func_global_asm_8062BF24`) calls
`8062C1C0` once, then `8062C29C` per player in ascending order, then `8062C22C` once.

---

## 5. Open investigations, written up in full (2026-11-01)

### Japes tunnel goes dark for the player inside

**Symptom (user, 3P):** player 1 walks into the tunnel past the shadow line near bananaport 4. Their
screen goes dark (not black: they can still move) and stays dark while inside. The other screens
are unaffected.

**Established by measurement:**
- The map *is* drawn in that viewport the whole time (`ev=chunkdraw n` = 5-11 chunks), so this is
  not culling or geometry.
- The tunnel chunks (8, and 18 elsewhere) have a constant chunk light of 0.298 for the whole visit;
  outdoor chunks read 1.0. The value is **built into the map**: `func_global_asm_8062F050` sets every
  chunk to 1.0 at load and then `func_global_asm_80650ECC` applies the map's per-chunk values. It
  is not a fade. The fade machinery (trigger actions `0xE`/`0x10` to the loading-zone controller,
  `func_global_asm_8068AD7C` -> `80659F7C`) never fired: only six triggers fired all session, none of
  them lighting.
- So in single player too, the tunnel is lit by **dynamic light**: torches, plus a light the camera
  carries in dark areas (`func_global_asm_8068BA2C`, when its camera's `CaaD->unkAC & 1`).

**Suspects (single-player assumptions found, not yet tied to the symptom):**
- `func_global_asm_8068BA2C` creates the camera-carried light from `character_change_array[0]`'s
  eye/at, player 1's camera, whichever player's camera asked for it. For player 1 that is
  correct, which is why this is a suspect for players 2-3 rather than the cause of player 1's
  darkness.
- Dynamic lights are a single per-frame list (`D_807F7500`, count `D_80748300`). If they are applied
  relative to one camera, or consumed by the first viewport, the other viewports would draw unlit.

**Measured 2026-11-01 (second run):** `camlight=0 dark=0` everywhere, torch lights present (4-12),
chunk 8 still 0.298 with player 1 inside, while chunk 14 rose 0.240 -> 0.528 over time (prop-script
opcode `0x57` steps the light of the chunk opcode `0x62` names, `code_42630.c:1231-1268`).
**Found:** the actor dynamic-light pass `8065A884` is skipped entirely with three or more players
(`cc_number_of_players < 3`, Kong Battle's performance limit), so in 3P nothing in a dark area is
lit by its torches. Lifted for Adventure splitscreen (`patches_main.c`). It cannot be the whole
story, though, because the same darkness was reported in 2P (2026-10-26). The probe now also logs in
**single player** on Japes; a 1P walk through the tunnel is the baseline still needed.

**Earlier plan:** `ev=chunkdraw` records, per viewport, `camlight` (camera light on),
`dark` (player's dark-area flag, `PaaD->unk1F0 & 0x04000000`) and `lights` (dynamic lights queued).
Comparing player 1 inside against a single-player walk through the same tunnel decides between the
suspects.

### Troff 'n' Scoff (hippo) feeding pad does nothing

**Symptom (user):** standing on the pad in front of Scoff does not feed him bananas, so the boss door
cannot be opened.

**Established:**
- Scoff's behaviour (`func_global_asm_806BE09C`) is entirely player 1. The feed amount comes from
  player 1's banana counter, the feeding credits `current_character_index[0]`, and the camera is
  `gPlayerPointer`'s. A `us.toml` entry/exit hook now makes the player nearest Scoff "player 1" for
  his tick.
- Feeding starts only when Scoff's own message queue holds a type-3 message with value 1
  (`func_global_asm_806BDD90`).
- In the 2026-11-01 run, player 1 (DK, whose Japes bananas were in the save) stood on the pad
  (`lock=1 padid=0`, map 42) and **nothing was fed**. No zone trigger fired on map 42 at all. With
  player 1 nearest, the hook runs vanilla, so the failure is **upstream of the feeding code**: either
  the type-3 message never reached Scoff, or the count he would feed from read 0.
- Players 2-4's bananas were going into unsaved records until the record-0 redirect (2026-11-01);
  that is fixed (`ev=bananas`: rec1-3 stay 0).

**Measured 2026-11-01 (second run):** across ~6300 hippo ticks on map 42 his message queue was
always empty (`ev=hippo msgs=0`), while the count he would feed from was there (`cb=38` with DK
nearest). **The feed request is never sent.** It is a zone trigger's type-3 message (the only
type-3 sender is the trigger dispatcher, `triggers.c:209-230`), and no zone fired on map 42 at
all. **Next:** `ev=trigtick` (zone checks per map, heartbeat) says whether zones are checked on map 42
at all, and `ev=trigmiss` (first frame a player is inside a zone that does NOT fire) gives the
refusal reason - `active`, the `not_in_zone` edge, or the map condition `807318AC`.

**Cause found (2026-11-01, third run):** the earlier "only type-3 sender is the trigger dispatcher"
was wrong; the pad is a prop script (map 42, prop 0). `ev=propcond` (us.toml hook on
`func_global_asm_8063EA14` at `0x8063FA1C`) showed its feed block gated by `0x0D(2)` (a player is
locked to this pad) = 1, `0x01(1)` (pad idle) = 1, and `0x06(9)` = **0**, with player 1 and player 3
each standing on it. `0x06` dispatches through `D_global_asm_80748048` (read from the decompressed
ROM); entry 9 is `func_global_asm_8064F358` ("has coloured bananas for this level"), which reads
`PlayerProgress[cc_player_index]` and `current_character_index[cc_player_index]`, not the player on
the pad, while co-op bananas live in record 0. Patched in `patches_ui.c` to read record 0 with the
Kong of the player on the pad. In single player the same probe shows the pad advancing to state 2.

**First probe:** `ev=hippo`, logged from Scoff's entry hook on any message or state change and
every 300 ticks. It gives the queued message count with the first message's type and value, the
chosen player, the banana count he would feed from (`cb`), and his control state. `msgs=0` while a
player stands on the pad means the pad never sends; `type0=3 val0=1` with `cb=0` means the count is
being read from the wrong place.


**Resolved 2026-12-18, by automated play-test** (`coop_scoff_feed`, `coop_scoff_feed_crowd`,
AUTOTEST.md). The 2026-11-01 patch to the pad's banana test was right but not enough. The
map-42 script dump shows the pad's sequence. Block 2 fires when a Kong is locked on it in state 1
and `0x06(9)` passes; it runs execution `0x19` (the feeding pose, `setAction(71)`) and starts a
10-tick timer. Block 3 then sends Scoff the feed request (`0x59`). Two more player-1 assumptions
sat on that path:

- **Scoff's feeder was the player nearest him.** The feed amount and the Kong credited both come
  from that player (the `806BE09C` entry hook). With DK locked on the pad 229 units from Scoff and
  Diddy standing 70 from him, Scoff ate Diddy's 3 bananas and DK kept his. On Diddy's own turn he
  had none left, so the pad never fired. This matches the user's "still only works for player 1".
  The feeder is now the player on the pad, latched for the whole feed (`ss_scoff_feeder`). A
  lock-only test was not enough: the pose unlocks the Kong, and the request arrives 11 ticks
  later, when nobody is locked. So "on the pad" also means `unk10C == 0` while in the pose
  (`0x6C`).
- **The feeding pose went to player 1.** Execution `0x19` is `setAction(args[0], NULL, 0)`, and
  index 0 is hardcoded. On player 2's turn, player 1 was frozen in `0x6C` for 201 ticks wherever
  they stood, and player 2 never posed. A marker on that `jal` (`0x8064108C`) plus `setAction`'s
  entry hook now re-address it to the player standing on the prop (`ev=propaction`). The fix
  covers every prop script that uses `0x19`, not just this pad.

With several Kongs on the pad, the pad's banana test (`8064F358`), the pose and the feeder all
pick the first locked Kong that holds bananas for the level. That case has not been tested.
---

## 6. Sound and controls in co-op: why they differ from single player (2026-11-24/25)

A sweep for "sound and controls feel different in co-op" found three causes behind almost every
item. It ran 10 investigators and 7 adversarial verifiers over every function that reads
`cc_number_of_players`, the arena bit, input state, or plays a sound tied to a player, and the
headline items were re-read against RecompiledFuncs. The full machine-readable findings were
temporary (a session scratchpad), so this section is the record.

1. **Kong Battle rules switched on in Adventure.** The mod forces `cc_number_of_players >= 2`
   and ORs the arena bit `0x04000000` into `D_global_asm_807FBB64`. Vanilla reads both as "this
   is a versus match". This is the same class as the no-weapons (`80714608`) and
   10-hits-per-melon (`8070943C`) fixes.
2. **"The listener" and "the player" mean player 1.** Some code reads `character_change_array[0]`,
   `gPlayerPointer`, `current_character_index[0]`, `D_807ECD58` or `newly_pressed_input_copy`.
3. **Stale current-player state outside the player pass**, the same trap as `cc_player_index`
   (§4): `gCurrentPlayer` / `extra_player_info_pointer` read in an actor or camera tick.

**Do not remove the arena bit to fix class 1.** The co-op death paths rely on it (status table,
"Co-op death"). Make each reader ignore it in Adventure instead. The predicate is
`ss_adventure_splitscreen()` in patches, and `ss_adv_split(rdram)` (`src/game/recomp_api.cpp`) in
`us.toml` hooks. Both mean 2+ players, Adventure mode, and not a Kong Battle arena (maps 107, 109,
190, 192), so Kong Battle keeps its vanilla rules as the working baseline.

### The listener model (sound)

| Sound | Who it is measured from | Status |
|---|---|---|
| One-shots (`playSoundAtPosition`, `0x806086CC`) | Nearest player's camera, for volume AND pan; the elevation cut only with 1 player (`0x80608A50`) | Vanilla multiplayer design, kept |
| Kong voices (`80609B80`) | The player's own camera | Correct |
| Looping / attached emitters (`80603340` -> `80602E6C`) | Was player 1's camera only | **Fixed**: nearest camera (`patches_ui.c`) |
| Room ambience gate (`80664044`) | Was player 1's chunk only | **Fixed**: any player's chunk |
| Music zones, region songs (`80603450`, `80602498`), global echo `D_8077058E` | Player 1's camera | **By decision** (user, 2026-11-25): one shared music bus, player 1 leads |
| Underwater muffle/reverb (tail of `806057F8`) | Player 1's camera, and gated off with 2+ players | **Gate fixed**; follows player 1 like the music |

A correction for anyone re-reading old notes: the stereo pan is NOT dropped with 2+ players. It is
computed from the nearest camera, and only the elevation cut is single-player-only.

### Fixed 2026-11-25, awaiting play-test

All in `us.toml` ("Single-player rules in Adventure co-op") unless noted:

- **Camera.** Follow Cam is no longer forced (`80621174`, `patches/sound_options_patches.c`). The
  camera distance row is no longer the Kong Battle row 6 (`8062217C`, `80622334`). R re-centres
  instead of Kong Battle lock-on (`806E607C`, `806E61D0`).
  `get_analog_allowed(owner)` checks the camera's own Kong, not the last-ticked player.
- **Combat and movement.**
  - The post-hit invulnerability window is restored (`806EE2B8`, `806EE454`, and all six count
    tests in `806EEAF8`, including Kong Battle's repeat-hit filter and hit attribution).
  - Players cannot hurt each other (`80679DC4`, 2026-12-14, verified by autotest; see the Open
    row "Player 1 loses a health segment on co-op arrival").
  - Z + C-Left cancels a Kong ability again (`806CB53C`).
  - Homing shots no longer target teammates (`80690C60`), and shot lifetime is no longer ×1.4.
  - Dive, vines, oranges and barrel throwing need the move to be learnt again.
  - Hunky Chunky keeps his bounce immunity (`806ECE2C`).
  - The wall-slide stop no longer sticks on (`806CA5F8`).
- **Ammo, crystals and instruments.** Caps are the single-player values from record 0 for the
  player's own Kong (`806F8EDC`). Before, with 2+ players, every player got Kong Battle's caps
  (homing ammo 10, crystals 3000, instrument energy 20, learnt or not), and players 2-4's standard
  ammo and orange caps came from their empty records (50 and 20 whatever the belt).
- **Sound.**
  - The ammo pickup chime `0x331` plays again (`806F54E0`).
  - Banana bunches make a sound (`806F58A0`, `patches_ui.c`).
  - The enemy-defeat jingle and drops are back (`806A5C60`).
  - Players 2-4 get the hit-impact sound (`80676D00`: an entry/exit swap of `gPlayerPointer`).
  - Loops and room ambience follow the nearest camera, and underwater muffling works.
- **Input.**
  - Any player in play can skip or speed up a text bubble (`806A5868`, fed by `ss_pad_snapshot`
    at the poll's exit `0x8060B108`, because the poll zeroes the other pads during cutscenes).
    Knocked-out and paused players (`SS_PAUSE_FREEZE_BIT`) are left out.
  - Gyro aiming is per player, through the new export `recomp_get_gyro_deltas_for_player`. The
    old `recomp_get_gyro_deltas` keeps its signature, because other mods may import it. The
    mouse and keyboard belong to the player on port 0. Gyro and mouse resolve the port through
    `D_global_asm_807ECDFC`, which also covers Kong Battle's gapped joins.
  - `get_analog_allowed` takes the camera's owner from `CaaD->unkFB`, not `CaaD->unk0`. The latter
    is only the focus actor, which can be a non-player.
  - A controller dropping mid-level no longer merges or shifts pads (README base change 9).

### Batch 2, fixed 2026-11-27, awaiting play-test

Specified by six read-only agents against RecompiledFuncs, applied from their specs, built, and
placement-checked. The `us.toml` section is "Batch 2: objects, voids, prompts and sounds that acted
on player 1 in co-op".

**The mechanism.** Most objects were written for one player, so the fix makes the right player
"player 1" for one object's update. An entry hook calls `ss_as_player1_begin(rdram, p, flags)`, and
the function's single exit calls `ss_as_player1_end(rdram)` (`src/game/recomp_api.cpp`). The flags
select what is swapped:

| Flag | Swaps |
|---|---|
| 1 | `gPlayerPointer` |
| 2 | `current_character_index[0]` |
| 4 | player context: `cc_player_index`, `gCurrentPlayer`, `extra_player_info_pointer`, the current pad |
| 8 | the HUD base |
| 16 | the `character_change_array` base |
| 32 | applies even for p == 0, because in an actor's update the player context is stale for player 1 too |

A begin with no matching end would leave the globals swapped. So the poll-exit hook unwinds any
frame still open at the next frame and logs `ev=p1swapleak`. Any such line in the log is a bug.

**Who "the right player" is, per item.**

| Item | Right player | Function(s) |
|---|---|---|
| Transformation and Rocketbarrel barrels | Entering Kong, then the rider, else the nearest player | `8067E784`, `80681E18` |
| Barrel cannons and the Galleon cannon | Occupant (aim, fire, camera) | `8067FB6C`, `806822FC` |
| Gorilla Gone pad and launch sparkle | Player on the pad | `806E4D84` mod patch |
| GB / key dance | Collector (arg1) | `806F79E0` |
| Headphones | Toucher | `806A7BDC` |
| Fairy photos | Photographer, in that player's own viewport | `806C5C20`, `80699284` |
| Fairy Queen | Nearest player, latched for the sequence | `80027DC0` |
| B. Locker; Rareware-room NPC | Nearest player, using that player's own button presses | `80027448`; `80028120` |
| K. Lumsy button code | Any player in play | `8068AD7C` op 0x1C |
| Rainbow-coin dirt patch | Ground-pounding player | `806A1FD8` |
| Castle face puzzle | DK on the pad | `8064AC28` |
| Ice Tomato | Nearest player, kept for the whole game | `806BC1E0` |
| Mermaid | Nearest player | `806C3A8C` |
| Vulture hoops | Diddy | `806C4AC4` |
| Spider mini-boss end | The shrunk player | `806BB874` |
| Enemy defeat sound | Attacker, else nearest; the chase target is the nearest player | `806B54BC`, `806B24B8` |

**Other fixes in this batch.**

- **Respawn voids.** Zone voids re-run the trigger cylinder test and respawn each player inside,
  with that player's context (`ss_void_respawn`, `patches_lightning.c`). Prop op `0x5B` resolves the
  player on the prop. The 2+ player consumable wipe in `806C9434` is skipped. Log: `ev=void`.
- **Kong Battle rules.** Dropped ammo crates and oranges become normal collectables again
  (`806F73A0`).
- **Camera.**
  - Camera release stops the owner's loop (`806224CC`), and Rocketbarrel landing stops the wearer's
    (`8068EF54`).
  - Camera state 0x42 reads the owner's PaaD (`8061DBD4`).
  - A failed camera placement falls back to the owner's look-at point (`80620628`).
  - The collision turn uses the colliding player's stick (`80677148`).
- **Sound and rumble.**
  - The single-voice sound path follows the nearest camera (`8060956C`).
  - Animation sounds from non-player actors use the nearest player's size (`80616E08`, `80617238`).
  - The battle-arena crowd hears every player's hits (`80024E38`).
  - Explosions rumble the nearest player plus anyone within 800 units (`8067DCC0`).
- **Cutscene input.** A camera focus shot (`8061C518`/`8061C600`: one camera, `CaaD->unkF3 = 4`,
  e.g. feeding Scoff) now freezes only the players whose camera is in it, unless a text bubble is
  up (`ss_cs_input_flags`, hook at `0x8060AFF8`; log `ev=cs_input why=N`).

**Decisions taken.**

- **Story cutscenes stay global.** Kong doors, switches, keys and map intros are `playCutscene`
  cutscenes, and every viewport runs the cutscene bank, so freezing everyone matches what every
  screen shows. Making them personal is a camera redesign (per-owner scoping, as for the Tag
  Barrel), not an input fix. The Tag Barrel never froze anyone: it passes `arg2 = 0xC`, so bit 0x10
  is never set.
- **Music follows player 1, including event songs.** Transformation, Rocketbarrel and Baboon
  Balloon songs started by players 2-4 are suppressed: song 0 is a no-op for `playSong` and
  `80602B60`. The Gorilla Gone song starts and stops with the player who used the pad, so its start
  and stop stay paired. The Giant Kosha tantrum song stays with player 1, so that item was skipped.

### Per-player progress records, fixed 2026-11-28, awaiting play-test

**The bug.** `PlayerProgress D_807FC950[4]` holds one record per player, stride 0x306. Each record
has `character_progress[6]`: moves, Simian Slam, weapon, ammo belt, instrument, coins, instrument
energy, bananas and golden bananas.

- In Adventure only record 0 is loaded and saved. Records 1-3 are zeroed and never filled.
- The mod repoints only the live pointer `D_807FD568` at record 0 (its `8067B100` patch).
- Vanilla code that indexes `D_807FC950[player]` directly therefore gave players 2-4 an empty
  record.

The Krusha review found it in `806E4740`, the B-button handler: as player 2-4, Diddy had no Chimpy
Charge, Lanky no B move, and Chunky no Primate Punch.

**The sweep.** A multiplier scan of RecompiledFuncs flags every index whose coefficient is a
multiple of 0x306 added onto a PlayerProgress base (scratchpad `pp_scan2.py`). It found these
per-player reads:

| Function | Reads |
|---|---|
| `806E4740` | B moves (Diddy, Lanky, Chunky/Krusha) |
| `806E208C` | Tiny's moves |
| `806392BC`, `806F6644` | Collectable weapon gates |
| `8063EA14` | A prop-script moves condition |
| `806F8278` | Golden banana count |
| `806F8EDC` | Ammo-belt and instrument caps |
| `80708DA4` | Per-player HUD draw |

**The fix.**

- **Reads.** In Adventure co-op, `ss_coop_progress_share` (`splitscreen_main.c`) copies record 0's
  `character_progress` into records 1-3 at every frame top. One copy covers every reader, including
  any the scan cannot see, such as one going through a stored pointer.
- **Writes.** Nothing is folded back, so no unexpected writer can reach the save. The one live
  per-player writer is the rainbow coin (`806F54E0`, 5 coins to each Kong), which lost players 2-4's
  coins. A `us.toml` hook now points it at record 0.
- **Other writers found.** `806C9C80` is debug-only, and `806F0D68` runs only in Kong Battle's
  no-weapons match.
- **Telemetry.** A write the copy discards is logged as `ev=recleak`, which `ss_logcheck.py`
  reports as a failure. Its liveness line is `ev=recshare`.

Health, melons, ammo, oranges, crystals and film are per player on purpose and are not copied.

### Still open

- The tail of the per-frame sound update `806057F8` (vanilla, `0x806083F4`-`0x80608408`) sets
  `extra_player_info_pointer` to player 1's PaaD every frame. An actor that ticks before the first
  player on the next frame therefore sees player 1's PaaD alongside another player's
  `cc_player_index` / `gCurrentPlayer`. Not yet tied to a symptom.
- **Sound capacity.** The one-shot pool has 20 slots and the synth voice limit is fixed, so neither
  scales with player count. Unmeasured.
- **Kosha tantrum gameplay.** The countdown and cutscene key off player 1's state (`80646058`).
  Reopen it if play-testing shows player 2 at Kosha being ignored.
- **Ice Tomato tiles.** The board squares are set by `806BD094` from outside the Ice Tomato
  function. If that caller uses player 1, player 2 can play the game but not flip tiles.
- **Dropped-item double pickup (accepted).** `806F73A0` runs once per player per frame, and the
  batch-2 hook sends co-op through the single-player arm, which converts a dropped ammo crate or
  orange into a normal collectable. `deleteActor` is deferred, so if two players touch the same
  drop in the same frame, both calls convert it and the pickup counts twice. That is rare and
  harmless, so it is left as is (batch-2 review B3).
- **Batch-2 review fixes (2026-11-27).**
  - The K. Lumsy button code is now fixed inside the `8068AD7C` patch, not with a hook. A hook
    on a `RECOMP_PATCH`ed function never runs.
  - The respawn hook for prop op `0x5B` resolves the prop id through `80659470`'s hash.
  - The void-respawn fallback ignores a duplicate message for the same exit, and otherwise only
    takes a player near the void.
  - The headphones touch test reads `unk200` as a byte.
  - The Ice Tomato owner is kept per board.
  - The `80676D00` swap also matches player 1.
  - The cutscene-input exemption requires `is_cutscene_active == 0` (the zipper sets 6).

**Ruled out:** the pad-to-player mapping (the Adventure compaction is the identity while
`D_807ECD09` is frozen at `0x0F`) and stick processing (clamp, deadzone and cap are identical per
player, with no player-count dependence) are not causes.

---

## 7. Krusha as a playable co-op character (2026-11-27, awaiting play-test)

**What the user decided.**

- Krusha is Chunky's double. He plays on Chunky's progress record, with Chunky's moves and
  Chunky-only content, and is never in play at the same time as Chunky.
- He unlocks with `GLOBALFLAG_KRUSHA_MENU` (0x21), the 15-fairy reward.
- He adds a player while Chunky is still locked: DK + Krusha makes 2P. The cap is 4.
- The Tag Barrel gets a 6th slot for him.

The `us.toml` section is "Krusha as a playable co-op character (2026-11-27)", with 43 hooks. Each
hook's comment records the register it changes and why that is safe at that instruction.

### Body vs identity

Krusha keeps his own body:

- `current_character_index` 5, actor type 7 (`ACTOR_KRUSHA`) and physics class 5.
- Model 0xDB and his own animations. His skeleton has the same 23 bones as Chunky's.
- His spawn-table entry, which Kong Battle already uses.

Anything that asks "which Kong is this?" for progress or content gets the answer "Chunky" (4 /
`ACTOR_CHUNKY` 6) through one of three host helpers in `src/game/recomp_api.cpp`:

| Helper | Maps | Gate | Used where |
|---|---|---|---|
| `ss_krusha_kong` | Kong index 5 → 4 | `ss_adv_split` | Progress Kong, move and barrel gates, Kong-indexed flags |
| `ss_krusha_actor` | Actor type 7 → 6 | `ss_adv_split` | Collectable filters, prop-script conditions, Kong pads, Hunky Chunky checks |
| `ss_krusha_as_chunky` | Kong index 5 → 4 | Adventure game mode | Tables with only five Kong entries (Cranky's potion animation `806EFA3C`, the coin HUD sprite `806F9848`) |

`ss_krusha_as_chunky` gates on game mode rather than `ss_adv_split` because single-player detours
reach the same code with one player. Every helper is inert in Kong Battle, so Krusha stays vanilla
there.

### Progress: one record for two Kongs

- **The progress Kong.** `806C8DE0` answers "progress Kong of player p" for the HUD counters,
  `changeCollectableCount` and the progress pointer. It now returns 4 for Krusha, but only on its
  non-transform path.
  - The transform path still returns 5, because `805FF378` and `806ED6B0` use it to choose the Kong
    to turn back into.
  - `806ED6B0` then compares the progress Kong with the character and swaps on a mismatch. It would
    turn an untransformed Krusha into Chunky, so it treats (4, 5) as equal.
- **The live pointer.** `D_807FD568` holds the player's moves, weapon, ammo belt, instrument, coins
  and bananas. The mod's `8067B100` patch is its only writer, and for Krusha it points it at
  Chunky's sub-record.
- **The mirror.** About fifteen sites still index `character_progress[current_character_index]`
  directly: the weapon gates in `806F6644`, Troff 'n' Scoff, the prop-script banana gate and the
  pause screens. Rather than hook each one, `ss_krusha_progress_mirror` (`splitscreen_main.c`)
  keeps record 5 as a copy of record 4.
  - Once a frame it adds whatever changed in record 5 since the last copy to record 4, then copies
    record 4 back into record 5.
  - Record 5 is never saved (`saveFile.c` loops `kongIndex < 5`), so this fold is also what keeps
    those writes.
  - It is disarmed outside Adventure splitscreen. It also skips the fold when record 5 reads
    all-zero while its shadow does not: that is a reload, and folding it would subtract the old
    totals from Chunky's freshly loaded record.
- **Flags and moves.** In vanilla, Kong-indexed flags (`807319D8`: blueprints, the banana medal)
  return -1 for Kong ≥ 5, and `setFlag` ignores -1. "Kong has all moves" (`806F6E58`) returns 0
  for Kong ≥ 5. Both now use Chunky's entries.

### Content and moves

- **Collectables.** `806F6644` and `806392BC` test an item's Kong bits against the player's actor
  type. Krusha now passes as Chunky.
- **Prop scripts and pads.** Krusha satisfies Chunky's conditions in:
  - prop-script conditions 0x11, 0x12, 0x14 and 0x19 (`8063EA14`);
  - the Kong pad filter (`806E560C`, case 0xAB);
  - the Troff 'n' Scoff pad condition (`8064F358` patch);
  - the banana medal award (`changeCollectableCount` patch).
- **Primate Punch** (`806E4740`). Krusha's B button took the DK/Tiny fast branch, so he could never
  punch. He now takes Chunky's case.
- **Pineapple Launcher** (`806E225C`). Krusha's jump-table case is Chunky's apart from the projectile
  type, so he now fires pineapples (0x26). Kong Battle keeps his own projectile (0xAB).
- **Triangle** (`806F03C4`). Krusha hit the switch's default case, which left the cutscene index as
  uninitialised stack. He now takes Chunky's case.
  - The triangle prop is not drawn for him: `806F10E8` would swap in Chunky's whole model.
- **Hunky Chunky.**
  - The size change already works for any Kong.
  - The big-only checks now accept Krusha: `806769A8` collision, the `80676D00` stomp, `8072F230`,
    and `8067618C` (Dogadon 2's weak point, without which Krusha cannot hurt him).
  - The move barrels (`8067E784`) admit him with Chunky's moves.
- **Gorilla Gone** (`806F1250` patch). The gameplay invisibility flag is set for any Kong. Krusha now
  also gets Chunky's sound and song. His model is not swapped, since model 0x10 is a full Chunky
  model, so he stays visible.
  - The end of Gorilla Gone (`806F12FC` patch) stops the song for Krusha under the same gate.
    When the effect runs out, the countdown already stops the song for every Kong (`806CB53C`,
    `0x806CBC5C`). The patch matters when it ends early, through `806C93E4`: a bananaport or an
    exit taken mid-effect. Vanilla's stop there is Chunky-only, so his song played on.
- **Unchanged on purpose.** These need no change:
  - Simian Slam, oranges, vines, swimming and ledges are Kong-agnostic or already have a Krusha
    case.
  - Sounds and animations: `code_18750` already has `ACTOR_KRUSHA` cases.
  - Camera rows 17/18 are byte-identical to Chunky's 15/16.
  - Shadows: `80680774` draws a transform-style shadow for Kong ≥ 5. That is cosmetic.

### Players and roster (mod)

- **Roster.** The roster is [DK, Diddy, Lanky, Tiny, Chunky-or-Krusha]. Krusha takes the fifth seat
  only while Chunky is locked, so the player count is the unlocked Kongs, plus one if Krusha is
  available and Chunky is locked. It is capped at 4 and at the number of controllers.
- **Snapshot.** The per-frame Kong snapshot now records 5 and refuses the 6/7 transforms. Before,
  a player mid-Rambi came back as Rambi on the next map, which was a latent bug that predates this
  feature. The map-load restore now validates the snapshot: every entry must be playable on this
  save, and Chunky and Krusha must not both appear. Otherwise it makes a fresh assignment.
- **Detours.** Single-player detours (shops, bonus barrels, boss doors) run with one player, and
  their overlays index Kong tables that have five entries. Krusha therefore enters them as Chunky,
  and the snapshot gives him back on return.
- **Colours and pause.** The colour applier `8068A508` has a row for actor 7, so Krusha gets his own
  colour slot. The co-op pause panel shows his name with Chunky's record.
- **Telemetry.** `KONG_ALIAS` also flags Chunky and Krusha in play together.

### The 6th Tag Barrel slot

- **Where slot 5 lives.** The barrel's data (YaaD) has no spare field:
  - `unk8`-`unk18` hold the five slot actors, `unk1C` holds the spotlight, and the struct ends at
    0x40.
  - Every slot consumer computes `YaaD + 8 + 4*i`, so slot 5 already lands on `+0x1C`.
  - Krusha's slot actor is stored there. The spotlight moves to a host registry keyed by the barrel
    (`ss_tbspot_put` / `get` / `take`), and the selection hook at `0x80683960` deletes it from
    there.
- **Spawn** (`80682E38`). Once Krusha is unlocked (`ss_tb_six_slots`), the slot loop runs to 6.
  Slot 5 is model 0xDB / actor 7, with the locked texture when closed. Before the unlock, the barrel
  is exactly vanilla.
- **Ring** (`80682AB4`). Six slots, spaced 4096/6 apart instead of 4096/5.
- **Entry** (`806833DC`). The vanilla search for the occupant's slot has no bound, and for actor 7
  it would run off the five-entry table. A Krusha occupant now starts on slot 5.
- **Selection** (`806836D0`). The cursor wraps at 6, and slot 5 has its own music.
- **Name** (`80683A80` patch). `D_8074E85C` has five entries, so slot 5 returns `"KRUSHA"`.
- **Locks.**
  - Krusha's slot is open when the occupant already is Krusha, or when Krusha is unlocked and no
    other player is Chunky or Krusha (`ss_krusha_slot_open`).
  - Chunky's slot also locks while someone else is Krusha (`ss_chunky_slot_open`). It is always open
    to an occupant who already is Chunky.
  - The locks are decided at spawn and asked again on every selection tick (`806836D0`
    `0x80683750`). Chunky's slot is re-asked in every co-op barrel, including a 5-slot one that
    opened before the unlock. A slot that closes while the barrel is open, because another player
    just took Chunky or Krusha in a second barrel, is then skipped like a vanilla locked slot. Its
    model still shows it as open. Landing on it briefly highlights it and shows its name before the
    cursor moves on (cosmetic).
  - A hook cannot call `isFlagSet`, so the mod publishes the unlock once a frame through
    `recomp_ss_set_krusha_unlocked`. The host defaults to "locked".
- **No face on the barrel's exterior.** `8068408C` draws five icons, and the barrel model has no
  Krusha texture.

### Dropped from the spec

- **Banana probe on record 5 (M7).** The plan was to sum record 5 and expect 0. The mirror now keeps
  record 5 equal to record 4 by design, so that probe would always fire. `ss_banana_probe` still
  sums Kongs 0-4.

### Review fixes (2026-11-28)

Six slice reviewers, with skeptics on the high-severity findings, read the code against
RecompiledFuncs. They raised 13 findings, all traced to real code:

| Finding | Fix |
|---|---|
| **Softlock** (critical, confirmed). If another player was Krusha, a Chunky occupant's own starting slot spawned locked. On a barrel that had never turned, the stored direction is 0, so the cursor could not leave it | `ss_chunky_slot_open` always opens an occupant's own slot, as `ss_krusha_slot_open` already did |
| **No B move for Krusha as player 2-4** (high, confirmed). Pre-existing for Diddy, Lanky and Chunky too | The per-player record copy (§6) |
| **Exclusivity only at spawn** (two reviewers). Two players in two barrels could take Chunky + Krusha, or two Krushas | A hook at `806836D0` `0x80683750` re-asks the lock on every selection tick, so a slot that closes behaves exactly like a vanilla locked slot |
| **A 6-slot ring before Krusha was unlocked**, with a 6th slot wearing Chunky's locked face | `ss_tb_six_slots`: 6 slots only once Krusha is unlocked; until then the barrel is vanilla |
| **Troff 'n' Scoff one feed short for Krusha**, which could leave the boss door shut | `806BE09C` hook: his feed goes into Chunky's record, where the sum looks |
| **A live barrel's registry entry could be evicted** | Least-recently-put eviction. Only a map load strands an entry, so a stale entry is always older than a live one |
| **Hunky Krusha didn't pass big-Chunky objects** | `806D0964` hook |
| **Prop condition 0x38** ("is a Kong") failed for Krusha | `8063EB3C` hook |
| **Krusha's triangle played Guitar Gazump** | `806D9940` hook |
| **Duplicate `806769A8` hook**, and a wrong caller list in a comment | Removed and corrected |
| **Condition 0x19 tests player 1** | Left as a documented limitation. Every Kong already has this player-1 bias; fixing it needs the script's acting player, which the condition does not carry |

A second pass over these fixes (same date) found two more bugs:

- **The re-check skipped Chunky's slot in a barrel opened before the 15th fairy.** It is now
  re-asked in every co-op barrel.
- **A pre-existing Tag Barrel bug (from 2026-10-26).** The barrel's player-context restore at
  `806836D0` `0x80683A6C` was skipped on five of its exits, which branch to `L_80683A70` with the
  `lw $ra` hoisted into their delay slot. On most selection ticks, `gCurrentPlayer` and
  `cc_player_index` therefore stayed on the occupant for the rest of the frame's actor pass. A copy
  of the restore now sits at `0x80683A70`.

---

## 8. Splitscreen visuals and a co-op research pass (2026-11-28, awaiting play-test)

Prompted by the user's report: other players' screens *sometimes* lost widescreen, and there was
"other image artifacting". Four auditors read the render path against RT64's source, and a fifth
compared other ports' co-op designs. Scratchpad: `insights/result.json`, `insights/p24/`.

### How RT64 decides what is "wide"

Every widescreen bug here comes from one of these rules:

- **Viewports.** A viewport is widened only if it spans the framebuffer's full width, or carries
  `G_EX_ORIGIN_TILED` (README base change #7).
  - RT64 latches the alignment when `gSPViewport` is issued, and the latch is global
    (`rt64_rsp.cpp:898-914`, `1171-1175`).
  - Any helper that resets it to NONE (`popHUD`, `ss_hud_anchor_end`) leaves the next viewport load
    un-widened.
- **Rectangles.** Fill and texture rectangles never consult the viewport. Unless a rectangle spans
  the frame or carries a rectangle alignment (`gEXSetRectAlign`, `ss_hud_anchor_span`), RT64 maps it
  into the 4:3 band of its region (`rt64_framebuffer_renderer.cpp:1542-1554`). A FILL rectangle also
  ignores the scissor (`:599-613`).
- **Clipping.** Each triangle is clipped to the current viewport (`:1683-1688`). A tile drawn
  through another tile's viewport therefore disappears.
- **Interpolation.** Matrix groups are paired across frames by ID. An ID that several viewports
  reuse in one frame, or that shifts between frames, smears.
- **Contrast with Fast3D.** libultraship/Fast3D ports (SpaghettiKart) map every viewport linearly
  and aspect-correct every vertex, so their splitscreen widens for free. On RT64, every
  screen-space draw in a tile needs its own treatment.

### Fixed

| Symptom | Cause | Fix |
|---|---|---|
| Players 2-4 lose their world (sky only), only while the sun/moon is in player 1's view (Fungi, Castle, Army Dillo, Puftoss) | The sun sprite `80705F5C` loads player 1's viewport (`806FEDB0(dl, 0)`) in every tile's sky pass, and nothing restored it | The sun is drawn in player 1's tile only. `8062C29C` re-asserts the tile's TILED viewport and scissor after the sky pass |
| A whole tile, or all but the last, goes black while player 1 stands in an interior chunk (Japes 8/9/12/16, Aztec, Fungi 12-17, Japes Mountain, Training Grounds) | The sky manager `80707980` picked sky vs. interior from player 1's chunk, and the interior fill `8070770C` cleared the whole window and left player 1's scissor | Each tile chooses from its own camera chunk. The interior backdrop is per tile. Likely the playbook's "half screen black", and part of "Japes tunnel dark" |
| Stale, smeared strips at the edges of 3P bottom and 4P tiles (voids, sky-less interiors, minigames, the Tag Barrel) | Every backdrop is a FILL rectangle in 4:3 tile coordinates, mapped into the 4:3 band | Black widened pre-fill for every tile (`ss_barrel_backdrop`), not only a barrel occupant's. Closes the open "Tag Barrel occupant not widened" item: its numbers match the band exactly |
| Everyone else's sky turns black while one player is in a Tag Barrel | The sky pass read the live `global_properties_bitfield`, which the barrel clears | The sky pass gets the same per-viewport flags as the map draw |
| Scope, camera frame and shutter squeezed into the centre of a half-width tile | `806FEDB0` loads the tile viewport after the loop, with alignment NONE | `806FEDB0` patch: TILED in Adventure splitscreen |
| Underwater tint only in the tile's centre band | An unaligned rectangle | Anchored across the widened tile |
| An actor that warps or swaps model smears for a frame on players 2-4's screens (high framerate) | Interpolation lockdowns counted per draw, so they ran out in viewport 0 or 1 | Counted per frame in Adventure splitscreen |
| Waterfalls and pools jump on other screens as player 1 pans (high framerate) | Fluid tags were positional among the fluids drawn so far | A stable tag per fluid node |
| Sprites and particles vanish from every screen while player 1 is in control state 0x67 or 0x83 | The per-viewport sprite draw tested `gPlayerPointer` | Tests the viewport's own player |

### Players 2-4 versus player 1, fixed

- **Size-filtered walls** (`80672CBC` patch). The walls test the colliding Kong's size, not player
  1's. Tiny as player 2-4 could not use Mini Monkey passages, a big player 1 let a normal Tiny
  through, and a Hunky Chunky as player 2-4 walked through the walls that stop big Chunky. Those
  walls now stop a Hunky Krusha too.
- **Spawner enemies** (`80727958` patch). Each enemy is retargeted to the active player nearest to
  it, inside vanilla's ~1000-unit gate. Before, whenever player 1 was hit, every enemy turned toward
  the last player for ~100 frames, and knocked-out or paused players stayed targets. A first version
  measured from the spawner controller and gave every enemy the same target; the fix review caught
  that before any play-test.
- **Enemies flee Hunky Chunky** in co-op (`8072C670` hooks). The test was gated on 1 player and
  read player 1's size. Krusha counts as Chunky here too.
- **`ss_nearest_player` skips frozen players** (knocked out or personally paused), falling back to
  the plain nearest. This is sm64coopdx's nearest-active versus nearest-possible distinction.
  - Proximity-triggered NPCs (B. Locker, the Rareware-room NPC, the mermaid) and the explosion
    rumble use `ss_nearest_player_any`, which is distance only.
  - With the active-preferring rule, pausing beside B. Locker replayed his cutscene, and an
    explosion could buzz a far player's pad.

### Still open, ranked

Players 2-4:

1. **Zone actions** (`8068AD7C` patch, still vanilla outside voids and K. Lumsy). Rambi/Enguarde
   and ability revert zones (0xA, 0x1A) flag player 1. Gravity and slide zones (0x11-0x13) write the
   last-ticked player. A player 2 on Rambi can leave Rambi's area still transformed.
2. **Prop condition 0x06 helpers** read player 1: facing-the-object (`8064BBD8`) and which side
   (`8064F210`). The boss-Kong check (`8064EB9C`) was fixed on 2026-12-08 (any player).
3. **World screen shake and rumble** reach only player 1: Kaboom/Klobber blasts, stalactites,
   cannonballs and prop-script quakes (`D_807F5D10` is player 1's camera).
4. **A carried object** (keg, barrel, vase) survives a sub-area transition only in player 1's hands
   (`805FF9AC`).
5. **Low:**
   - the prop-hit guard and instrument cooldown are charged to player 1;
   - camera adjustment is skipped while player 1 is giant;
   - three cosmetic player-1 reads.

Visual:

1. **Overlay drain.** An overlay that loads a tile viewport (`806FEDB0`) leaves it loaded for every
   later overlay that frame. Wrap each drained entry in viewport and scissor push/pop.
2. **Screen-space sprites** (`ALIGN_ON_SCREEN`) inside a tile pass reload the full-screen viewport
   and leave it.
3. **Fade rectangle.** The per-tile fade rectangle in `8062BF24` (a dying or fading player) darkens
   only the 4:3 band.
4. **Fairy photo.** It samples the centre of the whole framebuffer, floats in front of player 1's
   camera, and reports in player 1's tile.
5. **Minor:**
   - players 2-4 see no sun or moon (a per-player sun needs `80705F5C`'s hard-coded player 0
     changed);
   - colour backdrops (Barrel Blast, Bloopers) get black margins;
   - the camera projection's matrix group is not per viewport (a hitch above 60 Hz);
   - the Galleon underwater overlay is keyed on player 1's chunk.

### From other projects

- **sm64coopdx** (SM64 online co-op):
  - It separates "nearest player" from "nearest player who can interact" (adopted above).
  - It gives every object an owning player, rather than reading player 1.
  - It revives a fallen player near an active teammate ("bubble"), a candidate model for co-op
    death.
- **Ship of Harkinian's Anchor** is online co-op with puppet players and item/flag sync. Its lesson
  matches §6: decide per field what is shared and what is per player, and audit every reader. The
  per-player record copy is that audit's result for progress.
- **jessetbh's AKI recomps** run the same stack but are shared-screen 4P, one camera, so they are
  not a splitscreen or widescreen reference. Rumble there is player-1-only; DK64's is already per
  port (`code_131B0.c:83-121`).

---

## Frame order — matters more than it looks

```
dk64recomp_every_frame()          <- frame TOP (boot_logos_patches.c:308)
game update (boot_logos_patches.c:342)
  per actor:
    func_global_asm_80678BBC
      -> func_global_asm_8067B100   (PLAYERS ONLY - sets gCurrentPlayer)
      -> func_global_asm_806794EC   (resets and fills the shared pad record)
      -> behaviour function
```

Two consequences that have each cost a cycle:

- A per-frame callback **cannot** fix state "between" the player pass and the actor pass; there is
  no such hook point.
- Sampling from the frame-top callback **cannot** observe anything created and consumed inside the
  update. The original `[pad]` probe logged nothing for exactly this reason, and its silence was
  misread as "the code never runs".

---

## Subsystem status

Confirmed by the user playing the game unless noted.

### Working

| Subsystem | Notes |
|---|---|
| 2-4P rendering and independent movement | Adventure and Kong Battle |
| Player count from unlocked Kongs | `cc_number_of_players`, written in one place |
| Kong Battle character select | Per-controller selection |
| Kong persistence across transitions | Per-frame snapshot |
| Skybox in splitscreen | `us.toml` hook + per-viewport scissor |
| Area entry from DK Isles | Shared arrival point |
| Melon capacity parity | Was 1/3 for player 2 |
| Detour position restore | Shops, Beaver Brawl |
| Shared inventory and co-op save | Forced to record 0 |
| Player 2 analog camera | Uses `CaaD->unkFB`, not `cc_player_index` |
| Adventure pause menu | Save / Exit Level / Quit |
| Bananaport for players 2-4 | User-confirmed 2026-10-26. `us.toml` hook on 0x49: warp goes to the player standing on the pad whose script WRITES the emitter's state (`via=2`) - see §3 |
| Bananaport dead while another Kong waits on the far pad, or shares the near one | Fixed 2026-12-18, autotest only (`coop_bananaport_stacked`/`_shared` PASS 1P-4P; `_stacked` FAILed 2P before). `8063EA14` entry hook lets an armed pad still arm its partner; the routing hook prefers the linked pad and hands a type-5 warp to every Kong on it - see §3. **Resolved** (user, 2026-12-18), on the autotest evidence; no manual play-test yet |
| Troff 'n' Scoff feeding pad dead for players 2-4 | Fixed 2026-12-18, autotest only: `coop_scoff_feed` and `coop_scoff_feed_crowd` PASS 1P-4P; `_crowd` FAILed 2P before. Three causes, see §5: the pad's banana test asked the wrong player (fixed 2026-11-01), Scoff's feeder was whoever stood nearest him, and the feeding pose went to player 1. **Awaiting play-test** |
| Controller add/remove | Detect at startup; manual reassignment sticks |
| Players keep their controller across areas | Fixed 2026-12-20, unit-tested only (`tests/splitscreen_seats_test.cpp`, 18 checks). The autotest cannot cover it: its virtual pads bypass host assignment. The user reported that after an area change, the first controller to move became player 1. **Cause:** `auto_assign_first_n_controllers` runs at every map load (`recomp_set_splitscreen_player_count`). It rebuilt slots 0..n-1 in `get_all_detected_controllers()` order, which `poll_inputs` refreshes each poll from an `std::unordered_map` keyed by joystick id. The mechanism behind "first to move" is unconfirmed: it was seen on another PC, and no log survived. The auto-assign log now prints each pad's SDL player index and the seat list, so the next report will show it. **Fix** (`recompinput/seats.h`, `players.cpp`): the first auto-assignment that is not merge mode takes seats for the session, and later ones only bring them up to date. A gone pad leaves its seat vacant, a new or reconnected pad takes the first vacant seat or joins at the end, and nobody is renumbered. In Adventure that first assignment comes at the first splitscreen area after a file is started; in Kong Battle, at character select. Seat order is SDL's player index (XInput slot, or the number SDL's HIDAPI drivers light on the pad), then connection order. `recomp_splitscreen_clear_left` (main menu) releases the seats. |

### Open

| Symptom | State |
|---|---|

| Tag Barrel: occupant's 3D scene not widened (quarter screens) | User screenshot 2026-11-01, player 2 in the barrel: the spotlight, Kongs and black backdrop fill exactly the 4:3 mapping of the tile (x~195-792 px), and the strip outside it shows stale picture. So the occupant's tile pass is drawn as an un-widened viewport while the barrel runs, though `8062C29C` marks it `G_EX_ORIGIN_TILED`. Not diagnosed. Candidates: a viewport re-issued during the barrel without the alignment, or RT64 refusing to widen that framebuffer pair (`adjustRatio` needs a 4:3 pair scissor). The overlay's text (screen-space rectangles) was centred on the whole window; the overlay now lays out into a box-sized screen with one offset for rects and geometry (`ss_barrel_overlay`). **Text fix awaiting play-test** |
| Players 2-4's bananas, coins and golden bananas not saved | Found 2026-11-01. The HUD counters (items 0/1/7/8) point at `D_807FC950[p]` (`hud.c:161-162`), so pickups by player p went into an unsaved record while the collected flag was set. `us.toml` hook at the end of `806F833C` repoints them at record 0; the `changeCollectableCount` patch reads record 0 for the medal threshold. Log: `ev=bananas`. Since 2026-11-28 records 1-3 are a per-frame copy of record 0 (§6 "Per-player progress records"), so rec1-3 now trail rec0 by a frame instead of staying 0; a pickup landing in records 1-3 shows as `ev=recleak`. **Awaiting play-test** |
| Japes tunnel goes dark for the player inside | See §5 for the full account. Not fixed. Not lighting fades: the tunnel chunk is built dark (fixed 0.298, set at map load) and no lighting trigger fired. `ev=chunkdraw` now also logs `camlight`/`dark`/`lights` per viewport |
| Floating distance-rendered objects | Five hypotheses eliminated — see the playbook |
| Water/waterfalls change with player 1's view | Root cause found 2026-10-26: shared segment-2 camera block (§4). Earlier notes: user, 2026-10-26: "player 1 pans left -> waterfall/effects move RIGHT on player 2's screen; never the reverse". That is the screen-space weather/spray layer (drift = player 1's yaw delta), NOT the fluid scissor - the scissor fix shipped and changed nothing visible. Layer now clipped to player 1's viewport (`weatherClipToPlayer1`, patches_ui.c), **awaiting play-test** |
| Funky's/Cranky's shows the wrong Kong; any detour (Beaver Brawl) starts as player 1 | 2026-11-01: `8072EA90` patched (mod) to record the player inside a zone that fires; `805FF5A0` resolves the entering player trig > self > door (shops) > nearest-to-requester, for EVERY single-player detour, and the detour map spawns as that Kong. Log: `ev=detour how=...`. **Awaiting play-test** |
| Bottom tiles not widescreen | RT64 only widens full-width viewports. 2026-11-01: `G_EX_ORIGIN_TILED` (README base change 7) set per tile in `8062C29C`; HUD anchored per edge (`ss_hud_anchor`). **Awaiting play-test** |
| Minigames for all players | Requested 2026-11-01: every player joins any minigame/arena/race one of them starts; the best score counts, with ties going to the starter; an arena is won if anyone survives. **Battle arenas, 2026-11-01:** whitelisted (mod), so everyone goes in. A death on a minigame map (`D_807FBB64 & 0x400`) knocks the player out (black tile, frozen) while anyone is still in; the last one out runs the vanilla failure exit (`ss_coop_death`, patched `80712830`; `ev=knockout`). Play-test: worked for players 2-3. Player 1's fall ended the arena because the controller `func_bonus_80024E38` tests `gPlayerPointer` itself (`code_0.c:478`); a `us.toml` hook at `0x80025044` now defers to player 1's own knockout while others are in. **Awaiting play-test.** **Bonus minigames, 2026-12-08**, two tiers. *Simultaneous* (mod whitelist): Mad Maze Maul, Stealthy Snoop, Stash Snatch, Splish-Splash Salvage and Speedy Swing Sortie, everyone as their own Kong. Their goals are already team totals: `enemies_killed`, and the minigame coin counter that every HUD points at (`D_80750AC4`, `hud.c` item 0xB). Exits are triggers, which fire for any player. The generic controller `func_bonus_80024158` tested only player 1 for failure (below y=0, caught `0x73`, type-3 crash `0x31`). A `us.toml` hook at `0x80024B20` (its `case 0`) runs `ss_minigame_coop_tick` on every player: a player is knocked out while others are in, and the last one out fails the game (`ev=knockout why=fell|caught|crashed`). *Relay* (`ss_relay_*`, patches_ui.c): the one-player games (crosshair games, Batty Barrel Bandit, Kremling Kosh, Beaver Bother, Minecart Mayhem) stay single-player detours. A failed attempt, or a death, reloads the game for the next co-op player who hasn't played; anyone's win ends it. The outcome comes from entry hooks on `800264E0`/`800265C0`, and the reload from patched `805FF898` and `80712830` (`ev=relay start|next|done`). The way back survives a reload, because `805FFEF8(current_map)` frees only records returning to the map being loaded. Input in a detour is the host's merge mode, so the next player just uses their pad. **Awaiting play-test.** Every relay attempt plays as the starter's Kong, because reward bananas are tagged to one Kong (see the races row). Races, minecart rides and the Helm K. Rool barrels are still single player. **2026-12-19, autotest-verified (`bonus_lose`, `bonus_win`, `bonus_retry`, `arena_lose`, `arena_win`; AUTOTEST.md):** (a) `ss_minigame_coop_tick` had been dead code: it was gated on `D_807FBB64 & 0x400`, which only the ten battle arenas carry - the simultaneous games are `0x404884`-`0x404A86` (MMM, Snoop, Stash) and `0x4802` (Salvage, Sortie), read from the ROM. Now gated on a map list (`ss_map_is_simultaneous_bonus`). Those maps also carry `0x800`, which makes `806C9974` ignore damage, so they are lost by falls and capture, not deaths. (b) A lost bonus game ends in vanilla's Try Again dialog (`806ACC00` from player 1's failure state `0x73`, 90 frames on). In co-op it was drawn under every knocked-out tile's black (`ss_adventure_hud` paints after text-overlay layer 5) and answered only by player 1's pad: now the view goes full-screen while it is up (`ss_try_again_up`), personal pause menus close, and a `us.toml` hook at `0x806ACDCC` ORs in players 2-4's newly pressed buttons (`ss_pad_or_newly_present`, which counts knocked-out players). (c) Retry reloads the same map, which `current_map` alone does not show, so the knock-outs survived it: a new map is now also the falling edge of the pending-load bit `D_8076A0B1 & 1`, latched in the draw as well, because the dialog asks for the reload while the game is frozen and the update does not run. (d) The last player's exit is requested once: the arena's out-of-bounds path re-ran it every frame (252 times in one run) |
| Races and minecart rides (research 2026-12-08) | **Decided: they stay single-player detours.** Running everyone at once is not viable: with 2+ players no AI racer spawns (`code_7BD0.c:907`, `code_6650.c:137`, `code_52B0.c:108`), and the race controller `func_race_8002D778` goes to a state with no case, so the finish soft-locks (0x8002D8E8-0x8002D910). Only player 0 is frozen at the end, player 0's coins decide the result, and the minecart is bound to `character_change_array[0]`. **Exits, all eight maps:** a loss calls `806ACC00(1)` (`code_ACDC0.c:720`, 25 instr), which spawns vanilla's Try Again dialog (`806ACCE8`: A = `805FF378(current_map,0)`, B = `805FF544`). A win calls `805FF544` (`code_3C10.c:415`), which goes to the container map in `D_807447A0`. Per-family deciders: beetle `func_race_80024634`; Factory car 0x800289F0-0x80028A14; Castle car `func_race_8002B76C`/`8002E8EC`; seal `func_race_8002A0AC`; minecarts `806C4414` (`done/code_C8C10.c:194`). Reward bananas are tagged to one Kong (`code_135D30.c:43,56,103`), so a different Kong must never play a race. Detours merge every controller into player 0, so the Try Again dialog already lets the next player take over. End-to-end co-op verification for Diddy's minecart and Tiny's beetle race is in progress. **Re-assessed 2026-12-19 (the user asked for 4P splitscreen races and carts):** the race inits are already multiplayer-aware - beetle `func_race_8002E2C8`, seal `800292D0` and Castle car `initializeCastleCarRace` set `numRacers = cc_number_of_players` and spawn one vehicle/tracker per player (`unk28` = player index); race HUD and checkpoints are per player. What breaks: the AI racer is spawned only when `cc_number_of_players == 1` (beetle `0x8002E328`, seal `0x80029388`, Castle `0x8002A708`); the controller `8002D778` sends a race with no AI to state 6, which has no case (the soft-lock, `0x8002D8E8`-`0x8002D910`); `8002D524` ends the race when N-1 racers finish on the SAME frame, so with 3+ racers it never ends; the deciders read slot 0 as "the human"; every win/lose pose is `setAction(..., 0)`. Estimated per game: beetle races (Aztec `0x0E`, Caves `0x52`) MEDIUM, about 6 `us.toml` hooks (spawn the AI in co-op too, end on the first finisher at `0x8002D6E8`); Japes minecart MEDIUM (carts are already per player; one 23-instruction patch); seal and Castle car MEDIUM; Fungi cart MEDIUM+; Castle minecart and Factory car HARD; Minecart Mayhem medium-hard. Every converted game also needs: a co-op entry list like `map_is_coop_boss` that survives the Try Again reload, its map in the knock-out routing, and the minigame coin counter (HUD item `0xB`) in `ss_adventure_hud`. **Beetle races done 2026-12-19, autotest-verified 4P** (`race_lose_aztec`, `race_retry_aztec`, `race_lose_caves`; 1P calibration unchanged): (a) entry like a co-op boss - not splitscreen-eligible, so the detour bookkeeping saves positions and Kongs, and `splitscreen_decide_player_count` makes it multiplayer with everyone as the race's Kong (`map_coop_race_kong`: Tiny for Aztec, Lanky for Caves; `map_is_coop_single_kong` covers bosses and races at every site that treated bosses specially, including the real flag block so the banana is kept); (b) the AI beetle is required, not optional: its own actor (`func_race_80024690`) drives the result, cutscene, banana flag and exit, so co-op spawns it too with N + 1 racers (us.toml hooks at `0x8002E310`/`0x8002E328`, `ev=race_init racers=5` in 4P); (c) correction to the note above: `8002D524` counts every racer finished so far, not those finishing on one frame; with N + 1 racers it would run until all but one finished, so co-op ends at the first finisher (`L_8002D6E8`, `ev=race_end`) - the 1P rule generalised: the team wins if a Kong is first and the shared coin counter has the coins; (d) controller state 3 goes straight to 4 on both beetle maps, so the no-AI soft-lock (state 6) never applies; state 4 freezes every human racer by player index; (e) Try Again reloads the race from itself, which the capture in `805FF5A0` keeps co-op (`ev=race_retry`); (f) the beetle's bump knocks back the player it hit, not player 0 (`0x800248FC`, `ev=race_bump`; not yet exercised by a scenario). Only player 1 does the win/lose pose. **The Jungle Japes minecart done 2026-12-20, autotest-verified (`cart_lose_japes`):** (g) the map already spawns one cart per player (`806C8984` -> `806C7B50`), but each cart's rider index `aaD->unk8` is the spawn call's constant 0, so every cart boarded player 1 and player 2's vehicle stayed NULL (crash in `func_minecart_80027E04` reading `vehicle->unkB8`). The cart's tick hook sets the index from `aaD->unk4` before it boards; it cannot be done at the spawn, where `character_change_array[i].playerPointer` is still NULL for the player being spawned; (h) each cart's tick runs as its rider (`ss_as_player1_begin`, flags 1|4|32), and the ride core's camera `PaaD` read (`0x80024338`) is redirected to the cart's own player; NOT flag 16, because the boarding `setAction(0x45, cart, unk8)` indexes the rebased array; (i) Squawks at the end (`806C4414`) stops and poses only `character_change_array[0]`; the others rode on into the exit zone past him, so the END branch now stops and poses everyone (`0x806C455C`, `ev=cart_end`); (j) the team coin count (`D_80750AC4`) is drawn in every viewport on the races and the ride, since `806F8BC4` does nothing with 2+ players. Still single-player detours: the seal race, the Factory and Castle car races, and the Fungi and Castle minecarts (their cart is placed by the map setup, one per map; Castle's also reverses the shared track in place) |
| Baboon Blast for every player | Done 2026-12-20, autotest only (`blast_lose_<level>`, `blast_hold_japes`; AUTOTEST.md). User: a DK on a Baboon Blast pad takes everyone in, split screen, whatever Kong the others are; a fall blacks that player's tile until all have fallen or someone wins. **Entry:** the pad's condition `0x12` already passes for any DK locked on it. The course was a single-player detour as the Kong the `805FF5A0` capture guessed: a 2P entry logged `how=near kong=1`, Diddy, who cannot finish it. The seven courses are now in `map_coop_race_kong` (mod), so everyone enters as DK. **Measured with a probe scenario:** (a) the intro cutscene (`80627F04` case 0) writes player 1's PaaD launch block (0x6C speed, 0x70 yaw, 0x74 vertical) and calls `setAction(0x17)` for player 1 alone; (b) in 2P that launch died on its first frame (cs `0x44` -> `0x1E`, `806D91A4` seeing `unkFC`), because player 2 on the same spawn is a wall: the actor-vs-actor test (`code_7BBD0.c:40`) skips only actors at `noclip_byte` 1; (c) but 1 also drops the floor on some courses (Factory: a waiting Kong fell through the spawn), and a Kong's own value is `0x3C` (`806C8D20`); a launch restored with 2 flew through its barrel; (d) a cannon barrel holds one Kong: it takes its occupant while idle (cs 0), then turns non-solid, so a second Kong flies through and falls; (e) six courses end on a trigger with action type 12 (message 4 to the loading-zone controller -> `805FF9AC`), which fires only when someone enters it; on Galleon and Castle the zone also carries action type 6 (message 2 to the trigger handler, `8072EC94(id, 0)`) and switches itself off when it fires, so the second faller hung in the water in flight state (`ev=trigmiss ... active=0`); (e2) a launch made while another Kong stood on the spawn died on its first frame (cs `0x44` -> `0x1E`) even with that Kong at `noclip_byte` 1, when the window opened on the launch's own frame: the launcher still carried `unkFC` from the frame before (`fc=1` at launch, Japes 3P), and the flight handler `806D91A4` drops a Kong with `unkFC` set into a fall (`806CFF1C`). Every launch after a knock-out (the knocked-out Kong is back on the spawn) failed this way on Castle and Caves 2P; (f) Crystal Caves has no zone: prop script `80645700` watches player 1 alone. **Fix** (patches_ui.c `ss_blast_*`): players 2-4 wait frozen on the spawn, and the engine launches each with player 1's launch block once the first barrel has been idle 15 frames with nobody flying near it. While a launch leaves the spawn (the intro's from the course's first frame, and each of ours), everyone else there is non-solid and pinned, then gets `0x3C` back. A fall (`patches_lightning.c` case 4 -> `ss_blast_fall`; Caves: patched `80645700`, verified) knocks the faller out while anyone else is in. The fallers are the players the zone says are inside it who are in play (launched, not out, not in a barrel, not a launch still leaving the spawn); an earlier "50 below the spawn" rule refused Castle's real faller (zone fired at y ~175, spawn 215) and sent everyone out. A self-disabling fall zone is switched back on while anyone is in (`ss_blast_rearm_falls`, patches_lightning.c). The window opens 4 frames before each of our launches, as the intro's is open from the course's first frame, and the launcher's `unkFC` is cleared as it goes; a launch that dies on the spawn anyway is made again, up to 3 times (`what=relaunch`). The last fall, or any fall after a Golden Banana was collected on the course, runs the vanilla exit. Frozen players do not count as inside a trigger zone on a course (mod `8072EA90`, `trigger_skips_player`). A barrel holds its shot while the barrel it aims at (the nearest one ahead along its yaw) is busy or another Kong is flying that line (`us.toml` `0x806801C8`, `ss_blast_fire_blocked`). A press made while held is remembered and pressed again (`0x806801A0`), so it goes as soon as the way is clear. Log: `ev=blast`, `ev=knockout why=fell`. **Not verified:** a real win (the scenarios cannot aim; the win test is the Golden Banana total rising), and how pinned waiting players look during the intro on Factory. **Results** (2026-12-20): `blast_lose_<level>` PASS 2P on all seven courses, Japes 1P/3P/4P and Castle 4P; `blast_hold_japes` 2P and `coop_smoke` 2P PASS. |
| Kongs carry Kongs | Done 2026-12-20, autotest only (`coop_kong_carry`; AUTOTEST.md). User: with both Kongs standing still, B lifts the other Kong with the small-barrel animation, carries it overhead, and B throws it as far as a barrel, hurting it with the knockback animation. **How a barrel is lifted** (decomp, and RecompiledFuncs where GLOBAL_ASM): the barrel's post-update (`8067A1DC` case 9) queues message 0x1000 to a Kong facing it, which the Kong's next pre-update (`806794EC`) turns into `D_807FBB70.unk1C = 1` and the barrel at `D_807FBB90`. B in the idle and walk input sets (`806E41EC`) then calls `setAction(3)` (always allowed with 2+ players), and its handler `806EC8C4` plays animation 0x2B into cs 0x47. At progress 2 the target becomes `PaaD->unk1AC`; cs 0x48/0x49 carry it, each frame sending it a type-0x20 "set position" message at the hand bones (`806CEE64` -> `806CEFBC` -> `8067A70C`), which moves any actor. B goes to cs 0x4B, which calls `8067A784(carrier, carried, y_rotation, vy, forward)` (DK and Lanky 40/240, Diddy 40/160, Tiny 40/120, Chunky and Krusha 100/400). A Kong never offers itself (the Kong collision table has no type-9 entry). **Fix** (patches_ui.c `ss_carry_*`, Adventure splitscreen only): a standing Kong (cs 0x0C) with another standing Kong within 40 units, 20 up or down and 45 degrees of its heading is sent the barrel's 0x1000 offer; the B press, lift, carry and throw animations are then the game's own. The carried Kong is frozen, non-solid (`noclip_byte` 1) and its fall cancelled each frame. The throw message (`8067A784`, patched, verified) is noted, and the release becomes a hit from the carrier: `setAction(0x2E)`, the game's hurt (one segment, knockback animation 0x24 in cs 0x31, 100 frames of invulnerability). **Measured** with a per-frame probe on the flight: (a) the knockback's speed is not `unkB8`: cs 0x31's handler `806D6F64` (state table `0x80750B50`, read at runtime) rewrites `PaaD->unk4 = D_8075305C[k]` (140) every frame, and the steering `806CCC54` -> `806CD424` clamps `unkB8` to `PaaD->unk38`, a top speed the hurt never sets (it keeps the last ordinary state's, 140 for DK). `806D6F64` is patched (verified) to use the thrower's barrel speed, and `unk38` is raised for the flight and put back on landing; (b) the knockback's move (`806CC970`) goes along `y_rotation`, reversed when that is more than 90 degrees off `unkEE`, while the hurt turns `y_rotation` to face the attacker, so a carried Kong facing anywhere swung round in 90-degree steps. It is now turned to face its thrower; (c) a flight started 20 units out began inside the carrier's collision; it starts 36 out. **Result** (2026-12-20, 2P, DK throwing DK on open ground): 6 units a frame for 24 frames, landing 183 units from the thrower, one segment lost per throw. A barrel's first bounce comes at about 60-90 units and it bounces on. Two Kongs facing each other who both press B inside the lift window each start lifting the other (each was offered the other); before the grab the higher player number gives way, as does a Kong lifting one that is busy lifting someone else, and a lift whose target is no longer standing free is dropped, all through the lift's own abort (`806DA4D8` finds no actor for a NULL target and returns to the normal state; `what=cancel`). Put down (Z) or dropped (the carrier hurt, `806CF42C`) simply lets go. B next to a Kong that is walking punches as before (friendly fire). Only Kongs (and Krusha) lift or are lifted: in the user's first session Kongs lifted a standing Rambi (it idles in cs 0x0C too), so `ss_carry_free` now also requires `current_character_index < 6` (`rambi_wall` 2P: `rambi_not_lifted`). Log: `ev=carry`. **Not verified:** feel, the carried Kong's pose, and throws by Kongs other than DK. |
| Tree climbs stall when another player jumps | Done 2026-12-20 (`coop_tree_climb`: FAIL before, PASS after). User: "climbing trees sometimes stalls partway through climbing". Their log: cs 0x59 (tree climb, `806DD24C`) dropped from progress 3 to 0, the grab animation with the stick ignored, while the other player was airborne (DK Isles t=3835-3870, 35 ticks, player 2 in cs 62; Japes t=6168, the same tick player 1 jumped at the tree). Progress 0 is set only by the grab action `806ECC48` (action 0xB in `action_initiation_function_list`, read from the ROM). **Cause:** `8072F120` (code_133A90.c:127) runs the climbable check `8072F230` for every player, but is called from one player's tick (code_CEAE0.c:418) and gated on that player alone: state flag 0x80 (the airborne states) and `PaaD->unk100 == 0`. The climb handler re-arms `unk100` every frame, so in single player a climber never re-grabs its own tree, but another player's jump runs the check for the climber too. **Fix:** a `us.toml` hook at `0x8072F188` (the loop's own "player absent" skip) leaves out every player but `cc_player_index` in Adventure co-op (`ss_climb_skip_other`, recomp_api.cpp); Kong Battle keeps the vanilla loop. It also covers vines (action 0xC, cs 0x57), and stops another player's jump making Rambi or Enguarde grab a tree, which the per-player gate excludes. Log: `ev=climbskip`. **Not verified:** vines in co-op by hand. |
| Rhino walls won't break (Rambi) | Not a bug (2026-12-20, `rambi_wall`, 1P and 2P). Hut wall prop 237 on Japes breaks only for the charge, cs 0x2F (Z held, then B: `806E41EC`); B alone is a headbutt (cs 0x29), which the walls beside the crate (props 53/54, already broken on the user's save) accept but 237 does not. The user's Rambi pressed B without Z every time (`ev=input`: no `B,Z` while `kong=6`). Same in 1P. |
| Co-op health 10 hits per melon | `8070943C` (segments per melon) returns Kong Battle's 10 with 2+ players. It now returns 4 in Adventure splitscreen: 1 melon = 4 hits = 2 pips, as in single player (patches_ui.c). **Awaiting play-test** |
| Tag Barrel wrong-slot swap | Cause found 2026-10-26: selection `806836D0` changes the Kong of `gCurrentPlayer`/`cc_player_index`, stale in actor context (= last player ticked). The `[kongswap]` probe DID fire: always slot 1, `cc_player_index=1`. Fixed by `us.toml` hooks that run `8067B100` on the barrel occupant for the duration of `806836D0` and restore after; input and `unk2E2` re-indexed. Cutscene scoped to the occupant's camera (playCutscene + 8061DBD4 wrapper, patches_interpolation.c; the wrapper must also swap `D_807476FC` back to the map camera data or `8061F53C` crashes). **User-confirmed 2026-10-26** |
| Tag Barrel stuck (3P, 2026-11-01) | Cause: cutscene end sets letterbox fade `D_8076A0B3 = 0xFF`; only the 1P letterbox draw decays it, so in splitscreen `805FCA64` (getCutsceneBarState) stays false and `806836D0` never takes input. Ten callers gate on that predicate (health handling included). Decayed in the `805FD088` patch (patches_ui.c). Log: `ev=lbdecay`. **Awaiting play-test** |
| Vines swing only for player 1 | `80698120` (unmatched) tests `gPlayerPointer` / `character_change_array[0]` throughout. The four matched wrappers now run it with the vine's actual rider as "the player" for that call only (`ss_vine_tick`, patches_main.c). Log: `ev=vine`. **Awaiting play-test** |
| Player 2 camera tilted (3P) | Cause (2026-11-01, `ev=camroll`): the up vector comes from the camera actor's `x_rotation`, and `8068BBF8` eases it (lean while turning or swinging, back to 0 otherwise) only `if (gPlayerPointer == CaaD->unk0)`. Other cameras' roll latched at ~12.5 degrees after vines. `us.toml` hook at `0x8068BDE0` runs the block for any player's camera, except on Galleon's sway maps. **Awaiting play-test** |
| Tag Barrel overlay in the wrong screen / not centred | Cause (2026-11-01): the overlay `80683AD8` lays out from the full screen size and draws through the full-screen ortho projection, so in splitscreen it fell wherever "bottom-centre" was. The `8068C20C` (overlay drain) patch wraps that one entry in a 4:3 viewport centred in the occupant's widened tile (`ss_barrel_overlay`, patches_ui.c). **Awaiting play-test** |
| Tag Barrel blacks out the other screens | Measured (`ev=chunkdraw flags=0` on every viewport during `cs=0x42`): the barrel clears `global_properties_bitfield` bits that the per-viewport map draw (`8062CA70`) reads. `ss_viewport_draw_flags` (patches_main.c) gives non-occupant viewports the last pre-barrel flags. **Awaiting play-test** |
| Sub-areas pull everyone along | **Decided 2026-11-01: keep dragging everyone.** Independent sub-areas would need two maps loaded at once, which the engine cannot do, and the user rejected pausing the others |
| Ammo only for player 1 | Measured: player 2's ammo was 0 for a whole session. Spending and pickups are already per player; records 1-3 are never loaded from the save. 2026-11-01: players 2-4 copy player 1's consumables once per session (`ev=ammoseed`); every change is logged (`ev=ammo`). **Awaiting play-test** |
| Crash: access violation in VCRUNTIME140 `memcpy` (+0x10e4b) | Seen twice on 2026-11-01 (06:06, and 07:37 as player 3 finished a Japes bananaport, `actor_prog=4`). Cause unknown, because WER doesn't name the caller. The crash recorder and `ss_crash.py` were added to name it on the next occurrence |
| No gun (or oranges) in Adventure co-op | Cause (2026-11-01): `80714608(0)` is Kong Battle's "no-weapons match" test (`np >= 2 && D_807552E4.unk0 == 0`). The settings block is never written in Adventure, so it read 0, and 19 weapon and pickup sites behaved as a melee match. Patched to return false in Adventure splitscreen (patches_ui.c). **Awaiting play-test** |
| Personal pause / leaving a session | 2026-11-01. Start (`806E6234` patch) opens a per-viewport menu (Resume / Game Totals / Save Game / Leave Game) and freezes only that player through `PaaD->unk1F4 & 0x20` (patches_ui.c `ss_pause_*`). Leave benches the controller in the host (README base change 8), and reloading the map drops the player; the mod compacts Kongs and positions (`ev=leave`). **Awaiting play-test** |
| Co-op death / revive | 2026-11-01. Every co-op death ran **Kong Battle code**: overlay calls compile as direct calls (`func_multiplayer_80026D40` respawn at the exit farthest from others, `80026B0C` scoring, `80026E20` hit tally, `800268C0` writing overlay data, gated on the `0x04000000` bit the mod sets). Those four are patched (patches_ui.c). Adventure death now respawns the player at the last Tag Barrel they left, else where they arrived (`ss_coop_respawn`, `ev=respawn`). **Awaiting play-test** |
| Players 2-4 had no Chimpy Charge, Lanky B move or Primate Punch; their rainbow coins were lost | 2026-11-28, see §6 "Per-player progress records". Records 1-3 are now a per-frame copy of record 0 (`ss_coop_progress_share`), and the rainbow coin writes record 0. Log: `ev=recleak` must never appear (`ss_logcheck.py` fails on it); `ev=recshare` proves the copy ran. **Awaiting play-test** |
| Co-op boss fights | 2026-12-08, the user's 2026-11-28 spec: one shared fight. **(1) Door:** `8064EB9C` (condition 0x06) is patched to be TRUE when ANY player is the boss Kong (Krusha counts as Chunky). Before, only player 1's Kong counted. **(2) Entry:** the seven level-boss maps (`map_is_coop_boss`; not the spider, which is already eligible; not K. Rool) stay off the eligible list, so `805FF5A0` still saves positions and captures who entered. It also captures the boss Kong from `D_807446F0` (the door's own table). `splitscreen_decide_player_count` then runs the map multiplayer, with everyone as that Kong (`ev=bossentry`). **(3) Return:** the Kong snapshot is frozen and the pending positions are kept while on a boss map, so a lost fight puts everyone back in Troff 'n' Scoff as before. **(4) Flags:** boss maps are in the flag-block cache, or the key would go to the throwaway block. **(5) Death:** the `80712830` boss branch knocks the player out while others fight (`ss_coop_boss_knockout`, `ev=knockout why=boss`); the last one out takes the vanilla exit. Falls stay respawns. **(6) Per-boss player 1 (audit 2026-12-09, `gPlayerPointer` counts in `src/boss/`):** Army Dillo 0 and the spider 0: no player-1 reads. Dogadon 3: only the arena clamp (`Dogadon.c:190`), so players 2-4 are not held in bounds. Pufftoss 8: aim and the intro/outro animations, not the hit. **Mad Jack 17: the hit itself** (`locked_to_pad` at `0x80034C28`, control state 0x33), and the switches light around player 1's square (`800330D0`). Only player 1 could damage him, and nobody could once player 1 was knocked out. **Fixed:** `us.toml` "Co-op boss fights" brackets his update with `ss_as_player1_begin`/`end` (flag 1). The target is an active player on a switch pad, else the latched target (slot 54), else the nearest active player. **King Kut Out 21: unresolved.** His controller `80031AA0` moves player 1 onto him, changes player 1's Kong per round (`806C8E58`/`806F09F0`), and scores the hit on player 1's control state 0x45 (`KutOut.c:233`). A swap there could strand a player mid-sequence, so it waits for a play-test. Still unknown: intro cutscenes and fixed cameras. **2026-12-19, autotest-verified on Army Dillo (`boss_lose`, `boss_win`, 1P and 4P):** knock-outs, the last death taking everyone to Troff 'n' Scoff, and a collected key taking everyone back to Japes all work. Found and fixed on the way: in multiplayer the death state's handler `806D7A28` calls `80712830` every frame (`code_D78D0.c:1738`), so the last player's death re-requested the exit each frame; every `805FF378` resets the pre-load countdown `D_8076A0B2` to 3 and the load waits for 0, so the exit stalled until the `u8` progress wrapped (250+ ticks), and one run crashed in a knocked-out player's floor collision (`806686F4`) meanwhile. The boss branch now returns while a load is pending. **2026-12-19, the other bosses (`boss_lose_<level>`):** a knocked-out player stays in the world at their respawn point, and the boss kept hitting them: in Dogadon (Aztec) 4P, player 2, already out with health refilled, took a hit 14 ticks later (state `0x31`, health 4 -> 2, knocked 64 units). That is a second death waiting to happen. `ss_respawn_track` now keeps the game's own post-hit invulnerability timer `PaaD->unkD4` running for knocked-out players: `806EB400`, the gate in front of every hurt action, refuses them, and enemy AI skips the player. Only the instant death (action `0x3F`) gets past it. This should also end the arenas' "enemies push a knocked-out Kong". **Awaiting play-test** |
| 4P runs out of heap in the big levels | Found by autotest 2026-12-19 (`boss_lose_factory` 4P, crashed twice on arrival in Frantic Factory; 1P passes the same route). **Fixed and autotest-verified 2026-12-19.** The crash is a write to N64 address `0x14`: `8065E634`, the geometry cache's insert (`code_61AA0.c`, under the per-view chunk walk `80655410` <- `80653B80`), stores through `_malloc`'s result at `0x8065E6A8` without checking it. `_malloc` best-fits arena 0, evicts geometry on failure (`8061116C` -> `8065EA44`), and returns NULL at `0x80611120` once nothing more can go. In the recompiled engine a NULL write lands outside the 512 MB of mapped RDRAM, an access violation. Four views keep the union of four visible chunk sets loaded, and the frame's two display lists were `_malloc`'d at `n * 12000` Gfx each (the recomp's quadrupling of vanilla's `n * 3000`), 768 KB in 4P against 192 KB in 1P. Measured use is a tenth of that: the heartbeat's `dl=`/`dlpk=` peaked at 4,434 Gfx in 4P. **Fix:** `805FE544` (patches_main.c) points both lists at a static pool in patch memory (`ss_dl_pool`, 2 x 48,000 Gfx) whenever the request fits, which it always has (`n * 12000`, or the flat 24,000 of `D_807FBB64 & 1` maps such as Mad Jack's). The renderer already submits a root list from patch memory (`boot_logos_patches.c`), and no reader of `D_8076A050` frees it. After the fix, Factory 4P keeps 1.2-1.3 MB of arena 0 free with a 680 KB largest block (`hfree=`/`hbig=`/`hmin=` in the heartbeat, KB), and the run PASSes. Probes left in: `ev=malloc_fail` (us.toml hook on `_malloc`'s NULL return) and `ev=dl` at 50/75/90% of the list |
| Player 1 loses a health segment on co-op arrival | Found by the first automated play-test, 2026-12-13. **Fixed 2026-12-14, verified by autotest.** Not the arrival itself: Kong Battle's Kong-vs-Kong combat. Everyone lands on one point (`splitscreen_share_arrival_point`), and on the first tick player 2's hitbox overlaps player 1 with hit kind 5. `8067A1DC` then queues collision type 8 on player 1 with Diddy as the source, `806794EC` passes it to `80679DC4`, that calls setAction(0x2E), and `806EE7F4` -> `806EEAF8(1)` takes a segment and knocks player 1 back (cs 0x31). Traced with throwaway probes on `setAction`, its call sites and the collision queue, because N64Recomp does not set `$ra`. Fix: in Adventure co-op `80679DC4` returns at entry when both victim and source are player actors (`ss_drop_player_hit`, us.toml "Players cannot hurt each other"); each drop logs `ev=pvp_drop`. Kong Battle keeps vanilla PvP. `coop_arrival_health` now PASSes in 1P-4P, with one drop per pair of Kongs (2P 1, 3P 3, 4P 6), so before the fix every player but the last lost a segment. A co-op player's orange grenade hurts the other players (`code_A2F10.c`, about line 286: setAction straight from the explosion, sparing only the thrower); that is now the design, see below. **Refined 2026-12-19: friendly fire is allowed, incidental damage is not** (the user's 2026-12-18 decision). Dropping every Kong-vs-Kong hit also dropped deliberate attacks: autotest `coop_friendly_fire` 2P measured a punch logged as `pvp_drop src_cs=38` with player 1 keeping 4/4 health. The hit kind and `80679DC4`'s third argument are the same for a punch and for idle body contact (kind 5, `a2=0`), and the handler table `D_80750B50` has no "attacking" flag (dumped from the ROM). So `ss_drop_player_hit` now lets a hit through when the source is in an attack state, each traced in the decomp: Simian Slam `0x1C`, Primate Punch `0x24`, the ground combo `0x26`-`0x28`, running attack `0x29`, aerial attack `0x2A`, roll `0x2B`, Chimpy Charge `0x2E` and Krusha's charge `0x2F` (`ev=pvp_allow`). Anything else, standing or walking into someone included, is still dropped. `coop_friendly_fire` and `coop_arrival_health` both PASS 2P |
| Krusha as a co-op player | 2026-11-27, see §7. Krusha is Chunky's double: Chunky's record, moves and content, and never in play with Chunky. He unlocks at 15 fairies and adds a player while Chunky is locked; once Chunky is free he is a 6th Tag Barrel slot. 43 `us.toml` hooks, the `806F1250`/`806F12FC`/`80683A80` patches, and the progress mirror (`ss_krusha_progress_mirror`). Log: `KONG_ALIAS` must never fire for Chunky + Krusha. **Awaiting play-test** |
| Co-op team sent from Creepy Castle back to its lobby on arrival | Found by autotest 2026-12-19: `boss_lose_castle` 2P and 4P reached the Castle Lobby (193) about 160 ticks after entering Creepy Castle, three runs out of three; 1P passes. **Fixed and autotest-verified 2026-12-19**: `boss_lose_castle` PASS 4P and 2P, through Castle, Troff 'n' Scoff and King Kut Out. Castle's entrance from its lobby is a scripted door, prop 201 (script dumped by `ev=propscript`): state 1 + a player within 250 -> open, cutscene 29, `setAction(90, NULL, 0)` (control state `0x88`, the walk out of the doorway); later, armed, a player TOUCHING the door (condition `0x10`) -> cutscene 30, walk in (`0x87`), then execution `0x8D`, which leaves the level (`80600044` -> `805FF378(lobby, 1)`) with no `0x400` test. Every co-op player spawns inside the doorway, but prop execution `0x19` hardcodes player index 0, so only player 1 walked out; players 2-4 stood in the door until it armed. Found with two probes kept for next time: `ev=mapreq` (the native caller chain of every map request, named through the `.map`) and `ev=propexit`. Two earlier theories were wrong and their changes reverted: Kongs shoved into an exit zone (an arrival lockout grace), and the lockout-exempt lobby zone `0xB` (gated; it never fired). Fix (`ss_prop_action_also`, recomp_api.cpp): a prop script's action 90 is replicated to every player, with player 1's walk-out block `PaaD+0x220..0x234` copied first, because `806F0700` teleports the Kong to `unk22C` (written for player 1 only, e.g. execution `0x78`): the action alone put players 2-4 at (0,0,0) to fall out of the world. Troff 'n' Scoff's door (prop 15) takes the same path. Log: `ev=propaction_also` |
| 4P hangs in Crystal Caves (audio thread spins) | Found by autotest 2026-12-19: `boss_lose_caves` 4P hung three runs out of three about 20 ticks after the Caves intro cutscene (map 72); 1P passes. **Fixed and autotest-verified 2026-12-19.** The new all-threads hang record (`dk64_crash_record_hang`, main.cpp) showed every renderer thread idle and the game thread in `osRecvMesg` (80610268, waiting for graphics task 0x4D2), but the AUDIO thread running, at the head of `_n_handleEvent`'s loop under the event pump `80735CF4`. The runtime runs one N64 thread at a time, so a spinning audio thread starves the scheduler and the frame's 'task done' never arrives. A bounded-loop probe (`ev=snd_spin`) caught it: `kind=pump evt=65535 delta=0`, 50 of 64 sound states allocated and 6 playing. Type -1 / delta 0 is what `alEvtqNextEvent` returns for an EMPTY queue; libultra's own comment there blames an overflow. The sound player's event queue had 0x40 items for a 0x40-state pool (`80600D50`, patches_heap.c, config +4); when the free list runs out `alEvtqPostEvent` drops the post silently, and once the dropped post is the player's self-perpetuating frame tick (type 0x20) nothing refills the queue and the pump spins. Dropped STOP/END events also leak states. **Fix:** 0x100 items, from a static patch buffer (`ss_snd_events`, handed out by a us.toml hook at `0x80735B48` in `80735AA0`) because the audio heap has only 1,888 bytes left after setup (`ev=audioheap`; the first build that asked the heap for them crashed at boot in `alEvtqNew`). Belt and braces: the pump turns an empty queue's type -1 into the tick, which it re-posts (`ss_snd_rearm`, `ev=snd_rearm`), and the spin probes stay in as a backstop. Verified: `boss_lose_caves` 4P PASS, no `snd_spin` or `snd_rearm` |
| 4P crash or hang as a full-screen cutscene hands back to the split | Found by autotest 2026-12-19 (`cs_sweep_japes` 4P crashed twice within 10 ticks of cutscene 8 ending, in the sprite draw `80715E94+0xE81`, writing through garbage `0x15DEBDAF`/`0x10003666`; `boss_lose_caves` 4P hung twice as the Troff 'n' Scoff arrival cutscene ended, the game thread in `osRecvMesg` inside `80610268` waiting for graphics task `0x4D2`, recorded by the new hang recorder). **Fixed 2026-12-19.** Full-screen dialogue holds `D_80750AB4` at 1 around the viewport loop, and two allocators size per-view buffers by that byte: sprite creation `80714D08` (`code_119370.c:335`, `unk0[i]` for `i < AB4`, `unk20 = AB4`) and prop creation `806368F0` (`code_36880.c:1683`). A sprite spawned DURING the draw got one view's buffers; the update (`80715270`) resets the view counter `unk21` each frame and the draw indexes `unk0[unk21][frame]` once per view, so after the split returned views 2-4 read unallocated slots: the draw filled that 'buffer' (the crash) and emitted `gSPDisplayList` to it (the hang). **Fix:** the loop tells the host the true count (`recomp_ss_set_fs_views`, `patches/syms.ld`), and us.toml hooks after each of the four `lbu AB4` in the two allocators use `max(loaded, true count)` (`ss_fs_alloc_views`, recomp_api.cpp); the draw loop still sees 1. A guard in the draw at `0x80715FE8` takes the function's own early-out for a view a sprite has no buffer for (`ss_sprite_view_guard`). Hooking the loop bound instead was rejected: every other in-loop reader of AB4 would then see N during full-screen. Verified: `cs_sweep_japes` 4P PASS, all 45 cutscenes, 32+ `ev=fs_alloc site=sprite ab4=1 views=4`, no `ev=sprite_view_skip` |
| Squawks/Poly text bubble unreadable; cutscenes run fast in co-op | Bubble is a 1P box clamped to `character_change_array[0].unk270` (`806A4DDC`). 2026-10-29: full-screen dialogue - while a bubble is queued (and for the rest of that cutscene) player 1's viewport becomes the union of all viewports and `D_80750AB4` is 1 for the viewport loop only (`ss_fs_*`, patches_ui.c). Log: `ev=dialogfs`. **2026-12-19, autotest-verified 1P and 4P:** (a) every story cutscene goes full-screen, not only those with a bubble (`is_cutscene_active == 1` and not the Tag Barrel's no-freeze flag 8 in `D_807F5CF4`); (b) a bubble shown outside any cutscene is detected by its actor (`ACTOR_TEXT_BUBBLE`, not in delete state 5), because it was often not in the overlay queue when sampled - `ev=dialogfs_miss` showed a queue of 1 entry, so the 8-entry limit was not the cause; (c) the cutscene clock ran once per camera, N times a frame (`cs_sweep`: 1P 99% of the expected length, 4P 24%) - now only the first camera to tick each frame advances it (`ss_cs_clock_owner`, `patches_interpolation.c`), 4P 99%; (d) any player's B closes a bubble, but not a B a paused player pressed to close their menu: `ss_pad_active_mask` (recomp_api.cpp) now also requires the player to have been active when the input was polled. Scenarios `cs_sweep`, `cs_text_any_player` (AUTOTEST.md). Still worth a look in a real play-test: how a full-screen cutscene looks |
| No life/item counts in Adventure splitscreen | `806FAB20` and `806F8BC4` are no-ops in multiplayer; Monkey Smash's HUD lives in the multiplayer overlay. 2026-10-29: `ss_adventure_hud` (patches_ui.c) draws Monkey Smash's layout per viewport - health pips, ammo, oranges. Log: `ev=advhud`. **Awaiting play-test** |

### Deferred by design

- **Boss battles.** No longer deferred. See the "Co-op boss fights" row under Open.
- **Sub-area transitions.** A genuine engine conflict, not a bug: DK64 sub-areas are *full separate
  maps*, and there is exactly one `current_map`, one actor world, one `exit_array`. "Only one area
  loaded at a time" and "players move between sub-areas independently" cannot both hold. Options:
  sub-areas drag everyone (works today); or the entrance only fires when all players are in the
  zone.
- **Per-player minigame coins (possible improvement, logged 2026-12-20).** The beetle races and
  the Japes minecart count every player's pickups into the one team counter `D_80750AC4`, drawn
  in every viewport. So a bigger team reaches the target more easily: on the passive minecart
  ride, 5 coins in 2P and 10 in 4P. The user decided to keep the team total for now, because the
  minecart is hard enough already. Per-player tracking would need one counter per player, indexed
  by the cart's or racer's player (`aaD->unk4` for a cart), at each coin pickup's write. The
  winner would then be judged on the best score, following the all-player minigame rule.

---

## Why Kong Battle is the reference case

Kong Battle works in multiplayer, including its warp pads. When an Adventure subsystem is broken,
**find the Kong Battle equivalent and diff the two paths** — that has produced the root cause more
than once.

| | Adventure | Kong Battle |
|---|---|---|
| Pad type | 5 | 9 |
| Dispatch | `setAction(0x1C)` | `setAction(0x1E)` |
| Sparkle actor | Spawns `ACTOR_BANAPORTER` | Never spawns it |
| Player resolution | Prop script, emitter hardcoded to `[0]` | `func_global_asm_8064BCB0` resolves first |
| Warp emitter | `func_global_asm_8063FA48` opcode 0x49 | `propScripts.c:2318-2336` |

Note the trap: Kong Battle has *real, working* warp pads (screenshot-confirmed), it simply never
spawns `ACTOR_BANAPORTER`. An early conclusion that "Monkey Smash has no pads" was wrong and cost a
cycle — it has pads on the type-9 path.

---

## Scaffolding to remove before release

- `mods/dk64_splitscreen_main_game/src/zz_test_force_unlock.c` — force-unlocks Kongs
- `mods/dk64_splitscreen_main_game/src/ss_telemetry.[ch]` — or set `SS_LOG_LEVEL 0`
- `ss_log_padwarp` in `src/game/recomp_api.cpp`
- `dbg_log` / `dbg_log_putc` / `dbg_start_logging` in `lib/RecompFrontend/recompinput`
- the `recomp_puts` tee in `src/game/recomp_api.cpp`
- the crash recorder `dk64_crash_veh` in `src/main/main.cpp` (and optionally `/MAP` in `CMakeLists.txt`)
- remaining ad-hoc `[probe]` / `[padc]` / `[retgt]` blocks in `splitscreen_main.c`
- automated play-testing (`src/game/autotest.cpp`, `mods/.../src/ss_autotest.c`, README base
  change 11): inert unless `DK64_AUTOTEST` is set, so it can ship, but it is a development tool.
  Decide before release. The `APP_FOLDER_PATH` and `DK64_CRASH_LOG` overrides are harmless to keep.
