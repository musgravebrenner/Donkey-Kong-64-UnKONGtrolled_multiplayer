#ifndef SS_TELEMETRY_H
#define SS_TELEMETRY_H

#include "PR/ultratypes.h"

/* ===========================================================================
 * Splitscreen telemetry - structured, player-attributed runtime diagnostics
 * ===========================================================================
 *
 * WHY THIS EXISTS
 *
 * Every bug in this fork has the same shape: the game does the right thing for
 * player 1 (because vanilla only ever had player 1) and something else for
 * players 2-4. Diagnosing that from ad-hoc printfs cost many play-test cycles,
 * because the old probes shared three weaknesses:
 *
 *   1. They did not say WHICH player the line described, so a log could not be
 *      split into per-player timelines.
 *   2. They were free-form prose, so nothing could be checked mechanically -
 *      every log had to be read by eye.
 *   3. Silence was ambiguous. Three separate probes were read as "the code
 *      never runs" when in fact the probe itself never fired. See the
 *      "Probe discipline" rule in docs/splitscreen/DEBUGGING_PLAYBOOK.md.
 *
 * This module fixes all three. Every record is one line, machine-parseable,
 * and carries the frame, map, player count and player index. A heartbeat proves
 * the sampler is alive, so silence is always meaningful. And the invariants
 * below are derived from bugs we ACTUALLY HIT, so a regression re-announces
 * itself instead of being rediscovered from scratch.
 *
 * The companion analyser is tools/ss_logcheck.py: it turns a log into a
 * PASS/FAIL report, a per-player timeline diff, and a single-player-versus-
 * multiplayer comparison. Read that report instead of the raw log.
 *
 * RECORD FORMAT
 *
 *   [SS] t=<frame> m=<map> np=<count> p=<player|*> ev=<event> [key=value ...]
 *
 *   t    frame counter since boot (monotonic, wraps at 32 bits)
 *   m    current_map
 *   np   cc_number_of_players as the GAME committed it (not what we asked for)
 *   p    player index 0-3, or '*' for a record about global/shared state
 *   ev   event kind. lower-case = informational, UPPER-CASE = a problem.
 *
 * Values never contain spaces, so `key=value` splitting is unambiguous.
 * Floats are logged as truncated integers - printf on the game side is the
 * host's recomp_printf and %f is not worth trusting for this.
 *
 * EVENT KINDS
 *
 *   boot     one line at first sample; identifies the build and log level
 *   hb       heartbeat; proves the sampler runs even when nothing changes
 *   state    a player's sampled state vector, emitted only when it changes
 *   cmp      periodic field-by-field comparison of players 1-3 against 0
 *   map      map transition, with the per-player arrival state
 *   INV      an invariant was violated (see the table below)
 *   INVOK    a previously violated invariant recovered
 *   DIVERGE  a field that MUST match across players does not
 *
 * VERBOSITY
 *
 * SS_LOG_LEVEL is a compile-time default because the mod has no runtime config
 * channel. Changing it is a mod-only rebuild (fast - no engine rebuild):
 *
 *   0  silent
 *   1  problems only: boot, INV, INVOK, DIVERGE, map
 *   2  default: adds hb, cmp, and state on change
 *   3  firehose: adds unthrottled state sampling. Expect ring-buffer overruns
 *      (the logger prints "ring buffer overran" when that happens) - only use
 *      it when chasing something inside a specific few seconds.
 *
 * COST AND SAFETY
 *
 * Sampling is pure reads; telemetry must never change game behaviour. Position
 * change-detection is done on a coarse quantised grid so that merely walking
 * does not emit a line every frame. Invariants run every SS_INV_PERIOD frames
 * and are latched, so a stuck violation logs once when it starts and once when
 * it clears rather than 60 times a second.
 * ===========================================================================
 */

#define SS_LOG_LEVEL 2

/* Frames between heartbeats, periodic comparisons, and invariant sweeps. The
 * game runs at 60fps here (and can run higher - see the framerate option), so
 * these are "about" 2s / 1s / 8 frames. */
#define SS_HB_PERIOD   120
#define SS_CMP_PERIOD   60
#define SS_INV_PERIOD    8

/* A player counts as stuck if its quantised position has not changed for this
 * many sampled frames. Deliberately generous: standing still is legal, so this
 * is a "wedged for four seconds" detector, not a "not moving" one. */
#define SS_STUCK_FRAMES 240

/* Position quantisation for change detection, in world units. DK64's Kongs
 * move on the order of 10 units/frame, so 32 emits roughly while-walking
 * updates a few times a second rather than 60 times. */
#define SS_POS_QUANT 32

/* Invariant ids. Each one exists because we hit the bug it describes; the
 * comment is the symptom to look for in the playbook.
 *
 * Keep these numerically stable - tools/ss_logcheck.py maps them to names, and
 * older logs stay readable only if the ids do not get renumbered. */
#define SS_INV_PTR_NULL     1  /* active player with no Actor: crash risk */
#define SS_INV_PTR_ALIAS    2  /* two players share one Actor: merged input */
#define SS_INV_KONG_ALIAS   3  /* two players are the same Kong in Adventure */
#define SS_INV_PAD_SHARED   4  /* two players locked to one pad id */
#define SS_INV_MELON_PARITY 5  /* melon capacity differs: "player 2 had 1/3" */
#define SS_INV_STUCK        6  /* wedged player: the autowalk class of bug */
#define SS_INV_COUNT_HOST   7  /* game count disagrees with host controllers */
#define SS_INV_GPLAYER_P0   8  /* gPlayerPointer drifted off player 0 */
#define SS_INV_EXIST_GAP    9  /* i < np but does_player_exist is false */
#define SS_INV_CS_STALL    10  /* control_state_progress frozen: barrel stuck */
#define SS_INV__COUNT      11

/* Called once per frame from the mod's dk64recomp_every_frame callback, before
 * any of the mod's own corrective writes, so what it reports is the state the
 * GAME produced rather than the state we then fixed up. */
void ss_telemetry_frame(void);

/* Tell the sampler whether we are currently in forced Adventure splitscreen.
 * A few invariants only hold there - two players sharing a Kong is legal in
 * Kong Battle and on the character-select screen, so checking it everywhere
 * produces false positives. Call once per frame. */
void ss_telemetry_set_adventure(u8 adventure);

/* Read back the flag above. Lets other translation units gate on "are we in
 * forced Adventure splitscreen" without reaching for splitscreen_main.c's
 * static s_we_forced_multiplayer. */
u8 ss_telemetry_is_adventure(void);

/* Announce a map transition. Separate from the per-frame sampler because the
 * interesting moment is the map load itself, and the sampler's change detection
 * would otherwise report the whole state vector as "changed" with no
 * explanation of why. */
void ss_telemetry_map_load(void);

/* One-off annotation from elsewhere in the mod, so hand-placed probes share the
 * one format and get player attribution for free. `player` may be 0xFF for a
 * record about shared state, which prints as `p=*`.
 *
 * Use this instead of a bare recomp_printf: a line that ss_logcheck.py cannot
 * parse is a line that will be read by eye, which is what this module exists to
 * avoid. */
void ss_telemetry_event(u8 player, const char *ev, const char *k1, s32 v1,
                        const char *k2, s32 v2);

/* Current frame counter, for callers that want to correlate their own output. */
u32 ss_telemetry_frame_counter(void);

#endif /* SS_TELEMETRY_H */
