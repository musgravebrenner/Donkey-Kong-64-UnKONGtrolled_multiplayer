# Donkey Kong 64: Recompiled
Donkey Kong 64: Recompiled is a project that uses [N64: Recompiled](https://github.com/Mr-Wiseguy/N64Recomp) to **statically recompile** Donkey Kong 64 into a native port with many new features and enhancements. This project uses [RT64](https://github.com/rt64/rt64) as the rendering engine to provide some of these enhancements.

### [Check out the latest release here](https://github.com/Rainchus/Donkey-Kong-64-Recompiled/releases).

### **This repository and its releases do not contain game assets. The original game is required to build or run this project.**

<div align="left" valign="middle">
<a href="https://runblaze.dev">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://www.runblaze.dev/logo_dark.png">
   <img align="right" src="https://www.runblaze.dev/logo_light.png" height="102px"/>
 </picture>
</a>

<br style="display: none;"/>

_Thank you [Blaze](https://runblaze.dev) for supporting this project by providing Linux ARM64 and Apple Silicon macOS Github Action Runners!_

</div>

> **Note:** this is a fork adding **local splitscreen multiplayer to Adventure Mode**. See
> [Local Splitscreen Multiplayer](#local-splitscreen-multiplayer-fork) for what works, what doesn't,
> and what had to change in the base engine to make it possible.

## Table of Contents
* [System Requirements](#system-requirements)
* [Features](#features)
  * [Plug and Play](#plug-and-play)
  * [Fully Intact N64 Effects](#fully-intact-n64-effects)
  * [Easy-to-Use Menus](#easy-to-use-menus)
  * [High Framerate Support](#high-framerate-support)
  * [Low Input Lag](#low-input-lag)
  * [Instant Load Times](#instant-load-times)
  * [Linux and Steam Deck Support](#linux-and-steam-deck-support)
* [Local Splitscreen Multiplayer](#local-splitscreen-multiplayer-fork)
  * [Current Status](#current-status)
  * [Base Engine Changes Required](#base-engine-changes-required)
  * [Mod-Side Implementation](#mod-side-implementation)
  * [Known Issues and Remaining Work](#known-issues-and-remaining-work)
  * [The gPlayerPointer Sweep](#the-gplayerpointer-sweep)
  * [Shared Inventory](#shared-inventory)
  * [Development Notes](#development-notes)
  * [Debugging and Telemetry Framework](#debugging-and-telemetry-framework)
* [Planned Features](#planned-features)
* [FAQ](#faq)
* [Known Issues](#known-issues)
* [Building](#building)
* [Libraries Used and Projects Referenced](#libraries-used-and-projects-referenced)

## System Requirements
A GPU supporting Direct3D 12.0 (Shader Model 6) or Vulkan 1.2 is required to run this project. The oldest GPUs that should be supported for each vendor are:
* GeForce GT 630
* Radeon HD 7750 (the one from 2012, not to be confused with the RX 7000 series) and newer
* Intel HD 510 (Skylake)

A CPU supporting the AVX instruction set is also required (Intel Core 2000 series or AMD Bulldozer and newer).

If you have issues with crashes on startup, make sure your graphics drivers are fully up to date. 

## Features

#### Fully Intact N64 Effects
A lot of care was put into RT64 to make sure all graphical effects were rendered exactly as they did originally on the N64. No workarounds or "hacks" were made to replicate these effects, with the only modifications to them being made for enhancement purposes such as widescreen support.

#### Easy-to-Use Menus
Gameplay settings, graphics settings, input mappings, and audio settings can all be configured with the in-game config menu. The menus can all be used with mouse, controller, or keyboard for maximum convenience.

#### High Framerate Support
Play at any framerate you want thanks to functionality provided by RT64! Game objects and terrain, texture scrolling, screen effects, and most HUD elements are all rendered at high framerates. By default, this project is configured to run at your monitor's refresh rate. You can also play at the original framerate of the game if you prefer. **Changing framerate has no effect on gameplay.**

**Note**: External framerate limiters (such as the NVIDIA Control Panel) are known to potentially cause problems, so if you notice any stuttering then turn them off and use the manual framerate slider in the in-game graphics menu instead.

#### Widescreen and Ultrawide Support
Any aspect ratio is supported, with most effects modded to work correctly in widescreen. The HUD can also be positioned at 16:9 when using ultrawide aspect ratios if preferred.

**Note**: Some animation quirks can be seen at the edges of the screen in certain cutscenes when using very wide aspect ratios.

#### Additional Control Options
Customize your experience by setting your stick deadzone to your liking, as well as adjusting the X and Y axis inversion for aiming.

#### Low Input Lag
This project has been optimized to have as little input lag as possible, making the game feel more responsive than ever!

#### Instant Load Times
Saving and loading files, going from place to place, and pausing all happen in the blink of an eye thanks to the game running natively on modern hardware.

#### Linux and Steam Deck Support
A Linux binary is available for playing on most up-to-date distros, including on the Steam Deck.

To play on Steam Deck, extract the Linux build onto your deck. Then, in desktop mode, right click the DK64Recompiled executable file and select "Add to Steam". From there, you can return to Gaming mode and configure the controls as needed. See the [Steam Deck gyro aim FAQ section](#how-do-i-set-up-gyro-aiming-on-steam-deck) for more detailed instructions.

## Local Splitscreen Multiplayer (fork)

This fork adds **local splitscreen co-op to the main Adventure Mode campaign**. Each connected
controller drives its own Kong in its own viewport, playing through the real campaign together
rather than in an arena mode. The number of players scales with how many Kongs you have unlocked,
capped at 4 (the engine's limit) and further capped by how many controllers are actually plugged in:

| Kongs unlocked | Players |
|---|---|
| 1 | single player (vanilla) |
| 2 | 2 players |
| 3 | 3 players |
| 4+ | 4 players |

**Krusha** joins once you have rescued 15 fairies, which is the reward that unlocks him in Kong
Battle. He plays as Chunky's double: he shares Chunky's bananas, coins and moves, and opens
Chunky's switches and doors. He is never in play at the same time as Chunky. While Chunky is still
locked, Krusha adds a player (DK + Krusha = 2 players). Once Chunky is free, he becomes a 6th Tag
Barrel choice instead. See
[ARCHITECTURE.md §7](docs/splitscreen/ARCHITECTURE.md#7-krusha-as-a-playable-co-op-character-2026-11-27-awaiting-play-test).

Almost all of the work lives in a self-contained mod, `mods/dk64_splitscreen_main_game`, which
builds to a loadable `.nrm`. A small number of changes to the base engine were unavoidable, and
those are documented in full below.

### Current Status

**Working:**
* Adventure Mode splitscreen renders and plays. Two Kongs appear in two viewports on DK Isles and
  each moves independently under its own controller. Verified by playing it.
* Per-player controller binding — each physical controller drives exactly one Kong.
* Player count derives automatically from unlocked-Kong progression flags.
* Native **Kong Battle** multiplayer now works correctly, including 4-way splitscreen. This is
  notable because the base port ships it as a non-functional WIP (see
  `src/game/config.cpp`) — the engine-side input work below is what fixed it.

* The sky renders, the Tag Barrel works, levels can be entered, and one-shot cutscenes fire once.
  All four were fixed after the first playable build — the last three turned out to be a single
  root cause, documented below.
* Kong Battle character select gives each controller its own cursor and its own Kong.
* Co-op progress saves. Every player shares player 1's inventory (bananas, coins, moves), and the
  pause menu's Save Game writes it to the save file.
* Entering an area takes every player along, and everyone arrives at the same point.
* Bananaports work for every player, including two Kongs on one pair of pads, and so does the
  Troff 'n' Scoff feeding pad. The two-Kong bananaport case and Troff 'n' Scoff are verified by
  automated play-tests only (2026-12-18).

**Implemented, awaiting a play-test:** co-op boss fights, minigames for all players, Krusha as a
player, the per-viewport HUD and personal pause menu, co-op death and respawn, co-op Baboon Blast,
controllers that keep their player number across areas, Kongs lifting and throwing each other like
small barrels, tree climbs no longer stalling when another player jumps, and many smaller fixes. The current list, with what each fix rests on, is the
[subsystem status table](docs/splitscreen/ARCHITECTURE.md#subsystem-status).

**Not working yet:** the Japes tunnel goes dark for the player inside it, some distance-rendered
objects float, and races and minecart rides stay single-player by design. See
[Known Issues and Remaining Work](#known-issues-and-remaining-work).

### Base Engine Changes Required

The goal was to ship this as a mod only. That turned out to be impossible: the host-side input
layer physically cannot deliver more than one player's input until it is told to leave
single-player mode, and no mod-visible API existed to tell it that. The following native changes
were the minimum needed.

#### 1. Auto-assigning controllers to player slots

**`lib/RecompFrontend/recompinput/src/players.cpp`** — new
`players::auto_assign_first_n_controllers(size_t count)`
(declared in `recompinput/include/recompinput/players.h`).

The frontend boots in *single-player mode*. In that mode
`controller_button_state`/`controller_axis_state` (`recompinput/src/input_state.cpp`) deliberately
OR **every** connected controller's state together into player 0 — so no matter what the
recompiled game does with `cc_number_of_players` or `current_character_index[]`, every controller
moves the same Kong. Leaving single-player mode normally requires the player to walk through the
interactive "Assign Players" modal and press a button on each pad. This function does it
programmatically: it clears single-player mode, rebuilds `PlayerState.players`, and binds the
first `count` detected controllers to slots `0..count-1`.

Two non-obvious details cost real debugging time and are worth recording:

* **Assigning the controllers is not enough.** The actual N64 button-mapping lookup
  (`profiles::get_n64_input`, called every frame from `osContGetReadData`) reads a *separate*
  table, `players_input_profile_indices`. A slot with a bound controller but no profile index
  reads no bindings at all.
* **The per-device profile index is the wrong one to use.** `commit_player_assignment` assigns
  per-device profiles, which only exist once that device has been configured through the Assign
  Players UI. On a fresh `controls.json` the saved-controllers list is empty, so
  `get_controller_profile_index_from_sdl_controller` returns an index *past the end* of
  `input_profiles` — and `get_n64_input` indexes `input_profiles[profile_index]` directly
  (`profiles.cpp:384`, `:395`) **with no bounds check**. The result was the exact observed
  symptom: correct controller pointer per slot, and zero input from any of them.
  Every slot is therefore given the shared single-player controller profile
  (`profiles::get_sp_controller_profile_index()`), which is also the behaviour you want for local
  splitscreen. The keyboard half is explicitly set to `-1` per slot, because it otherwise defaults
  to profile 0 for every slot and one keyboard press would drive all four Kongs at once.

#### 2. Enumerating connected controllers

**`lib/RecompFrontend/recompinput/src/input_state.cpp`** — new
`recompinput::get_all_detected_controllers()`, a mutex-guarded copy of
`InputState.detected_controllers`.

Needed both by `auto_assign_first_n_controllers` and to cap the player count. Once single-player
mode is off, a player slot with no assigned controller gets `Device::None` from
`get_connected_device_info` (`src/main/main.cpp`) — i.e. a Kong that literally nobody can control.
The mod caps the player count to the controller count to avoid spawning those.

#### 3. Two new base exports for mods to call

**`src/game/recomp_api.cpp`**:

* `recomp_set_splitscreen_player_count(s32 count)` — wraps
  `players::auto_assign_first_n_controllers`. Passing `count <= 1` restores single-player mode.
* `recomp_get_connected_controller_count(void)` — returns
  `get_all_detected_controllers().size()`.

**`src/main/main.cpp`** — both are registered with `REGISTER_FUNC(...)` so mods can
`RECOMP_IMPORT` them. They also need explicit `extern "C"` forward declarations, because unlike the
other exports they are not referenced by any compiled-in patch and so do not appear in the
generated `RecompiledPatches/funcs.h`.

#### 4. Un-gating the skybox for more than one player

**`us.toml`** — a recompiler hook in `func_global_asm_8070835C`, and
**`patches/patches_framebuffer.c`** — index the skybox's own viewport/scissor by
`cc_player_index`.

This is what caused the black sky in Adventure Mode splitscreen, and it is vanilla behaviour
rather than a port bug. `func_global_asm_8070835C` is the skybox dispatcher, called once per
viewport from `func_global_asm_8062C29C` (`code_2F550.c:846`). Its first act is to hard-gate the
entire skybox on the player count:

```
0x8070836C: slti $at, $v0, 0x2      # $v0 = cc_number_of_players
0x80708370: beq  $at, $zero, L_80708394
```

With two or more players it branches *away* from the skybox path. Only the single-player
fall-through reaches the `global_properties_bitfield & 0x10` test and from there the one and only
call site of the skybox manager `func_global_asm_80707980`. The multiplayer path instead emits a
`gDPFillRectangle` with fill colour `0x00010001` — opaque black in RGBA5551 — over each viewport's
rect. That is deliberate for Kong Battle (the same branch carries an explicit
`MAP_KONG_BATTLE_ARENA_2` special case); forcing multiplayer on an Adventure map simply trips it.

The function is unmatched in the decomp (`#pragma GLOBAL_ASM`, `code_103AB0.c:723`), so there is no
C body to `RECOMP_PATCH`, and a per-frame state fixup is impossible because the gate is a
display-list construction decision evaluated fresh every frame. A `[[patches.hook]]` forcing
`$at = 1` is therefore the only mechanism that fits. It cannot regress single player — `$at` is
already 1 there, so the branch was never taken — and the main menu still works, because that path
depends on `global_properties_bitfield` bit `0x10`, which the map load deliberately leaves clear
for `MAP_MAIN_MENU`/`MAP_TITLE_SCREEN` and sets for every other map.

The companion change is mandatory. The skybox renderer `func_global_asm_80704B20` emits its **own**
`gSPViewport`/`gDPSetScissor` hardcoded to `character_change_array[0]` and never restores them —
faithful to vanilla, which only ever has one viewport when the sky draws. Once the gate is lifted
that becomes two bugs at once: the sky draws only into player 1's half, and because nothing
restores them, the projection matrices and world geometry the caller emits immediately afterwards
are rendered into player 1's rect too, corrupting every viewport after the first. Indexing by
`cc_player_index` fixes both and is bit-identical in single player, where that index is always 0.

**Note on rebuilding:** CMake *globs* `RecompiledFuncs/` (`CMakeLists.txt:87`) rather than
generating it, so a `us.toml` edit has no effect until `N64Recomp.exe us.toml` is re-run by hand.
See `build_game.bat`.

#### 5. Attributing a pad warp to the player who is standing on the pad

**`us.toml`** — a recompiler hook in `func_global_asm_8063FA48` at vram `0x80641578`, and a
small `extern "C"` diagnostic helper in **`src/game/recomp_api.cpp`**.

Prop-script opcode `0x49` is the pad-warp emitter — bananaports, the Beaver Brawl pad, Troff 'n'
Scoff. The function is unmatched in the decomp, so `RecompiledFuncs/funcs_13.c` is the ground
truth, and at vram `0x8064156C` it does:

```
lui $t9, 0x8080 / lw $t9, -0x36DC($t9)   ->  $t9 = character_change_array
lw  $a1, 0x4($t9)                        ->  $a1 = [0].playerPointer, no index scaling
```

The warp target is hardcoded to player 0, so only player 1 ever warps no matter who triggered the
pad. That single missing array index is the entire bug.

Notably, vanilla is *already* multiplayer-correct one step earlier. The prop-script condition that
decides to run the block, `func_global_asm_8063EA14`, loops over every player and matches
`player->locked_to_pad` together with `arg2 == player->unk10C`, where `arg2` is the prop id — which
is why the script fires at all when player 2 steps on a pad. Only the emitter forgot to ask who
matched. The prop id is still live at the call site (the prologue saves it to `0xD0($sp)` and never
disturbs it), so the hook re-runs that same identity test and overwrites `$a1` with the matching
player. When nothing matches it leaves `$a1` alone, which is exactly vanilla behaviour — so
scripted and cutscene warps that genuinely target player 1 are unaffected.

This is an engine change rather than a mod patch for the usual reason: the function is unmatched,
so there is no C body to reproduce, and the value that needs correcting is a register that is only
live at one instruction. It is a no-op in single player, where the hook's `cc_number_of_players >= 2`
guard never passes.

An earlier mod-side attempt picked the player *nearest* the pad instead. It is still in the mod,
disabled (`s_pad_retarget_enabled = 0`), and the reason it was abandoned is instructive: it needed
an absolute radius to decide "nobody is on the pad", and no single number was right — one build
rejected a genuine hit at 151 units, and widening the radius risked stealing warps from pads a
player merely walked past. Identity has no threshold to tune.

**Two Kongs at one bananaport pair (2026-12-18).** A bananaport pair is a two-pad state machine
written for one player: standing on pad A writes "armed" (20) into partner B's state every frame,
and B mails the warp from its armed state. With a Kong waiting on B, B kept A armed, so A could
never arm B for a second Kong on A, and that Kong's Z was an ordinary crouch. A second entry hook,
on the condition evaluator `func_global_asm_8063EA14`, lets the arming block run while its own pad
is armed. It recognises that block by its "write 20 into the partner" execution, so no other script
is touched. The routing hook above now prefers the player on the linked pad over one standing on
the emitter. It also hands a bananaport warp (message type 5) to every player in that top tier
through a second call to `func_global_asm_8067ABC0`: each actor drains its message queue every tick
and reads it only on the Z press frame, so one recipient per frame left a second Kong on the same
pad stranded. Both changes need `ss_adv_split`, so Kong Battle and single player are untouched.

**Prop-script actions go to the player on the prop (2026-12-18).** Execution `0x19` is
`setAction(args[0], NULL, 0)`, so its player index is 0, the same shape of bug as `0x49` above.
On Troff 'n' Scoff's feeding pad it is the feeding pose, about 200 ticks without control. Player
1 got it wherever they stood, while the player actually feeding never posed. The delay slot of
the `jal` zeroes `$a2`, so the register can't be corrected at the call. Instead a marker hook on
the `jal` (`0x8064108C`) records the script's prop id, and an entry hook on `setAction`
re-addresses its player index to the player standing on that prop. The same change makes Scoff's
feeder the player on the feeding pad, latched for the whole feed, rather than whoever stands
nearest him: the feed amount and the Kong credited both come from that player, so a passer-by
used to pay instead (ARCHITECTURE.md §5). Both changes need `ss_adv_split`.

#### 6. Debug logging scaffolding (temporary — remove before release)

**`lib/RecompFrontend/recompinput/src/input_state.cpp`** and
**`src/game/recomp_api.cpp`**: `dbg_log`, `dbg_log_putc`, `dbg_start_logging`, plus per-slot input
query counters, and a tee of `recomp_puts` into the log ring buffer. `dbg_start_logging()` is
called from `main()`.

Diagnosing this needed a live view of input state while playing, and two constraints shaped the
design:

* **stdout redirection does not work.** `--show-console` does `AllocConsole()` +
  `freopen("CONOUT$", "w", stdout)` in `src/main/main.cpp`'s argument loop, which clobbers any
  shell-level redirect — `game.exe > log.txt` captures nothing. So the logger writes its own file
  (`%LOCALAPPDATA%\DK64Recompiled\dk64_input_debug.log`, overridable with the `DK64_INPUT_LOG`
  environment variable).
* **The game thread cannot do file I/O.** `recomp_puts` and `recomp_update_inputs` (hence
  `poll_inputs`) run on the *recompiled game's* thread, whose stack is sized from the original N64
  `osCreateThread` call and is far smaller than a host thread's. Doing real stdio there —
  `fopen`/`vfprintf`, or even `fputc` once stdout is unbuffered — overruns it and trips
  `STATUS_STACK_BUFFER_OVERRUN` (`0xC0000409`) during boot. Anything callable from game-thread
  context therefore does nothing but a lock-free atomic ring-buffer push; a dedicated logger
  thread started from `main()` owns all formatting and file I/O. (That thread must be `detach()`ed
  — it runs forever, so a joinable handle's destructor would call `std::terminate()` at exit and
  surface as the same fastfail.)

#### 7. Widescreen for every splitscreen tile (RT64)

**`lib/rt64/include/rt64_extended_gbi.h`**, **`lib/rt64/src/render/rt64_framebuffer_renderer.cpp`**
and **`lib/rt64/src/render/rt64_projection_processor.cpp`**: a new viewport alignment value,
`G_EX_ORIGIN_TILED` (`0x801`), accepted by both of RT64's "is this viewport wide?" tests.

In Expand mode RT64 widens a viewport, and aspect-corrects its projection, only when the viewport
spans the framebuffer's whole width. Anything narrower is compressed back to the centre 4:3. With
three players the top viewport is full-width and widened, while the bottom two are half-width and
were pillarboxed. For a tiled splitscreen, mapping every tile's x across the whole extended
framebuffer is exactly the widening a full-width viewport already gets, so the tile only has to be
marked. The game sets the alignment before each tile's `gSPViewport` (`func_global_asm_8062C29C`,
`patches/patches_main.c`) and resets it after the viewport loop. Values `>= G_EX_ORIGIN_NONE`
already apply no positioning offset, so nothing else in RT64 reads it differently.

#### 8. A player leaving a running session (input layer)

**`lib/RecompFrontend/recompinput/src/players.cpp`** (`bench_player`, `clear_benched_players`),
**`src/game/recomp_api.cpp`** (`recomp_splitscreen_leave` and its three companions, registered in
`src/main/main.cpp`; `recomp_splitscreen_leave` is also in `patches/syms.ld`).

Leaving from the personal pause menu has to take that player's controller out of play for good. The
host only knew how to assign "the first N connected controllers", so the leaver's pad would have
come straight back on the next load. A benched controller is removed from its slot (later slots
shift down with their own profiles), skipped by auto-assignment, and excluded from the effective
player count. With one player left, the host normally switches to single-player mode, which merges
every controller into player 1, the leaver's included. So once anyone has left, a lone player gets
an ordinary one-slot assignment instead. Everything is cleared at the main menu.

#### 9. Controllers in splitscreen behave like single player (input layer, 2026-11-25)

**`lib/RecompFrontend/recompinput/src/players.cpp`** (`auto_assign_first_n_controllers`, new
`refresh_assignment_in_place`), **`src/game/recomp_api.cpp`** (`recomp_get_gyro_deltas` now takes
a player; new `recomp_splitscreen_refresh_controllers`, registered in `src/main/main.cpp`) and
**`patches/input.h`**. These are three host-side differences from single player, found by the
2026-11-24 sound/controls sweep:

* **Keyboard.** Auto-assignment set every slot's keyboard profile to -1, so the keyboard stopped
  working on splitscreen maps. Slot 0 now keeps the single-player keyboard profile, so the keyboard
  drives player 1 as it does in single player. Unassigned slots get -1, so a key press can no
  longer appear on an unused N64 port.
* **Gyro.** The gyro bridge hardcoded controller 0 (it carried a `TODO`), so players 2-4 could not
  gyro-aim, and player 1 tilting their pad turned whoever was in first person. A new export,
  `recomp_get_gyro_deltas_for_player` (`patches/syms.ld` `0x8F00015C`), takes the aiming player's
  port, like the right-stick bridge. The old `recomp_get_gyro_deltas` keeps its two-argument
  signature, because it is a registered base export that other mods may import. The mouse belongs
  to no controller, so in multiplayer it drives only the player on port 0, who also has the
  keyboard (`func_global_asm_806EA628`, `patches/sound_options_patches.c`).
* **A controller dropping mid-level.** The mod used to re-run auto-assignment for the pads left.
  With one pad left that re-entered single-player merge mode, so one pad drove every Kong; with
  3-4 players it shifted pads onto other players' Kongs. `refresh_assignment_in_place` keeps every
  surviving pad on its own slot, leaves the dropped player's slot idle, and puts a reconnected pad
  back in it.

#### 10. Host helpers for the `us.toml` co-op hooks (2026-11-25 to 2026-11-27)

**`src/game/recomp_api.cpp`**, and **`src/main/main.cpp`** for the one export. Most co-op fixes are
`us.toml` hooks: C injected into a recompiled function at one instruction. A hook cannot keep state
between calls, cannot share code with another hook, and cannot call into the mod. The logic that
several hooks need therefore lives in the host as plain `extern "C"` functions, which the hooks
call directly. Only `recomp_ss_set_krusha_unlocked` is a registered export (`REGISTER_FUNC`): the
mod calls it.

* **Making the right player "player 1"** for one object's update: `ss_as_player1_begin` /
  `ss_as_player1_end`, with a leak unwind at the next frame (`ev=p1swapleak`).
* **Choosing a player**: `ss_nearest_player`, `ss_players_near_mask`, `ss_nearest_camera`.
* **Per-player pad edges**: `ss_pad_snapshot` and the `ss_pad_*` readers.
* **Cutscene input scoping**: `ss_cs_input_flags`.
* **Krusha as Chunky's double**:
  * `ss_krusha_kong`, `ss_krusha_actor` and `ss_krusha_as_chunky` answer "Chunky" for progress and
    content, and only in Adventure.
  * `ss_tbspot_put` / `get` / `take` hold the Tag Barrel spotlight while its field holds Krusha's
    slot.
  * `ss_krusha_slot_open` / `ss_chunky_slot_open` decide the barrel locks.
* **No player-on-player damage** (2026-12-14): `ss_drop_player_hit`, called at the entry of
  `func_global_asm_80679DC4`, makes that function return when both the victim and the source are
  player Kongs. Kong Battle's Kong-vs-Kong hitboxes otherwise hurt whichever Kong was stacked on
  another at arrival. Each dropped hit logs `ev=pvp_drop`.
* **Climbing** (2026-12-20): `ss_climb_skip_other`, called from a hook in
  `func_global_asm_8072F120`, the game's "grab a tree or vine" check. That function tests every
  player, but runs from inside one player's update and only asks whether *that* player may grab.
  The climb itself is what stops a player re-grabbing its own tree, so in co-op another player's
  jump re-grabbed you mid-climb, and the climb stalled in the grab animation. Now each player is
  checked only during their own update, as in single player. Logs `ev=climbskip`.

Every helper is gated so that it does nothing outside Adventure co-op. Kong Battle and single player
take the vanilla path.

#### 11. Automated play-testing (2026-12-13, development tool)

**`src/game/autotest.cpp`** (new), **`src/main/main.cpp`**, **`src/game/recomp_api.cpp`**, and the
RecompFrontend patch. This lets a scenario in the mod play the game with virtual controllers and
report PASS/FAIL, with nobody at the keyboard (`docs/splitscreen/AUTOTEST.md`). Every part is
inert unless the `DK64_AUTOTEST` environment variable is set, so an ordinary launch is unchanged.

* **Virtual controllers.** `main.cpp`'s `get_input` and `get_connected_device_info` callbacks
  answer from pads the mod sets each frame. `recomp_get_effective_player_count` and
  `recomp_get_connected_controller_count` return their number, and the host's own controller
  assignment is skipped.
* **A watchdog** turns every outcome into a result file and an exit code: finished, timed out,
  hung, never started, or an error dialog, which would otherwise park the run. Windows Error
  Reporting dialogs are suppressed, so a crash ends the process.
* **Six base exports** for the mod: `recomp_autotest_active`, `_players`, `_scenario_is`,
  `_set_pad`, `_tick` and `_finish`.
* **`APP_FOLDER_PATH` on Windows** (RecompFrontend `file.cpp`), as Linux and macOS already had. The
  runner points it at a throwaway folder, so a test never touches the player's saves.
  `portable.txt` can't do this: assets load relative to the working directory on Windows, so
  that directory must stay the repo root.
* **`DK64_CRASH_LOG`** gives a run its own crash log.
* **`recompinput::dbg_flush`** drains the debug log before the process ends.

#### 12. Update checker (2026-12-19)

**`src/game/update_check.cpp`** and **`update_check_logic.cpp`** (new),
**`include/dk64_update_check.h`**, **`src/main/main.cpp`**, **`src/game/config.cpp`**. When the game
starts, a background thread asks the GitHub API for this fork's releases. If one tagged
`splitscreen-v<version>` is newer than the build, the launcher shows a prompt that opens its
release page. Nothing is downloaded or replaced automatically.

* **Version rules.** Versions follow semver precedence, so `1.0.0-alpha < 1.0.0-alpha.2 <
  1.0.0-beta < 1.0.0`. A prerelease build is offered every newer release. A stable build is
  offered only stable ones, so 1.0.0 looks for 1.0.1, 1.1.0 and so on, never an alpha. Upstream's
  tags (`1.0.2`, `v1.0.5`) and drafts are ignored.
* **The launcher shows the version.** It reads "Splitscreen Co-op v1.0.0" bottom-left, just above
  the engine's own "v1.0.2". The engine version is left as it is, because mods compare their
  `minimum_recomp_version` against it.
* **When it runs.** It needs no new dependency: libcurl already comes with RecompFrontend (the mod
  browser), and nlohmann JSON with N64ModernRuntime. The request starts right after
  `dk64::init_config()`, and the prompt is opened from the launcher's update callback on the UI
  thread. It waits while another prompt is open, because `open_choice_prompt` would dismiss that
  prompt by running its cancel action. If the game is started before the reply arrives, nothing is
  shown until the next launch.
* **Turning it off.** Settings > General > **Check for Updates** (default On), or
  `DK64_UPDATE_CHECK=0`. It is also off in every autotest run, so scenarios never depend on the
  network.
* **Testing overrides.** `DK64_UPDATE_CHECK=force` runs it even then.
  `DK64_UPDATE_CHECK_VERSION=0.9.0-alpha` makes the build pretend to be older, which shows the
  prompt. `DK64_UPDATE_CHECK_URL` points it at another release list. Every decision is logged as
  an `[update]` line in `dk64_input_debug.log`.
* **Tests (2026-12-19).** `tests/update_check_logic_test.cpp` is a standalone harness, built with
  the repo's clang against `update_check_logic.cpp`; its header has the build command. It passed
  159 checks. They covered the full semver precedence chain from the spec, the 1.0.0 line (1.0.0
  is offered 1.0.1, but not 1.0.2-rc.1 or upstream's 1.0.3), malformed versions and tags, drafts,
  prerelease rules, GitHub's rate-limit reply, and the live release list. Inside the real exe,
  `coop_smoke` with `DK64_UPDATE_CHECK=force DK64_UPDATE_CHECK_VERSION=0.9.0-alpha` logged
  `newer release: splitscreen-v1.0.0-alpha` over verified HTTPS, and a plain run logged
  `off: autotest run`. Both runs passed. The prompt was then checked on the launcher itself, with
  `ss_autotest.py --launcher --capture 25`: the log showed `prompt shown`, the process ran on to the
  watchdog's boot limit without crashing, and the window capture showed the prompt and the version
  label laid out correctly.

**Releasing.** Before building a release, set `current_version` in
`include/dk64_update_check.h` to the new version, then tag the release `splitscreen-v` plus that
version. If the build keeps the previous version, it offers its own release to everyone who
installs it as an update. If the version is set above the tag, the build hides the next real
update.

#### What did *not* need changing

Worth recording so nobody re-investigates these:

* **The `osCont` HLE layer is fine.** `osContInit` reports bitpattern `0x0F` and all four
  `OSContPad`s are filled every frame. An early hypothesis that the runtime under-reports connected
  controllers was disproven.
* **The viewport layout tables are fine.** ROM-verified to contain valid 2-, 3-, and 4-player rows.
* **No player-count cap in the framework.** `max_num_players_supported` is 128.

### Mod-Side Implementation

`mods/dk64_splitscreen_main_game/src/`:

| File | Purpose |
|---|---|
| `splitscreen_main.c` | The core. Decides the player count, commits it, and applies per-frame fixups. |
| `kong_unlocks.c` | Reads the permanent Kong-unlock flags via `isFlagSet` to build an ordered unlocked-Kong list. |
| `player_alloc.c` | Turns the unlocked count into an active player count and writes `current_character_index[i]` per slot. |
| `zz_test_force_unlock.c` | **Test scaffolding** — force-unlocks all Kongs. Remove before release. |

Four findings drove the design:

**1. `cc_number_of_players` is written in exactly one place.** It is what the entire game branches
on, and the sole write is the first statement of `func_global_asm_806C7C10`
(`lib/dk64_decomp/src/global_asm/code_CC800.c:82`), which runs once per map load from
`func_global_asm_805FE7FC` (`code_450.c:1037`). The mod `RECOMP_PATCH`-replaces that
33-instruction function and sets the count immediately before the write. That single instant is
the only point where every precondition holds at once: the player-count clamp has already fired
(so nothing will overwrite it), `current_map` has already been updated to the destination map (so
map eligibility tests the right map), `cc_number_of_players` has not been assigned yet, and the
per-player spawn loop has not run yet (so `current_character_index[]` writes still take).

Two earlier approaches failed and are documented in the source so they aren't retried: setting the
count from a per-frame callback *before* the map load (the map load's own
`func_global_asm_805FB944` → `func_global_asm_806003EC` **assigns** `D_global_asm_807FBB64` from a
static per-map table, erasing the `0x4000000` "multiplayer allowed" bit, after which the clamp
resets the count to 1); and re-asserting the count every frame *afterwards* (which made the source
global read as 4 while the committed `cc_number_of_players` stayed 1 — and additionally re-merged
every controller into player 1 on any frame the count momentarily read 1, i.e. all menus and every
map transition). **The lesson: measure the committed value, not the source global.**

**2. Adventure Mode crashed instantly at any count ≥ 2.** `func_global_asm_806C7D40`
(`code_CC800.c:199-201`) spawns `ACTOR_UNKNOWN_318`, the Kong Battle manager actor, whose behaviour
function `func_multiplayer_80026094` only exists while the `.multiplayer` overlay is resident — on
an Adventure map it never is (`.critter` occupies the same vram). The spawn succeeds and the first
actor tick fails its indirect dispatch; the runtime's `get_function()` answers an unresolved
address with `assert(false)` + `exit`, surfacing as a `0xC0000409` fastfail one frame after the
count is committed. The mod `RECOMP_PATCH`es the 27-instruction `spawnActor` to skip that one actor
when it was the mod that forced multiplayer. Force-loading the overlay is *not* an option: besides
evicting `.critter`, that actor's init calls `func_global_asm_806C9AE0`, which `bzero`s all four
`PlayerProgress` records to install Kong Battle defaults — it would wipe the in-RAM save state.

**3. The controller port mask has to be re-widened.** The single-player "Start Game" path narrows
the active-port table to port 0 only via `func_global_asm_8060AA58(1)` (`menu/code_3E10.c:574`).
Re-running it with `0xFF` re-widens it to every connected port, which is what makes
`newly_pressed_input[1..3]` update and stops the per-player spawn loop (`code_CC800.c:248-250`)
from handing every player player 0's Kong. It must run exactly once per map load, since it also
clears the newly-pressed edge-detection history (`code_F600.c:73-79`).

**4. The scripted autowalk was the single cause of five symptoms.** On arriving at a level the game
can start an "autowalk" (`func_global_asm_806F386C`, mirrored by the patch at
`patches/patches_interpolation.c:1474`) — a cutscene that walks one Kong along a scripted path. It
sets `is_autowalking = 3`, which makes the per-frame input read (`func_global_asm_8060AC7C`'s
switch on `is_autowalking`, `code_F600.c:179-198`) route controller data into
`D_global_asm_807ECDF4` instead of `D_global_asm_807ECD10`, deliberately leaving the pads gameplay
reads untouched while the script drives the Kong. In splitscreen it never terminates: the
completion test measures the actor in `D_global_asm_807FD710` (last-writer-wins, so the *last*
player's Kong) while the script only drives pad slot 0. That one bug produced every symptom
observed at the time — one Kong walking forever, one standing still, both controllers dead, pads
frozen, and water/sky frozen. An autowalk is a single-Kong scripted intro with no meaning for
several players, so the mod cancels it outright.

**Splitscreen is enabled by whitelist, not blacklist.** Of the game's 217 maps only a minority are
free-roam areas where several independent Kongs make sense; the rest force a specific Kong, run a
scripted camera, or are effectively menus. The whitelist is ~75 maps (hub, all eight lobbies, all
seven levels and their sub-areas, Helm). An earlier four-map blacklist let splitscreen turn on
during the DK Rap intro. Deliberately excluded: cutscene and story maps, menus and logos, shops,
bonus-barrel and K. Rool minigames, races and minecarts, boss fights and K. Rool phases,
animal-buddy arenas (which vanilla itself special-cases right after the clamp,
`code_450.c:1041-1047`), DK Arcade and Jetpac, and the Kong Battle arenas.

### Known Issues and Remaining Work

**Adventure Mode bugs.** Round 1 fixed the black sky; round 2 found that the three remaining
symptoms were all the same bug.

1. **The sky does not render — FIXED.** `func_global_asm_8070835C` hard-gates the entire skybox on
   `cc_number_of_players < 2`. See
   [base engine change 4](#4-un-gating-the-skybox-for-more-than-one-player).

2. **Tag Barrel showed all question marks, levels could not be entered, and one-shot cutscenes
   re-fired forever — one root cause, fixed.** All three were the same thing: **in splitscreen every
   permanent flag read back 0 and every flag write was thrown away.**

   `getFlagBlockAddress` (`saveFile.c:982-1001`) is the single accessor for the permanent-flag byte
   array, and its permanent case is:

   ```c
   if ((gameIsInDKTVMode()) || (cc_number_of_players >= 2)) {
       func_global_asm_80731030();                      // clearTemporaryFlags()
       bzero(&D_global_asm_807EDEB0, FILE_SIZE_BYTES);
       phi_v1 = &D_global_asm_807EDEB0;                 // scratch buffer
   } else {
       phi_v1 = &D_global_asm_807ECEA8[getEEPROMSaveSlot(current_file) * FILE_SIZE_BYTES];
   }
   ```

   That is deliberate and correct for its intended users — a DKTV demo or a Kong Battle session must
   not read or scribble on the adventure save. It hands back a scratch buffer that is re-zeroed on
   **every** call, not once, so every read returns 0 and every `setFlag` is annihilated by the
   `bzero` at the head of the next access. Forced Adventure splitscreen trips it purely by
   satisfying `cc_number_of_players >= 2`. Both live flag entry points route through it — the
   running `isFlagSet`/`setFlag` are the patches at `patches/sound_options_patches.c:1020-1072` — so
   this one function poisoned all 200+ `isFlagSet` call sites at once:

   * **Tag Barrel.** `func_global_asm_80682E38` (`code_80150.c:1035-1042`) chooses
     `ACTOR_TAGBARREL_KONG` vs `ACTOR_TAGBARREL_LOCKED` (model `0xD2`, the question mark) purely on
     `isFlagSet(kong_unlocked_flag_mapping[i], FLAG_TYPE_PERMANENT)`. It never consults any
     per-player record — which is why even the Kong you were *currently playing as* showed a
     question mark, and the reason a per-player-save theory could not have been the cause.
     `func_global_asm_8068408C` (`code_80150.c:1296-1304`) gates the *selectable* set on the same
     flag, so nothing registered and there was nothing to pick.
   * **Level entry.** B. Locker only starts non-solid if its cleared flag is set
     (`critter/code_3340.c:100-102`); otherwise `code_3340.c:257-262` sets
     `object_properties_bitfield |= 4` and an already-opened B. Locker comes back **solid**,
     physically blocking the entrance. This matched the runtime log exactly: `map_state` bit `0x1`
     ("map change pending") was never set for an entire session, because the player could never
     reach a loading zone to request a transition at all.
   * **Repeating cutscenes.** A one-shot guarded by `if (!isFlagSet(F)) { play; setFlag(F); }` can
     never close when the write is discarded, so it re-fires on every approach —
     `code_3340.c:133-137` being the clearest instance. This is why the bananaport sequence kept
     playing at every pad.

   Fixed by a mod-side `RECOMP_PATCH` of `getFlagBlockAddress` that relaxes only the
   `cc_number_of_players >= 2` half, and only on a splitscreen-eligible Adventure map. DKTV keeps
   the throwaway buffer unconditionally (it plays real Adventure maps, so it must never see the
   save), and genuine Kong Battle is unaffected.

   One subtlety worth recording, because the obvious implementation is wrong: the gate tests the
   **map**, not the mod's `s_we_forced_multiplayer` flag. `splitscreen_decide_player_count()` clears
   that flag before it calls `get_unlocked_kongs()`, and at that instant `cc_number_of_players`
   still holds the *previous* map's value. Gating on the flag would therefore take the broken branch
   during exactly the read that decides the player count — all four Kong-unlock flags would come
   back 0, `unlocked_count` would be 1, and splitscreen would silently collapse to one player from
   the second map load onward. The map test is cached on `current_map`, because
   `getFlagBlockAddress` is called from every `isFlagSet` site and `countSetFlags` loops it.

3. **Story cutscenes double-triggering — partly a bug in this mod, fixed.** The mod was clearing
   `D_global_asm_8076A0B1` bit `0x10` on every frame that `is_cutscene_active == 0`, and that bit is
   half of the game's universal "cutscene or camera sequence in progress" predicate:

   ```c
   u8 func_global_asm_8061CB50(void) {
       return (is_cutscene_active == 1) || (D_global_asm_8076A0B1 & 0x10);
   }                                              // code_201B0.c:500-502
   ```

   which around forty call sites consult. Scripted camera sequences set `0x10` *without* setting
   `is_cutscene_active`, so the blanket clear made every one report "finished" one frame after it
   started — re-triggering it and wedging the camera mid-pan. The clear existed because the autowalk
   starter sets `is_autowalking = 3` and `|= 0x10` together (`code_F56F0.c:931-932`), so a cancelled
   autowalk left half its state behind. Now the bit is released *with the walk that set it*, making
   cancel symmetric with start.

4. **Kong Battle character select — fixed, scoped to that one screen.** The mod called
   `recomp_set_splitscreen_player_count(1)` for any non-whitelisted map, and `MAP_MAIN_MENU` is not
   whitelisted. That returns the host to single-player **merge** mode, where
   `controller_button_state`/`controller_axis_state` OR every controller together and ignore
   `controller_num` — so all four N64 ports report byte-identical input. `func_menu_8002ADC8` reads
   each player's cursor from its own port (`D_global_asm_807ECD10[port]`,
   `newly_pressed_input[port] & CONT_START`), so one stick moved all four cursors and a single START
   registered on ports 1-3 in the same frame, joining three players at once on the same Kong.

   Merge mode is now dropped **only while the character-select screen is up**, and restored on the
   way out in either direction, so every other menu keeps the any-controller convenience.
   Detecting the screen took some care: there is no resident global holding the menu screen index
   (it lives in `MenuAdditionalActorData->unk12`). What *is* resident is the actor the screen-7 init
   spawns — four `ACTOR_MAIN_MENU_MULTIPLAYER_KONG` with `control_state = 0..3`
   (`menu/code_3E10.c:1087-1091`) — while the only other spawner, the screen-11 results init, ORs in
   bit `0x80` (`code_3E10.c:1169-1173`). So "an instance exists whose `control_state` lacks `0x80`"
   identifies character select specifically. The whole actor list is scanned rather than using
   `func_global_asm_8067ADB4`, which returns only the first match and would report the results
   screen's actor during the overlap between the two.

   Two supporting details. `D_global_asm_807ECD09` (the controller-present mask) is narrowed to the
   ports that actually have a controller, because it is frozen at `0x0F` from boot and an unassigned
   host slot falls back to input profile 0 — the *keyboard* profile — so a keyboard press would
   otherwise join phantom players. And the arena map load no longer calls
   `func_global_asm_8060AA58(0xFF)`: the commit already called it with a mask of exactly the ports
   that joined, and that call is what builds the player-index-to-port table; re-running it with
   `0xFF` flattens that table to `{0,1,2,3}`. Harmless while merge mode made all four ports join
   together, wrong now that the joined set can have a gap.

**Agreed design decisions, not yet implemented:**
* **Shops show the Kong who walked in.** MAP_FUNKYS_STORE, MAP_CRANKYS_LAB and
  MAP_CANDYS_MUSIC_SHOP are separate maps and are deliberately off the splitscreen whitelist as
  single-Kong menu rooms. The consequence is that whoever enters drops the game to single player
  rendered as DK, because current_character_index[0] is DK - so Diddy walking into Funky gets DK
  walking in, and other players are locked out of huts. Agreed fix: set the shop map's current Kong
  to the Kong of the player who entered, keeping the shop single-Kong and fullscreen as vanilla
  does.
* **Returning from a shop restores everyone's previous position** instead of respawning all players
  at the hut entrance. Needs the pre-transition positions saved per player on the way in and
  reapplied on the way out, replacing the shared-arrival-point behaviour for that one case.

**Known, not yet fixed:**

* **Progress is not written to EEPROM — FIXED.** `saveTheGame` is gated on
  `cc_number_of_players == 1`, so an Adventure splitscreen session never persisted. The mod's
  `RECOMP_PATCH` of `func_global_asm_8060DEC8` relaxes only that test, on Adventure splitscreen
  maps, and saves the shared record 0 (`splitscreen_main.c`, "Let a co-op session actually save").
* **Per-player collectable records.** `D_global_asm_807FC950` really is `PlayerProgress[4]`, one
  record per player, and players 2-N do have blank ones. That does *not* cause any of the symptoms
  above — the Tag Barrel and the door gates read flags, not this array — but it does mean the HUD
  and collectable accounting are per-player rather than shared. Since fixed: the HUD counters and
  pickups are repointed at record 0, and records 1-3 are a per-frame copy of it (ARCHITECTURE.md
  §6, "Per-player progress records"). Awaiting play-test.
* **Cutscene clock speed — confirmed and FIXED (2026-12-19).** With one `ACTOR_CAMERA` per player
  the cutscene clock advanced once per camera, so N times per frame. Measured by the `cs_sweep`
  autotest on every DK Isles cutscene that can play out of context: 1P ran at 99% of each
  cutscene's expected length, 4P at 24%. Now only the first camera to tick each frame advances the
  clock (`ss_cs_clock_owner`, `patches/patches_interpolation.c`), and 4P measures 99% too. Every
  story cutscene is also full-screen now, not only those with a text bubble.

**Shared level transitions — implemented.** The intended behaviour: only one area
is loaded at a time; any *one* Kong entering a **main level** entrance loads **all** players into
that area, everyone spawning at the entrance, so all Kongs play the same level simultaneously.
Within a level players should be able to move between sub-areas without dragging the others along.
There is an honest conflict to resolve here: if DK64 sub-areas are separate maps, independent
within-level movement contradicts "one area loaded at a time".

*Status: the main-level entrances work as designed (shared arrival point), and sub-areas were
decided on 2026-11-01 to keep pulling everyone along, since the engine holds one map at a time.*

**Boss battles — implemented 2026-12-08 as one shared fight, awaiting play-test.** See the "Co-op
boss fights" row in the [subsystem status table](docs/splitscreen/ARCHITECTURE.md#subsystem-status).
The original design, kept for reference: most bosses admit only one specific Kong. The
intended behaviour: all players spawn into the boss map as that same required Kong and each plays
their own instance; the first to win and collect the key exits, which flips the win flag for
everyone, and all players then return to their previous Kongs at their previous location. Whether
genuinely *separate instances* are feasible in one loaded map is unconfirmed — a shared fight
against one boss may be the honest alternative.

**Deferred polish:**
* Shared inventory: the live per-Kong progress pointer is now forced to record 0 (see
  [Shared inventory](#shared-inventory)), so moves, coins and bananas count for everyone. The HUD
  and any code reading `D_global_asm_807FC950[cc_player_index]` directly rather than through
  `D_global_asm_807FD568` still needs auditing.
* Tag Barrel swap-in of a spare Kong (available whenever unlocked Kongs outnumber active players).
* An in-game player-count preference (Auto / 2 / 3 / 4). The plumbing exists as
  `g_user_player_pref` in `player_alloc.c` but is hard-wired to Auto.

**Development scaffolding still in the release builds** (the force-unlock file
`zz_test_force_unlock.c` is already gone). The debug log it writes,
`%LOCALAPPDATA%\DK64Recompiled\dk64_input_debug.log`, is rewritten at every launch:
* All `dbg_log` / `dbg_start_logging` scaffolding in `lib/RecompFrontend/recompinput`
* The `recomp_puts` tee in `src/game/recomp_api.cpp` and the `dbg_start_logging()` call in
  `src/main/main.cpp`
* The `[probe]` diagnostic block in `splitscreen_main.c`

### The `gPlayerPointer` Sweep

Most remaining per-player bugs share one root cause, and it is worth stating precisely because it
predicts which things will be broken.

`gPlayerPointer` is written in **exactly one place in the entire game**:

```c
if (i == 0) { gPlayerPointer = gCurrentPlayer; }   // code_CC800.c:143-145
```

inside the per-map player spawn loop. So it is permanently **player 0's actor**. `gCurrentPlayer`,
by contrast, is reassigned per player by `func_global_asm_8067B100` (`code_7CA80.c:1353`), which
`func_global_asm_80678BBC` calls at the top of every *player* actor's tick, gated on
`interactable & 1` (`code_7CA80.c:489-493`).

Any code that says `gPlayerPointer` therefore means "player 1", always — which was invisible for
twenty-five years because there was only ever one player on these maps.

`tools/gplayerpointer_sweep.py` enumerates and classifies every use, scoped to the maps this mod
actually enables splitscreen on (bosses, menus, races and bonus minigames all live on
non-whitelisted maps, so their ~180 uses cannot matter). It classifies each enclosing function by
what else it touches — actor behaviours address themselves through `gCurrentActorPointer`, while
player-context code addresses the player through `gCurrentPlayer` / `extra_player_info_pointer` /
`cc_player_index`:

| Class | Uses | Meaning | Fix |
|---|---|---|---|
| A | 59 | player context | mechanical — "the player" means the player being ticked |
| B | 164 | actor behaviour | needs an owner back-pointer; each is separate work |
| AB | 98 | both present | must be read case by case |
| U | 85 | unclear | must be read by hand |
| | **406** | in 105 functions | |

**There is no central fix. This was tried and reverted.**

The obvious lever looked compelling: `RECOMP_PATCH` `func_global_asm_8067B100` (56 instructions,
matched, patched by nothing else) to set `gPlayerPointer = gCurrentPlayer` during each player's own
tick, making Class A and the player-context half of AB — roughly 157 uses — correct without
touching a single call site. Inside player-context code "the player" can only sensibly mean the
player being ticked, so that *is* the semantics those sites assume.

It broke the game, and the reason is worth recording so nobody tries it again.

**Actors tick after players, in the same frame.** Once the last player's tick has run,
`gPlayerPointer` stays pointing at that player for the entire actor pass — which is exactly where
the 164 Class B uses live. Resetting it to player 0 from the mod's per-frame callback does not help:
that callback runs at the *top* of the frame (`boot_logos_patches.c:308`), before the update, not
between the player and actor passes. There is no hook between them.

So the change swapped "always player 1" for "always the last player ticked". Observed result:
player 2's bananaport still stalled; **player 1's bananaport broke**, having worked precisely
because `gPlayerPointer` was player 1 (the Kong vanished and the camera stuck on the pad); and
player 2 became permanently stuck in the Tag Barrel.

**The lesson: `gPlayerPointer` cannot be made correct globally.** It has no way to express "the
player who owns this actor", so every possible value is wrong for somebody. Class B sites must each
resolve their own owner. The good news is that several already carry one — the camera actor has
`CaaD->unkFB`, which the surrounding code already uses to index `D_global_asm_807FD610[]` and
`character_change_array[]`. Fixing them one at a time, using whatever owner reference each actor
already has, is the only sound route.

A concrete instance of the same trap, from the analog camera: passing `cc_player_index` there
looked right because the neighbouring C-button camera code indexes by it. But `cc_player_index` is
only maintained during the player pass, and the analog camera is read from the camera *actor's*
update — so every camera read the same stick, and player 2's stick swung both views at once,
including in Kong Battle. The fix was to pass `CaaD->unkFB`, the owner the camera already knew.

**What was kept from the attempt:** the shared-inventory half of that patch, which is independent
and correct — see [Shared inventory](#shared-inventory).

**Class B remains open.** An actor asking for "the player" needs its owner. Three known bugs are
all Class B:

| Symptom | Function | Uses |
|---|---|---|
| Player 2 can't bananaport | `func_global_asm_8069B3FC` (`code_9DD70.c:416`) | 4 |
| Collectibles float in front of player 2 | `func_global_asm_80696A6C` (`code_936B0.c:1811`) | 6 |
| Tag Barrel traps a player | `func_global_asm_8068412C` (`code_80150.c:1307`) | 6 |

The bananaport one is fully diagnosed: the `ACTOR_BANANAPORTER` behaviour does
`PaaD = gPlayerPointer->PaaD` and increments `gPlayerPointer->control_state_progress`, so the
sparkle actor pumps whichever player `gPlayerPointer` happens to name while the warping player's own
state machine stalls in a waiting case. Unlike the camera, this actor carries no owner reference, so
fixing it means capturing `gCurrentPlayer` into its additional-actor-data at spawn time and using
that throughout — 280 instructions, and it rewrites a live player state machine, so it belongs in
`patches/` rather than a mod-side hand-copy.

### Shared inventory

`func_global_asm_8067B100` also computes the live per-Kong progress pointer:

```c
D_global_asm_807FD568 = &D_global_asm_807FC950[cc_player_index].character_progress[character];
```

`D_global_asm_807FC950` is `PlayerProgress[4]`, one record per player (`variables.h:45`). Records
1-3 are `bzero`'d by `func_global_asm_806C9AE0` and only record 0 is ever filled by `loadTheGame`
(`saveFile.c:874`), so players 2-N were reading and writing a blank inventory — no moves, no coins,
no bananas. The same patch forces the **outer** index to 0 while keeping the per-Kong sub-index,
which is the shared-progress model this mod is designed around and matches `saveTheGame`, which
only ever persists record 0.

### Development Notes

**Patching constraints.** These govern every change to the recompiled game side and were both
learned by burning test cycles:

* **`RECOMP_HOOK` and `RECOMP_HOOK_RETURN` do not work in this project.** They require the runtime
  to live-recompile the target function at mod-load time, and that fails *silently* — the mod
  simply refuses to load, with no useful error (the live recompiler's own error output is discarded
  in `lib/N64ModernRuntime/librecomp/src/mods.cpp`).
* **`RECOMP_PATCH` (full function replacement) works, but only for small, simple functions**, since
  the body has to be reproduced verbatim from the decomp source by hand. Measured calibration:

  | Function | Size | Result |
  |---|---|---|
  | `spawnActor` | `0x6C` = 27 instr | works |
  | `func_global_asm_806C7C10` | `0x84` = 33 instr | works |
  | `func_global_asm_806C7D40` | `0x3A4` = 233 instr | judged too risky |
  | `func_global_asm_805FE7FC` | `0x688` = 418 instr | **failed** (crashed) |

  Sizes come from `DK64Syms/dump.toml`. Always check the instruction count before proposing a
  replacement, and prefer patching a small callee over a large caller. A function that is unmatched
  in the decomp (`#pragma GLOBAL_ASM`, or sitting inside a `/* */` block) has no C body to copy and
  **cannot** be `RECOMP_PATCH`ed.
* For unmatched or oversized targets, reach for a `us.toml` `[[patches.hook]]` rather than a
  `[[patches.instruction]]` single-word patch. The hook's `text` is arbitrary C injected into the
  recompiled body at `before_vram`, with `ctx` and `rdram` in scope, so it can declare locals, loop,
  and call `extern "C"` host functions — which makes it viable on a function of *any* size or
  matched status, and the only option when the value that needs correcting is a register that is
  live at just one instruction. Read the target in `RecompiledFuncs/*.c` to choose the vram and
  confirm what is live there. Address globals with the `MEM_*` macros and a sign-extended literal,
  e.g. `MEM_W(0x0, (int32_t)0x807FC924)`; `MEM_B`/`MEM_BU`/`MEM_H` apply the endian XOR for you.
  Confirm each address against generated code that reads the same global rather than trusting a
  symbol dump alone.
* Do not grep the built exe for a newly added string literal as a build-freshness check. Clang
  unrolls an inlined byte-push loop into immediate stores, so the literal is genuinely absent from
  a correct build. Check `llvm-nm` on the objects instead — the definition shows as `T`, the
  reference from `RecompiledFuncs/` as `U`.
* When the decomp C is unmatched or looks wrong, `RecompiledFuncs/*.c` is the actual recompiled
  output and is ground truth.
* `patches/` is the safest home for a patch — it is build-validated by `strict_patch_mode`, so a
  wrong symbol is a compile error rather than silent runtime corruption. Mod-side patches keep the
  deliverable self-contained, which is preferred where practical.

**Reading the debug log.** Filter by prefix: `[ss]` = mod decisions and the committed player count,
`[snap]` = host-side per-player-slot input counters, `[probe]` = what the *game* sees (pads,
timers, state flags). When checking whether input registered, filter to blocks where
`single_player=0` — a coarse `grep` across the whole log mixes in menu activity and reads as "no
input ever" when input was actually fine.

**Build and deploy loop:**

1. `make CC=<clang> LD=<ld.lld>` in `mods/dk64_splitscreen_main_game/`
2. `./RecompModTool.exe mods/dk64_splitscreen_main_game/mod.toml mods_out`
3. Copy the resulting `.nrm` to `%LOCALAPPDATA%\DK64Recompiled\mods\`
4. Engine (non-mod) changes need a full rebuild first:
   `cmake --build build-cmake --target DK64Recompiled`

The game must not be running when the `.exe` or the deployed `.nrm` is replaced — both are locked
while it runs.

### Debugging and Telemetry Framework

Splitscreen bugs almost all have one shape: the game behaves correctly for player 1 - because
vanilla *means* player 1 wherever it says "the player" - and incorrectly for players 2-4. Finding
those by reading ad-hoc printf output was the slowest part of this work, so the fork carries a
small framework for it.

**Structured, player-attributed telemetry.** `mods/dk64_splitscreen_main_game/src/ss_telemetry.c`
samples a per-player state vector every frame and emits one-line records that always identify the
player:

```
[SS] t=<frame> m=<map> np=<count> p=<player|*> ev=<event> [key=value ...]
```

It also checks ten invariants, each derived from a bug this project actually hit - two players
sharing one Actor, inventory drifting apart, a player wedged in place, `gPlayerPointer` moving off
player 1. Violations are latched, so a problem reports once when it starts and once when it clears.

**A log analyser instead of log reading.**
`mods/dk64_splitscreen_main_game/tools/ss_logcheck.py` turns a capture into a short verdict:

```bash
python tools/ss_logcheck.py report   # invariants PASS/FAIL + player-vs-player contrast
python tools/ss_logcheck.py diff tools/baselines/japes.json   # versus single player
```

The most useful output is the capability contrast - which control states and pads player 0 reached
that another player never did. A missing capability is exactly what a splitscreen bug looks like
from the outside.

**Single-player regression baselines.** The telemetry deliberately samples in single player too, so
a 1P run can be captured as a reference and every later multiplayer run diffed against it. That is
the mechanical form of the project's actual goal: the game should behave the way it did before any
of this, for every player.

**A build/deploy script that cannot ship a stale artefact.**
`mods/dk64_splitscreen_main_game/tools/ss_deploy.py` derives what needs rebuilding from timestamps
(including the easily-missed `N64Recomp.exe us.toml` step), refuses to touch files while the game is
running, and will not report success unless the deployed `.nrm` checksum matches what it just built.

Full documentation is in [docs/splitscreen/](docs/splitscreen/):
[ARCHITECTURE.md](docs/splitscreen/ARCHITECTURE.md) for why the bugs exist,
[DEBUGGING_PLAYBOOK.md](docs/splitscreen/DEBUGGING_PLAYBOOK.md) for symptom-to-cause and the
investigation rules, and [TELEMETRY.md](docs/splitscreen/TELEMETRY.md) for the record format.

## FAQ

#### What is static recompilation?
Static recompilation is the process of automatically [translating an application from one platform to another](https://www.youtube.com/watch?v=lMGu6Ng_3yA&t=55s). For more details, check out the full description of how this project's recompilation works here: [N64: Recompiled](https://github.com/Mr-Wiseguy/N64Recomp).

#### How is this related to the in-progress decompilation project?
Unlike N64 ports in the past, this project is not based on the source code provided by a decompilation of the game. This is because static recompilation bypasses the need for decompiled source code when making a port, allowing ports to be made **without source code**. However, the reverse engineering work done by the decompilation team was invaluable for providing some of the enhancements featured in this project. For this reason, the project uses headers and some functions from the decompilation project in order to make modifications to the game. Many thanks to the decompilation team for all of the hard work they've done.

#### Where is the savefile stored?
- Windows: `%LOCALAPPDATA%\DK64Recompiled\saves`
- Linux: `~/.config/DK64Recompiled/saves`

#### How do I choose a different ROM?
**You don't.** This project is **only** a port of Donkey Kong 64 and it will only accept one specific ROM: the US version of the N64 release of Donkey Kong 64. ROMs in formats other than .z64 will be automatically converted, as long as it is the correct ROM. **It is not an emulator and it cannot run any arbitrary ROM.** 

If you want to play a modded ROM or in another language, note that support for modding and other languages will be added to the project itself in the future and will not rely on you supplying a different ROM. 

## Known Issues
* Intel GPUs on Linux may not currently work. If you have experience with Vulkan development on Linux, help here would be greatly appreciated!
* The prebuilt Linux binary may not work correctly on some distributions of Linux. If you encounter such an issue, building the project locally yourself is recommended. A Flatpak or AppImage may be provided in the future to solve this issue. Adding the Linux version to Steam and setting "Steam Linux Runtime" as the compatibility tool or launching it via Gamescope may work around the issue. Alternatively, running the Windows version with Proton is known to work well and may also work around this issue.
* Overlays such as MSI Afterburner and other software such as Wallpaper Engine can cause performance issues with this project that prevent the game from rendering correctly. Disabling such software is recommended.

## Building
Building is not required to play this project, as prebuilt binaries (which do not contain game assets) can be found in the [Releases](https://github.com/Rainchus/Donkey-Kong-64-Recompiled/releases) section. Instructions on how to build this project can be found in the [BUILDING.md](BUILDING.md) file.

## Libraries Used and Projects Referenced
* [RT64](https://github.com/rt64/rt64) for the project's rendering engine
* [RmlUi](https://github.com/mikke89/RmlUi) for building the menus and launcher
* [lunasvg](https://github.com/sammycage/lunasvg) for SVG rendering, used by RmlUi
* [FreeType](https://freetype.org/) for font rendering, used by RmlUi  
* [moodycamel::ConcurrentQueue](https://github.com/cameron314/concurrentqueue) for semaphores and fast, lock-free MPMC queues
* [Gamepad Motion Helpers](https://github.com/JibbSmart/GamepadMotionHelpers) for sensor fusion and calibration algorithms to implement gyro aiming
* [Donkey Kong 64 Decompilation](https://gitlab.com/dk64_decomp/dk64) for headers and some function definitions, used for making patches or some enhancements
* [Ares emulator](https://github.com/ares-emulator/ares) for RSP vector instruction reference implementations, used in RSP recompilation

Special thanks to [thecozies](https://github.com/thecozies) for designing and helping implement the launcher and config menus!
