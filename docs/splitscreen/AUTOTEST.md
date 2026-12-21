# Automated play-testing

A scenario written in the mod plays a situation against the real game with virtual
controllers, checks game state, and reports PASS or FAIL. One run takes about 45 seconds and
needs nobody at the keyboard. Added 2026-12-13, when about twenty fixes were waiting for a
manual play-test.

## Running

```bash
python mods/dk64_splitscreen_main_game/tools/ss_autotest.py --list
python mods/dk64_splitscreen_main_game/tools/ss_autotest.py coop_smoke --players 2
python mods/dk64_splitscreen_main_game/tools/ss_autotest.py coop_warp --players 3 --no-build
```

| Option | Meaning |
|---|---|
| `--players N` | Virtual controllers, 1-4. The mod unlocks enough Kongs on the test save for N players. |
| `--timeout S` | Scenario timeout in seconds (default 600). |
| `--save PATH` | Save file to start from. Default: a copy of the user's current save. |
| `--no-build` | Run the current build without calling `ss_deploy.py` first. |

Exit codes: `0` PASS, `1` FAIL, `2` no verdict.

The runner prints the build's checksums, the scenario's `ev=test` records, the telemetry
invariants (`ss_logcheck.py check`), and the verdict. Each run keeps its folder in
`autotest_runs/<time>_<scenario>/` (gitignored, last 10 kept):

| File | Contents |
|---|---|
| `dk64_input_debug.log` | The full telemetry log. Feed it to `ss_logcheck.py report <log>` |
| `result.txt` | The watchdog's verdict, `key=value` |
| `stdout.txt`, `stderr.txt` | The game's console output: ROM, mod-load and SDL errors land here |
| `dk64_crash.log` | The crash recorder's entry, if it crashed. `ss_crash.py <path>` names the frames |
| `home/` | The throwaway app folder: ROM, config copies (sound muted), the .nrm, the save |

## Verdicts

| Verdict | Exit | Meaning |
|---|---|---|
| `PASS` | 0 | Finished; every check passed |
| `FAIL` | 1 | Finished with failed checks; the `ev=test what=check ok=0` lines say which |
| `TIMEOUT` | 2 | Still running at the timeout; `phase=` says where it stopped |
| `NO_MOD` | 2 | The mod never ticked: the game did not start or the mod did not load. Read `stdout.txt` |
| `HANG` | 2 | The mod ticked, then stopped for 30 s: the game thread is stuck |
| `ERROR` | 2 | The runtime raised an error dialog; `message=` has its text |
| `CRASH` | 2 | The process died without a result; the crash section names the frames |

A scenario that makes no checks is reported as FAIL, never PASS.

## How it works

| Part | File | Job |
|---|---|---|
| Runner | `mods/.../tools/ss_autotest.py` | Builds, makes the throwaway app folder, launches, waits, reports |
| Engine | `src/game/autotest.cpp` | Virtual pads, watchdog, result file, self-exit. Inert unless `DK64_AUTOTEST` is set |
| Mod | `mods/.../src/ss_autotest.c` | Boots to save file 1, waits for gameplay, runs the scenario, logs checks |

The engine is switched on by environment variables. Their full contract is in the header of
`autotest.cpp`:

- `DK64_AUTOTEST` names the scenario.
- `APP_FOLDER_PATH` points saves, config and mods at the throwaway folder. Windows honours it
  through the RecompFrontend patch.
