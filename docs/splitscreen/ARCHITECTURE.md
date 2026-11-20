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

Current hypothesis (2026-10-26, awaiting capture): the warp block on 19 is gated by condition
`0x31`, which reads another object's script state via the slot table `D_global_asm_807F6240`
(`s16[600]`). The hook now also matches players standing on any object a `0x31` condition in the
block points at, and logs the block's conditions once per object per map (`ev=propblock`), so the
log states the trigger chain outright. The block is readable because the runner
`func_global_asm_8063E0D4` keeps it in `$s2` and `8063FA48` never writes `$s2`.

Other prop-script sites that also mean "player 1" and are worth checking against Funky/Cranky and
the Tag Barrel: opcode sending `0x400000` (`code_42630.c:1638`), and conditions `0x19 0x1A 0x1B
0x26 0x27 0x30 0x33 0x35 0x39 0x3C`, which read `gPlayerPointer` or `character_change_array[0]`.

### 4. Other shared state

| What | Where | Consequence |
|---|---|---|
| `getFlagBlockAddress` scratch buffer | `code_*` | Flag reads/writes collide; patched mod-side, gated on map |
| `PlayerProgress D_global_asm_807FC950[4]` | `variables.h:45` | Inventory. Deliberately forced to record 0 so inventory is *shared* — `SS_INV_MELON_PARITY` watches for it drifting |
| `not_in_zone` per trigger | `triggers.c:247-289` | ORed over all players then collapsed; a Kong parked on a foreign door's pad kills that entrance for everyone |
| `global_properties_bitfield` bit `0x400` | cleared only in `func_global_asm_806C90C4` | Gates every loading-zone message; runs per player with clear-then-maybe-set, so the last player's exit can latch it |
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
| Controller add/remove | Detect at startup; manual reassignment sticks |

### Open

| Symptom | State |
|---|---|

| Tag Barrel: occupant's 3D scene not widened (quarter screens) | User screenshot 2026-11-01, player 2 in the barrel: the spotlight, Kongs and black backdrop fill exactly the 4:3 mapping of the tile (x~195-792 px), and the strip outside it shows stale picture. So the occupant's tile pass is drawn as an un-widened viewport while the barrel runs, though `8062C29C` marks it `G_EX_ORIGIN_TILED`. Not diagnosed. Candidates: a viewport re-issued during the barrel without the alignment, or RT64 refusing to widen that framebuffer pair (`adjustRatio` needs a 4:3 pair scissor). The overlay's text (screen-space rectangles) was centred on the whole window; the overlay now lays out into a box-sized screen with one offset for rects and geometry (`ss_barrel_overlay`). **Text fix awaiting play-test** |
| Players 2-4's bananas, coins and golden bananas not saved | Found 2026-11-01. The HUD counters (items 0/1/7/8) point at `D_807FC950[p]` (`hud.c:161-162`), so pickups by player p went into an unsaved record while the collected flag was set. `us.toml` hook at the end of `806F833C` repoints them at record 0; the `changeCollectableCount` patch reads record 0 for the medal threshold. Log: `ev=bananas` (rec1-3 should stay 0). **Awaiting play-test** |
| Troff 'n' Scoff / hippo pad dead | See §5 for the full account. Not fixed: player 1 (DK, with Japes bananas) locked to the feeding pad on map 42 and nothing was fed, so the break is upstream of the hippo's feeding code (the 806BE09C hooks). `ev=hippo` (entry hook) now logs each tick's message queue, chosen player, banana count and state |
| Japes tunnel goes dark for the player inside | See §5 for the full account. Not fixed. Not lighting fades: the tunnel chunk is built dark (fixed 0.298, set at map load) and no lighting trigger fired. `ev=chunkdraw` now also logs `camlight`/`dark`/`lights` per viewport |
| Floating distance-rendered objects | Five hypotheses eliminated — see the playbook |
| Water/waterfalls change with player 1's view | Root cause found 2026-10-26: shared segment-2 camera block (§4). Earlier notes: user, 2026-10-26: "player 1 pans left -> waterfall/effects move RIGHT on player 2's screen; never the reverse". That is the screen-space weather/spray layer (drift = player 1's yaw delta), NOT the fluid scissor - the scissor fix shipped and changed nothing visible. Layer now clipped to player 1's viewport (`weatherClipToPlayer1`, patches_ui.c), **awaiting play-test** |
| Funky's/Cranky's shows the wrong Kong; any detour (Beaver Brawl) starts as player 1 | 2026-11-01: `8072EA90` patched (mod) to record the player inside a zone that fires; `805FF5A0` resolves the entering player trig > self > door (shops) > nearest-to-requester, for EVERY single-player detour, and the detour map spawns as that Kong. Log: `ev=detour how=...`. **Awaiting play-test** |
| Bottom tiles not widescreen | RT64 only widens full-width viewports. 2026-11-01: `G_EX_ORIGIN_TILED` (README base change 7) set per tile in `8062C29C`; HUD anchored per edge (`ss_hud_anchor`). **Awaiting play-test** |
| Minigames for all players | Requested 2026-11-01: every player joins any minigame/arena/race one of them starts; the best score counts, with ties going to the starter; an arena is won if anyone survives. **Battle arenas, 2026-11-01:** whitelisted (mod), so everyone goes in. A death on a minigame map (`D_807FBB64 & 0x400`) knocks the player out (black tile, frozen) while anyone is still in; the last one out runs the vanilla failure exit (`ss_coop_death`, patched `80712830`; `ev=knockout`). Play-test: worked for players 2-3. Player 1's fall ended the arena because the controller `func_bonus_80024E38` tests `gPlayerPointer` itself (`code_0.c:478`); a `us.toml` hook at `0x80025044` now defers to player 1's own knockout while others are in. **Awaiting play-test.** Bonus barrels and races still to do |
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
| Squawks/Poly text bubble unreadable | Bubble is a 1P box clamped to `character_change_array[0].unk270` (`806A4DDC`). 2026-10-29: full-screen dialogue - while a bubble is queued (and for the rest of that cutscene) player 1's viewport becomes the union of all viewports and `D_80750AB4` is 1 for the viewport loop only (`ss_fs_*`, patches_ui.c). Log: `ev=dialogfs`. **Awaiting play-test** |
| No life/item counts in Adventure splitscreen | `806FAB20` and `806F8BC4` are no-ops in multiplayer; Monkey Smash's HUD lives in the multiplayer overlay. 2026-10-29: `ss_adventure_hud` (patches_ui.c) draws Monkey Smash's layout per viewport - health pips, ammo, oranges. Log: `ev=advhud`. **Awaiting play-test** |

### Deferred by design

- **Boss battles.** Intended: all players spawn as the required Kong, each plays their own instance,
  first to win flips the flag. Feasibility of separate instances in one loaded map is unconfirmed; a
  shared fight may be the honest alternative.
- **Sub-area transitions.** A genuine engine conflict, not a bug: DK64 sub-areas are *full separate
  maps*, and there is exactly one `current_map`, one actor world, one `exit_array`. "Only one area
  loaded at a time" and "players move between sub-areas independently" cannot both hold. Options:
  sub-areas drag everyone (works today); or the entrance only fires when all players are in the
  zone.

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