- `--game dk64` (librecomp's own switch) skips the launcher.

While autotest is on, only the virtual pads exist: every controller read and controller count
answers from them. Real pads and the keyboard can't disturb a run.

The update checker (README base change 12) is off in every autotest run and logs
`[update] off: autotest run`. To test it, set `DK64_UPDATE_CHECK=force` in the shell that
starts the runner, since the runner passes its environment through. Add
`DK64_UPDATE_CHECK_VERSION=0.9.0-alpha` to make it find a newer release. The run log then shows
the `[update]` decision. A scenario run never shows the prompt, because `--game dk64` skips the
launcher. To check the prompt itself, run `ss_autotest.py --launcher --capture 25`. It starts on
the launcher and saves `window.png` in the run folder after 25 s, taken with `PrintWindow` on the
game's own window, so no other window can appear in it. The engine watchdog then ends the run as
`NO_MOD` at its 120 s boot limit, which is the expected end in this mode (exit code 0).

**Boot path, measured:** the scenario presses Start through the Nintendo logo, the DK Rap and the
attract demo, then A on the main menu (`game_mode` 5). Default selections lead into save file 1.
`ss_autotest.c` traces this through the decomp at `at_boot_step`. DK Isles (map 34) is reached at
about tick 760.

**Ticks, not frames:** `dk64recomp_every_frame` runs once per game logic tick, about 30 a second.
The game's own mode timers are written as seconds × 30. Runs measured about 1140 ticks in 42.5 s,
startup included. Size every limit in ticks.

## Writing a scenario

In `ss_autotest.c`:

1. Write `static s32 sc_<name>(u32 f)`. `f` counts frames since the scenario started; return 1
   when finished. Drive pads with `at_pad(pad, buttons, x_pct, y_pct)`. They are reset to
   neutral every frame, so hold an input by setting it every frame.
2. Record every verdict with `at_check(player, "name", ok, measured, limit)`. The name has no
   spaces. Always log the measured value and the limit.
3. Add a row to `s_scenarios`, on one line in the existing shape: the runner reads the table
   from the source.

Rules, each learned from a run:

- **Calibrate first.** Before the thing under test, check something known to work, so a broken
  harness fails loudly. `coop_smoke`'s spawn checks do this for everything after them.
- **Expect walls.** A stick push can be blocked. `coop_smoke` tries four directions. In the
  first 2P run, player 2's first two directions moved only 32 and 15 units.
- **Expect loading zones.** In 1P, the DK Isles arrival point is right at the Training Grounds
  exit. A fixed 45-frame push walked into it, and each reload repeated the push until TIMEOUT.
  Stop pushing as soon as the distance needed is covered, and treat a map change as evidence.
- **Wait for gameplay.** `at_gameplay_ready(n)` means Adventure mode, no map change pending, no
  cutscene, no autowalk, and n players spawned. Re-check it every frame of a measurement.
- **Use the game's own functions** (`805FF378` for a transition) rather than writing state,
  unless the scenario says why.
- **Kong Battle is the baseline** (CLAUDE.md rule 6). A scenario for an Adventure subsystem
  with a Kong Battle equivalent should run both modes. No Kong Battle boot path exists yet.

## Scenarios

| Scenario | Checks | Status |
|---|---|---|
| `coop_smoke` | Player count = controllers, an Actor each, distinct Actors and Kongs, each pad moves only its own Kong | PASS 1P and 2P (2026-12-13, again 2026-12-14 after the PvP fix) |
| `coop_warp` | Isles → Japes through `805FF378`: everyone arrives within 120 units of player 1, then `coop_smoke` again on Japes | PASS 1P and 2P: player 2 landed 69 units from player 1 |
| `coop_arrival_health` | Every player has full health (4 per melon) on arrival | PASS 1P-4P since 2026-12-14. Before that it FAILed 2P on every run: player 2's Kong-Battle hitbox hurt player 1, stacked on the same arrival point. Fixed in `80679DC4` (ARCHITECTURE.md, Open row "Player 1 loses a health segment"); `ev=pvp_drop` shows each blocked hit |
| `coop_bananaport` | Each player in turn is placed on a DK Isles bananaport and presses Z: that player enters the warp (`0x52`) within 45 ticks, lands within 60 of the partner pad, and no other Kong moves more than 25. Player 1 tries the pads nearest the arrival point until one warps; the others then walk off the arrival pad | PASS 1P-4P (2026-12-18). Every warp starts 3 ticks after Z and takes 133-137 ticks |
| `coop_bananaport_stacked` | The same, but each player stays on the arrival pad while the next one warps | PASS 1P-4P since 2026-12-18. Before that it FAILed 2P: with player 1 standing on pad 19, player 2's Z on its partner 21 was an ordinary crouch. Fixed by the `8063EA14` entry hook (ARCHITECTURE.md, Resolved row "Bananaport dead while another Kong waits on the far pad") |
| `coop_bananaport_shared` | Every Kong is placed on the source pad and a player other than player 1 presses Z. `pad_shared` proves the others are locked to the same pad first | PASS 1P-4P (2026-12-18). Needs the routing hook to deliver the warp to every player on the pad (`ev=padwarp_also`); no negative control was run |
| `coop_scoff_feed` | Isles -> Japes -> Troff 'n' Scoff (through the portal's own `805FF9AC`, so the level resolves to Japes). Each player in turn is placed on the feeding pad: Scoff starts within 300 ticks, eats exactly that Kong's 3 bananas, no other Kong's count moves, and the feeding pose (`0x6C`) is that player's. Setup on the throwaway save: Japes fed counts zeroed (the fixture had fed all 60, so Scoff was gone), 3 bananas given to each Kong in play | PASS 1P-4P (2026-12-18) |
| `coop_scoff_feed_crowd` | The same, with the other Kongs placed beside Scoff (70 units), nearer to him than the Kong on the pad (229) | PASS 1P-4P since 2026-12-18. Before that it FAILed 2P: Scoff ate the bystander's bananas. Fix in ARCHITECTURE.md §5 |
| `cs_sweep` | Plays every DK Isles cutscene that can run out of context (`playCutscene` from the map bank, with a watchdog `8061D4E4`). Skips empty ones and those whose functions change map (`0x22`), name a tied actor that is not loaded, or index past the bank's `function_count`. Each must start, be full-screen in co-op, run within 15% (or 6 ticks) of the length its camera points add up to, and leave the split as it was | PASS 1P and 4P (2026-12-19): 14 of 33 played, 9 timed. 4P FAILed before the cutscene clock fix: 24% of the expected length, against 99% in 1P (ARCHITECTURE.md, row "text bubble unreadable; cutscenes run fast") |
| `cs_sweep_japes` | `cs_sweep` on Jungle Japes | PASS 1P, 2P and 4P (2026-12-19). The 4P crash after cutscene 8 (`80715E94`, sprites) was sprites spawned during the full-screen draw getting one view's buffers - fixed (`ev=fs_alloc`, ARCHITECTURE.md). Cutscene 18 ends with its bubble still up: any player's B closes it, then the split comes back |
| `cs_text_any_player` | A text bubble in free play, then while a player is paused, then inside a cutscene: it goes full-screen, each player in turn closes it with B, a paused player's B does not close it, and the split comes back | PASS 1P and 4P (2026-12-19). Before the fixes 4P FAILed 6 of 28: free bubbles stayed split, and the B that closed a pause menu also closed player 1's bubble |
| `boss_lose` | Army Dillo through Troff 'n' Scoff's boss door: everyone in, split, as DK. Players 1..N-1 are hit until dead: each is knocked out (`ss_out`), frozen (30 ticks of full stick move it no more than 12 units beyond its drift in the 30 ticks before with nothing pressed: King Kut Out respawns Kongs into water, where a frozen Kong still drifts), keeps health, and the fight goes on. The last death takes everyone to Troff 'n' Scoff, nobody left frozen | PASS 1P and 4P (2026-12-19) |
| `boss_win` | `boss_lose`, but the last player collects a boss key dropped beside them (`806A5DF0`, the flag the boss's own death uses). The players the test still needs in are kept at full health, because the boss fights on throughout | PASS 1P and 4P (2026-12-19): everyone back on Japes 424 ticks after the pickup. The first 4P run, without the health top-up, had the boss kill the last player; the exit then stalled 250+ ticks and the game crashed. That exposed the per-frame exit request fixed in `80712830` (ARCHITECTURE.md, "Co-op boss fights") |
| `arena_lose` | Beaver Brawl from a Japes barrel: everyone in as their own Kong. Arenas are hostile, so beavers knocking out other players is allowed (`fight_goes_on`), and a knocked-out Kong being pushed about is only noted; the freeze bit is still checked. The last death takes everyone back to Japes | PASS 1P and 4P (2026-12-19). The first 4P run found the last player's out-of-bounds death requesting the exit on every frame (252 times); now requested once |
| `arena_win` | `arena_lose`, but the arena's timer is run out (`func_bonus_80024E38`, timer state 5) and the last player is placed on the crown: everyone leaves together | PASS 4P (2026-12-19) |
| `bonus_win` | Mad Maze Maul (easy), with players knocked out by falling below the floor (the map's bit `0x800` makes a hit do nothing), then the controller's WIN state `0x12`: everyone leaves together | PASS 4P (2026-12-19) |
| `bonus_lose` | Mad Maze Maul (easy): players 1..N-1 fall and are knocked out, then the last one falls. The Try Again dialog must come up, be full-screen in co-op, wait, and take B from the LAST player's pad (a player other than player 1 in co-op): everyone back on Japes, nobody frozen | PASS 1P and 4P (2026-12-19): dialog 91 ticks after the last fall, answered 3 ticks after the press. Before the fixes it FAILed 1P and 4P alike: no scenario answered the dialog; in 4P it was also hidden under the black tiles, and only player 1's pad could answer it |
| `bonus_retry` | `bonus_lose`, answered with A: the same map reloads with everyone back in, nobody knocked out or frozen, the split as before, distinct Kongs, and the game's controller running | PASS 1P, 2P and 4P (2026-12-19). The first 4P run came back with three players still knocked out: the reload is asked for while the game is frozen, where `ss_pause_update` does not run |
| `coop_friendly_fire` | Two players stand together for 45 ticks (nobody may lose health), then player 2 faces player 1 at a 30-unit gap and taps B: player 2 must enter an attack state and player 1 must lose health. Friendly fire is the design; incidental damage is not. Since Kongs carry Kongs, B between two standing Kongs lifts; player 1 is kept from being offered (`PaaD->unk1F4` freeze bit 0x20 for the punch) so the B still punches | 2P FAILed `punch_hurts` (2026-12-19): the `80679DC4` filter dropped the punch (`pvp_drop src_cs=38`) as well as idle body contact (`src_cs=12`). Fixed by a whitelist of attack states in `ss_drop_player_hit` |
| `rambi_wall` | Japes. Player 1 drops onto the Rambi crate and becomes Rambi. In 2P+, player 2 (a Kong) is placed facing the idle Rambi 32 units away and presses B: it must do some other move (`kong_b_registered`, calibration) and never lift Rambi (`rambi_not_lifted`). Then Rambi is put south-east of hut wall prop 237 (the user's approach) and steers at it: for 200 ticks with B alone (headbutts, cs 0x29) the wall must stand; then holding Z and tapping B (the charge, cs 0x2F) must break it within 220 ticks. The prop scripts near the crate and the wall are dumped (`what=prop`, `what=propblock`) and their variables logged when they change (`what=propvars`) | PASS 1P and 2P (2026-12-20): headbutts leave wall 237 standing, the charge breaks it in 79-83 ticks, identically in 1P and 2P. Wall 237's break block needs cs 0x2F only; walls 53/54 by the crate take cs 0x29 or 0x2F but were already broken on the user's save. So "rhino walls won't break" was B without Z. The first runs never reached the wall: `at_place` moved Rambi 1000 units but left the previous position (`unk88/8C/90`), and the swept collision walked it back to the crate; `at_rw_place` sets both |
| `coop_tree_climb` | DK Isles. Player 1 is placed 26 units from the tree nearest (2330, 1785) (from the climbable list `D_807FDCC0`, type 1), facing it, jumps at it (`grabbed_tree`) and climbs with the stick held up (`climb_started`, cs 0x59 progress 3). For 70 ticks player 2 jumps twice at the arrival point. Player 2 must have been airborne (`other_jumped`, calibration); player 1 must stay on the tree, never drop back to progress 0 (`no_regrab`) and climb at least 40 units (`climbed`) | Before the fix (2026-12-20, 2P): FAIL, re-grabbed on each of player 2's jumps, 14 units climbed. After the `8072F120` hook (`ss_climb_skip_other`): PASS, no re-grab, 88 units, `ev=climbskip` logged |
| `coop_kong_carry` | 2P+. Player 2 is placed 32 units north of player 1, who faces them. Round 0: player 2 walks while player 1 taps B, and nothing may be lifted (`no_lift_while_target_walks`; the B punches instead). Rounds 1 and 2, with both standing: B must play the lift (cs 0x47) and carry player 2 (`lift_animation`); for 60 ticks player 2 must stay carried, at least 20 units up, within 30 of player 1, with player 1 not shoved and nobody hurt; B again must throw (cs 0x4B), and player 2 must take the knockback (cs 0x31), lose health, and land at least 150 units from player 1, ahead of them. Round 2 repeats the throw because the game drops a repeat hit from the same attacker animation (`806CA1B4`). Round 3: health refilled, both face each other and press B on the same tick; exactly one may carry, never both (`mutual_never_both`, `mutual_one_carrier`), and that carrier's throw must land (`mutual_throw_lands`) | PASS 2P and 4P (2026-12-20): landed 183 units out in 24 frames, one segment per throw; in round 3 both started a lift and player 2 gave way (`what=cancel`). The first runs found a corridor at the arrival point (walls about 90 units apart in x), so the test throws north; at 25 units player 2 landed on player 1's head and bounced there for good (cs 0x30) |
| `boss_lose_<level>` | `boss_lose` on Dogadon (Aztec, Fungi), Mad Jack, Pufftoss, Army Dillo 2 and King Kut Out, through each level's Troff 'n' Scoff. A player left standing at 0 health 150 ticks after the hit-kill gets the game's own instant death (action `0x3F`), because nothing else hits them there | All six PASS 4P (2026-12-19); Castle also PASS 2P and 1P. On the way: Caves 4P hung in Troff 'n' Scoff (the audio thread spun on an overflowed event queue, fixed); Factory 4P crashed on arrival (heap, fixed); Aztec and Fungi needed the instant-death fallback; Castle 2P/4P were sent back to the Castle Lobby by the entrance door's script (ARCHITECTURE.md, fixed), and King Kut Out's water drifts frozen Kongs (the freeze check now subtracts that drift) |
| `arena_lose_<arena>` | `arena_lose` on the other eight battle arenas. When the arena's enemies knock out the remaining players before the scenario does, the arena ending is checked as `all_out_then_ended` | All eight PASS 4P (2026-12-19, batch 9), with `all_out_then_ended` accepting the one Kong whose death runs the ordinary ending; Arena Ambush PASS 1P |
| `bonus_lose_<game>` | `bonus_lose` on Stealthy Snoop, Stash Snatch, Splish-Splash Salvage and Speedy Swing Sortie | All four PASS 4P (2026-12-19). Salvage and Sortie run in timer mode (`CH_KILL_TIMER`): nobody is knocked out and the game is lost on its own timer, because neither fall kills - underwater the Kong swims (cs `0x4F`), and Sortie's drop leaves the Kong idle on the floor below (`knocked_out ok=0 a=12`) |
| `race_lose_aztec`, `race_lose_caves` | A beetle race entered from its level (`CH_VIA_LEVEL`, plain 805FF378): everyone in, split, as the race's Kong (Tiny / Lanky); nobody races (`CH_KILL_RACE`), so the AI beetle wins, the race ends, Try Again goes full-screen, and B takes everyone back to the level as their own Kongs (`own_kong_back`). The wait for the prompt is `CH_RACE_LIMIT` (12000 ticks) | PASS 4P, Aztec PASS 1P (2026-12-19): `ev=race_init racers=5 ai=1`, `ev=race_end finished=1` |
| `race_retry_aztec` | `race_lose_aztec`, but Try Again is answered with A: the race restarts with everyone back in, split, still as Tiny (`retry_kong_is_race_kong`) | PASS 4P (2026-12-19): `ev=race_retry kong=3`, then a second `race_init racers=5` |
| `cart_lose_japes` | The Jungle Japes minecart ride entered from Japes (`CH_VIA_LEVEL`): everyone in, split, as Diddy, one cart each; nobody steers (`CH_KILL_RACE`), so the ride ends well short of 50 coins, Try Again goes full-screen, and B takes everyone back to Japes (map 7) as their own Kongs. The ride takes about 4500 ticks, inside `CH_RACE_LIMIT` | PASS 1P, 2P and 4P (2026-12-20): `ev=cart_rider` for players 2-4, `ev=cart_end stopped=1 posed=1`, Try Again about 4470 ticks in. The passive ride's team total was 5 coins in 2P and 10 in 4P: every cart's pickups add to the one counter, so a bigger team reaches Squawks' 50 more easily. This is kept for now by decision (2026-12-20); per-player counts are logged under "Deferred by design" in ARCHITECTURE.md |
| `blast_lose_japes` | The Jungle Japes Baboon Blast entered from Japes (plain 805FF378 from the level; the pad's own cutscene and warp are vanilla): everyone in, split, as DK (`course_kong_is_dk`). Players in a barrel tap A every 40 ticks from tick 300; unaimed shots miss the next barrel, so everyone falls in turn. Checks: the intro launched player 1 (calibration), every player was launched and reached a barrel (the engine launches players 2-4), every fall but the last was a knock-out, and the last took everyone back to the level. Logs every player's position, state and `noclip_byte` every 5 ticks while anyone flies (`what=note bb`) | PASS 1P, 2P, 3P and 4P (2026-12-20) |
| `blast_lose_<level>` | `blast_lose_japes` on the Aztec, Galleon, Factory, Caves, Castle and Fungi courses, each entered from and returning to its level | PASS 2P on all six, Castle also 4P (2026-12-20, final build). Galleon and Castle log `what=rearm` after each knock-out. `ss_logcheck` flags `CS_STALL` on Castle and Caves: a Kong sitting in a barrel (cs `0x42`) until it fires, which recovers |
| `blast_hold_japes` | 2P+. Player 1 fires once from the first barrel and, in flight, is placed inside the barrel the measured flight direction leads to (unaimed shots never reach it). The engine launches player 2 into the first barrel; player 2 presses A once. That shot must be held for 90 ticks while player 1 sits in the target (`shot_held_while_target_busy`), and must go with no second press once player 1 has fired out (`held_shot_went_when_free`) | PASS 2P (2026-12-20): `ev=blast what=hold why=busy yaw=1530`, released 33 ticks after player 1 left |

Run `--all --players 2` before and after a change to see what it fixed or broke. The pinned save
is `autotest_runs/fixture_DK64.bin`, copied from the user's save on first use.

## Telemetry noise in automated runs

The runner prints `ss_logcheck.py check` for every run. In the first runs:

- **COUNT_HOST** fired on the logo and the main menu, which are single player by design. Fixed:
  it is now gated on `game_mode_copy` (the mode in effect). Gating on `game_mode` was not enough,
  because confirming a save file sets that to Adventure while the menu is still loaded.
- **CS_STALL** and **STUCK** (fixed 2026-12-18) both fired on any Kong left standing for 240
  ticks: player 2 idling in `coop_smoke` from t=765 to t=1008 tripped both. STUCK now needs the
  stick pushed, and CS_STALL skips the resting states (`0x0C`, `0x0D`, `0x57`, `0x58`); see
  TELEMETRY.md. Logs from before then carry these false positives.
- **PAD_SHARED** (fixed 2026-12-18) failed `coop_bananaport_stacked`, where player 2 lands on the
  pad player 1 waits on. Two Kongs on one pad is legal, so it now needs the two players to be more
  than 120 apart.
- **Health divergence** was the arrival-health bug above (fixed 2026-12-14). Note that health is per
  player by design (ARCHITECTURE.md §6), so the analyser's `MUST_MATCH = ("melons", "health")`
  will also flag a legitimate hit taken by one player.

## Control states seen in play

Read from the user's 1P session on 2026-12-18 (Isles -> Japes -> Beaver Brawl -> Troff 'n'
Scoff -> Army Dillo, `ev=state` records only: the `ev=input` recorder was added after it) and from
the scenarios. Useful when a scenario has to wait for, or rule out, a particular move.
"Confirmed" means an autotest drove the input and the recorder logged it; the rest are inferred
from where they appeared in the human session.

| State | Meaning | Basis |
|---|---|---|
| `0x0C` | standing | confirmed (no input) |
| `0x0D` | walking / running | confirmed (stick; the intro autowalk logs `stick=N2 cs=13`) |
| `0x17` | jump | inferred |
| `0x1C` | Simian Slam (Z in the air, high enough, move learnt: `806E5C74`) | confirmed in the decomp (2026-12-19); the earlier "airborne after a jump" was a wrong inference |
| `0x1E` | falling / landing | inferred |
| `0x26` -> `0x27` -> `0x28` | ground attack combo (B standing; `0x29` is the running attack) | confirmed: `coop_friendly_fire` logs `attack_state=38` 2 ticks after B |
| `0x2A` | aerial attack (B more than 3 units off the floor, `806E4634` -> action `0xF`); the Kong falls in it afterwards | confirmed in the decomp (2026-12-19) |
| `0x4E` | falling | inferred |
| `0x31` | knocked back / hurt | inferred (health dropped) |
| `0x3C` -> `0x3D` -> `0x0C` | crouch (Z), stand back up | confirmed |
| `0x42` -> `0x45` | inside a barrel, launched | inferred; in a Tag Barrel `kong` changes while in `0x42` |
| `0x51` -> `0x59` | jump at a tree, then climb it | `0x59` confirmed (2026-12-20): its handler is `806DD24C` (state table `0x80750B50` read from the ROM). Progress 0 is the grab animation with the stick ignored, set only by the grab action `806ECC48` (action `0xB`); 1 holding on; 3 climbing up; 4 sliding down; 2 stopping. `coop_tree_climb` drives it with A at the trunk, then the stick held up, about 1.3 units a tick |
| `0x5A` | jump off a tree (A while climbing) | inferred from the user's session |
| `0x57` | hanging on a vine (action `0xC`, `806ECBD4`) | confirmed in the decomp (2026-12-20) |
| `0x29` / `0x2F` (Rambi) | Rambi's B: a headbutt, or the charge if Z is held (`806E41EC`, `unk2A & 0x2000`) | confirmed: `rambi_wall` |
| airborne (flag 0x80) | states 23, 25-32, 34, 42, 62, 81, 88, 90, 142 have bit 0x80 in the u16 at +4 of their state-table entry: the states from which a Kong may grab a tree or vine (`code_CEAE0.c:397`) | read from the ROM (2026-12-20) |
| `0x52` | bananaport warp, progress 1 -> 2 -> 8 -> 10 -> 14, ~133 ticks | confirmed (Z on an active pad) |
| `0x57`, `0x58` | swimming | inferred |
| `0x87` / `0x88` | walking out of / into a loading zone | inferred |

## Bananaport facts

Measured on DK Isles by the `coop_bananaport` runs and the user's 1P session, 2026-12-18:

- **Z on an active pad** goes from `0x0C` to `0x52` in 3 ticks, with no crouch in between. The
  warp runs progress 1 -> 2 -> 8 -> 10 -> 14 over ~133 ticks. **Z on an inactive pad** is an
  ordinary crouch: `0x0C -> 0x3C -> 0x3D -> 0x0C`.
- **On the fixture save**, the two pads nearest the arrival point are inactive: index 22 (type
  0x212, partner 23 up at y=1200) and index 20 (type 0x210, partner 24). The active pair is 21
  (2733,500,2348) and 19 (3044,500,978), type 0x211.
- **The pad script**, identical across DK Isles pads 15-24 apart from ids and flags, is given at
  `ss_bp_arm_override` in `src/game/recomp_api.cpp`. Standing on pad A writes 20 into its partner
  B's script state every frame. B then mails the warp (opcode 0x49, type 5) to the player, and
  the Z press takes it.

The Japes data below was read from the ROM setup files and the decomp on 2026-12-13, before any
of this was measured:

- **Props:** `Prop *D_global_asm_807F6000`, stride 0x90, count `D_global_asm_80747D70`. Position
  is at 0x00/0x04/0x08, `object_type` (s16) at 0x84, the setup id at 0x8A. The game's own
  iterator is `func_global_asm_8063254C(type, &cursor, &x, &y, &z, &unk88, &unk8A)`.
- **Bananaport types:** 0x210-0x214, two pads each. Which type is which pad number is inferred,
  not verified.
- **Japes pads** (x, y, z): 0x214 ids 89/90 at (914, 280, 796) and (1516, 280, 1202). 0x213 ids
  152/159 at (1492, 280, 1424) and (1521, 790, 2302). 0x212 ids 94/111 at (1599, 280, 2217) and
  (1697, 280, 3887).
- **Standing on a pad:** floor collision sets `actor->unk10C` to the prop's id, with
  `locked_to_pad` (0x110) = 1. The warp is prop-script opcode 0x49, which this fork routes to the
  player on the pad (`us.toml` hook at 0x80641578). The trigger is crouching (Z) on the pad. A
  pad activates itself the first time a player stands on it (script block 2: opcode 0x6B sets the
  pad's own permanent flag, which condition 0x2D tests), and a pair warps only once both pads are activated.
- **Teleporting a player** (the spawn code's own writes, `806C90C4`): if `locked_to_pad`, first
  call `func_global_asm_80672C30(actor)`. Then write x/y/z (0x7C/0x80/0x84), `unkA0` = y,
  `unkAC` = -10000.0f, and `y_rotation` (0xE6) with `unkEE` (0xEE). Writes made from the frame-top
  callback are seen by that tick's actor update.

## Setup traps (all hit on 2026-12-13)

- **Working directory.** Assets load relative to it on Windows (`get_program_path()` is `""`),
  so the exe must start from the repo root. Started from `build-cmake/` it aborts with
  `0xC0000409` just after the GPU device is created. That was the "Claude's launches die in
  renderer init" belief, which held for three months.
- **Store Python and `%LOCALAPPDATA%`.** `python` here is an MSIX package. A new folder it
  creates under `AppData\Local` is silently redirected into its private `Packages\...\LocalCache`.
  The first run put the ROM there, the game found none, and the run ended NO_MOD. Runs therefore
  live in the repo.
- **Output order.** The runner's subprocesses write straight to the console; the runner sets line
  buffering so their output stays in order.
