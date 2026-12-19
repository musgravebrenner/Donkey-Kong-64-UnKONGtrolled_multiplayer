/* ===========================================================================
 * Automated play-test scenarios (2026-12-13)
 * ===========================================================================
 *
 * WHY THIS EXISTS
 *
 * Every fix used to wait for a human play-test. This file plays the situation itself: it drives
 * virtual controllers, checks game state, and reports PASS/FAIL. The engine half is
 * src/game/autotest.cpp (virtual pads, watchdog, result file); the runner is
 * tools/ss_autotest.py, which is what to call:
 *
 *     python mods/dk64_splitscreen_main_game/tools/ss_autotest.py coop_smoke --players 2
 *
 * Everything here is inert unless the engine says a run is in progress
 * (recomp_autotest_active), so an ordinary game never takes any of these paths.
 *
 * HOW A SCENARIO RUNS
 *
 *   BOOT     press through the logo, the DK Rap and the main menu into save file 1
 *   SETTLE   wait for gameplay: Adventure mode, every player spawned, no cutscene, no load
 *   RUN      the scenario's own function, once per frame, until it returns 1
 *   DONE     recomp_autotest_finish(failed checks); the engine ends the process
 *
 * Each phase change, check and verdict is one [SS] record with ev=test, in the telemetry
 * format (src/ss_telemetry.h), so ss_logcheck.py and the runner read them like any other record:
 *
 *   ev=test what=start  scenario=<name> players=<n>
 *   ev=test what=phase  phase=<id> name=<label>
 *   ev=test what=check  name=<check> ok=<0|1> a=<measured> b=<expected or limit>
 *   ev=test what=note   ...                         free-form context, never a verdict
 *   ev=test what=done   failed=<n> checks=<n>
 *
 * ADDING A SCENARIO
 *
 * Write `static s32 sc_<name>(u32 f)` (f = frames since RUN began; return 1 when finished), use
 * at_check() for every verdict, and add a row to s_scenarios. The runner lists scenarios by
 * reading that table from this file, so keep each row on one line in the same shape.
 *
 * RULES THAT APPLY HERE
 *
 * - Prove the probe fires (CLAUDE.md rule 4). Every scenario must check something that is
 *   KNOWN to work before it checks the thing under test, so a broken harness fails loudly
 *   instead of reading as a pass. coop_smoke's spawn checks play that role for the rest.
 * - Measure, don't assume: log the measured value (a=) and the limit (b=) with every check.
 * - Never fight the game: drive it through its own pads and its own transition function. Writing
 *   positions directly is acceptable only where a scenario says why.
 * ======================================================================== */

#include "recomp_macros.h"
#include "kong_unlocks.h"
#include "ss_telemetry.h"
#include "PR/ultratypes.h"
#include "PR/os_cont.h"
#include "enums.h"
#include "structs.h"

RECOMP_IMPORT("*", s32 recomp_autotest_active(void));
RECOMP_IMPORT("*", s32 recomp_autotest_players(void));
RECOMP_IMPORT("*", s32 recomp_autotest_scenario_is(const char *name));
RECOMP_IMPORT("*", void recomp_autotest_set_pad(s32 pad, u32 buttons, s32 x_pct, s32 y_pct));
RECOMP_IMPORT("*", void recomp_autotest_tick(s32 phase));
RECOMP_IMPORT("*", void recomp_autotest_finish(s32 failed_checks));

extern u8 game_mode;                     /* 0x80755318, enum GameModes (enums.h) */
extern Maps current_map;
extern u8 cc_number_of_players;
extern CharacterChange *character_change_array;
extern u8 current_character_index[];
extern u8 is_cutscene_active;
extern u8 is_autowalking;                /* a scripted walk owns the pads while set */
extern u8 D_global_asm_8076A0B1;         /* bit 0: map change pending (code_3C10.c:368) */
extern PlayerProgress D_global_asm_807FC950[4];
extern void setFlag(s16 flagIndex, u8 newValue, u8 flagType);
/* The game's own map transition, the one every loading zone calls: next map and exit, then the
 * main loop fades and loads. Sets bit 0 of D_global_asm_8076A0B1 until the load completes. */
extern void func_global_asm_805FF378(Maps nextMap, s32 nextExit);

#define AT_MAX_PADS 4

/* ---- phases ----------------------------------------------------------- */
enum {
    AT_PH_IDLE = 0,
    AT_PH_BOOT = 1,
    AT_PH_SETTLE = 2,
    AT_PH_RUN = 3,
    AT_PH_DONE = 4,
};

typedef s32 (*AtScenarioFn)(u32 frame);
typedef struct {
    const char *name;
    AtScenarioFn fn;
    const char *desc;
} AtScenario;

static s32 sc_coop_smoke(u32 f);
static s32 sc_coop_warp(u32 f);
static s32 sc_coop_arrival_health(u32 f);
static s32 sc_coop_bananaport(u32 f);
static s32 sc_coop_bananaport_stacked(u32 f);
static s32 sc_coop_bananaport_shared(u32 f);
static s32 sc_coop_scoff_feed(u32 f);
static s32 sc_coop_scoff_feed_crowd(u32 f);

/* The runner parses these rows (tools/ss_autotest.py list_scenarios): one per line, this shape. */
static const AtScenario s_scenarios[] = {
    { "coop_smoke", sc_coop_smoke, "boot into Adventure co-op: every player spawns as a distinct Kong, and each pad moves only its own Kong" },
    { "coop_warp", sc_coop_warp, "transition DK Isles -> Jungle Japes: everyone arrives together, then coop_smoke's checks again on Japes" },
    { "coop_arrival_health", sc_coop_arrival_health, "every player has full health after arriving on DK Isles (player 1 lost a segment in 2P, 2026-12-13)" },
    { "coop_bananaport", sc_coop_bananaport, "each player in turn crouches on the DK Isles bananaport next to the arrival point: that player, and only that player, warps to the partner pad" },
    { "coop_bananaport_stacked", sc_coop_bananaport_stacked, "coop_bananaport, but each player stays on the arrival pad while the next one warps (players waiting for each other)" },
    { "coop_bananaport_shared", sc_coop_bananaport_shared, "coop_bananaport, but every Kong stands on the source pad and a player other than player 1 presses Z: only that player warps" },
    { "coop_scoff_feed", sc_coop_scoff_feed, "Japes -> Troff 'n' Scoff: each player in turn stands on the feeding pad, and Scoff eats that player's Kong's bananas, nobody else's" },
    { "coop_scoff_feed_crowd", sc_coop_scoff_feed_crowd, "coop_scoff_feed, but the other Kongs stand right beside Scoff, nearer to him than the Kong on the pad" },
};
#define AT_SCENARIO_COUNT ((s32)(sizeof(s_scenarios) / sizeof(s_scenarios[0])))

static s32 s_active = -1;                /* -1 = not asked the engine yet */
static const AtScenario *s_sc = NULL;
static s32 s_players = 0;
static s32 s_phase = AT_PH_IDLE;
static u32 s_phase_frame = 0;            /* frames spent in the current phase */
static u32 s_ready_streak = 0;           /* SETTLE: consecutive frames of ready gameplay */
static s32 s_failed = 0;
static s32 s_checks = 0;
static u32 s_pad_buttons[AT_MAX_PADS];
static s32 s_pad_x[AT_MAX_PADS];
static s32 s_pad_y[AT_MAX_PADS];

/* ---- records ---------------------------------------------------------- */
static void at_prefix(s32 player) {
    if (player < 0) {
        recomp_printf("[SS] t=%d m=%d np=%d p=* ev=test", (int)ss_telemetry_frame_counter(),
                      (int)current_map, (int)cc_number_of_players);
    } else {
        recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=test", (int)ss_telemetry_frame_counter(),
                      (int)current_map, (int)cc_number_of_players, (int)player);
    }
}

/* One verdict. `name` must contain no spaces. */
static void at_check(s32 player, const char *name, s32 ok, s32 measured, s32 limit) {
    s_checks++;
    if (!ok) {
        s_failed++;
    }
    at_prefix(player);
    recomp_printf(" what=check name=%s ok=%d a=%d b=%d\n", name, ok ? 1 : 0, (int)measured, (int)limit);
}

static void at_set_phase(s32 phase, const char *label) {
    s_phase = phase;
    s_phase_frame = 0;
    at_prefix(-1);
    recomp_printf(" what=phase phase=%d name=%s\n", (int)phase, label);
}

/* ---- virtual pads ----------------------------------------------------- */
static void at_pad(s32 pad, u32 buttons, s32 x_pct, s32 y_pct) {
    if (pad < 0 || pad >= AT_MAX_PADS) {
        return;
    }
    s_pad_buttons[pad] = buttons;
    s_pad_x[pad] = x_pct;
    s_pad_y[pad] = y_pct;
}

static void at_pads_neutral(void) {
    s32 i;
    for (i = 0; i < AT_MAX_PADS; i++) {
        at_pad(i, 0, 0, 0);
    }
}

static void at_pads_commit(void) {
    s32 i;
    for (i = 0; i < AT_MAX_PADS; i++) {
        recomp_autotest_set_pad(i, s_pad_buttons[i], s_pad_x[i], s_pad_y[i]);
    }
}

/* A press the game sees as a fresh edge: held for `hold` frames out of every `period`. Menus
 * read newly-pressed buttons, so a button held down forever would register only once. */
static u32 at_tap(u32 frame, u32 period, u32 hold, u32 buttons) {
    return ((frame % period) < hold) ? buttons : 0;
}

/* ---- game state ------------------------------------------------------- */
static Actor *at_player(s32 i) {
    if (character_change_array == NULL || i < 0 || i >= AT_MAX_PADS) {
        return NULL;
    }
    if (!character_change_array[i].does_player_exist) {
        return NULL;
    }
    return character_change_array[i].playerPointer;
}

/* Gameplay is running and nothing is in the way of input: Adventure mode, no map change in
 * flight, no cutscene, and players 0..want-1 all spawned. */
static s32 at_gameplay_ready(s32 want) {
    s32 i;
    if (game_mode != GAME_MODE_ADVENTURE) {
        return 0;
    }
    if (D_global_asm_8076A0B1 & 1) {
        return 0;
    }
    if (is_cutscene_active != 0 || is_autowalking != 0) {
        return 0;
    }
    if ((s32)cc_number_of_players < want) {
        return 0;
    }
    for (i = 0; i < want; i++) {
        if (at_player(i) == NULL) {
            return 0;
        }
    }
    return 1;
}

static f32 at_planar_dist2(f32 ax, f32 az, f32 bx, f32 bz) {
    f32 dx = ax - bx;
    f32 dz = az - bz;
    return dx * dx + dz * dz;
}

/* Integer square root for logging a distance as a whole number (no libm in a mod). */
static s32 at_isqrt(f32 v) {
    s32 r = 0;
    s32 bit;
    s32 n;
    if (v <= 0.0f) {
        return 0;
    }
    if (v > 2000000000.0f) {
        return 44721;
    }
    n = (s32)v;
    for (bit = 1 << 15; bit != 0; bit >>= 1) {
        s32 t = r | bit;
        if (t * t <= n) {
            r = t;
        }
    }
    return r;
}

/* ---- Kong unlocks ----------------------------------------------------- */
/* The player count follows the unlocked Kongs (capped by controllers), so a run with N virtual
 * pads needs N Kongs. Unlocked here on the throwaway save the runner builds - never the user's -
 * at file start, which runs before the first map decides the player count
 * (sound_options_patches.c func_global_asm_807144B8). Order matches the game's own unlock order
 * so a 2-player run is DK + Diddy, as on a real save. */
RECOMP_CALLBACK("*", "recomp_on_file_start") void ss_autotest_unlock_kongs(void) {
    s32 n;
    if (!recomp_autotest_active()) {
        return;
    }
    n = recomp_autotest_players();
    if (n >= 2) setFlag(FLAG_KONG_DIDDY, 1, FLAG_TYPE_PERMANENT);
    if (n >= 3) setFlag(FLAG_KONG_LANKY, 1, FLAG_TYPE_PERMANENT);
    if (n >= 4) setFlag(FLAG_KONG_TINY, 1, FLAG_TYPE_PERMANENT);
    at_prefix(-1);
    recomp_printf(" what=note unlocked_for=%d\n", (int)n);
}

/* ---- BOOT ------------------------------------------------------------- */
/* From power-on to save file 1. Returns 1 once game_mode is Adventure.
 *
 * The path, traced in the decomp (2026-12-13) and confirmed by the first runs:
 * - Logo (mode 0): accepts nothing. It moves to the DK Rap by itself.
 * - DK Rap (2): Start after 10 ticks goes to the attract demo, not to the menu.
 * - Attract demo (3): Start after 90 ticks goes to the main menu (map 0x50, mode 5). The per-mode
 *   button masks (80712BD4) let only Start through in modes 1-3.
 * - Main menu: A on the title, A on the carousel (cursor 0 = Game Selection on a fresh boot), A
 *   on file select (current_file_selection is forced to 0, file 1), A on the confirmation, which
 *   calls 807144B8(0). That function sets game_mode = 6 before the load, so stopping the presses
 *   at mode 6 leaves no stray A for gameplay.
 * - Presses are edge-detected, so each tap is released for 37 of every 40 ticks. A map change or
 *   a cutscene lock zeroes everything but Start (code_F600.c:233-239), which is why the taps
 *   repeat rather than fire once. */
static s32 at_boot_step(u32 f) {
    at_pads_neutral();
    if (game_mode == GAME_MODE_ADVENTURE) {
        return 1;
    }
    switch (game_mode) {
        case GAME_MODE_NINTENDO_LOGO:
        case GAME_MODE_OPENING_CUTSCENE:
        case GAME_MODE_DK_RAP:
        case GAME_MODE_DK_TV:
            /* Start skips each of these to the title. */
            at_pad(0, at_tap(f, 40, 3, START_BUTTON), 0, 0);
            break;
        case GAME_MODE_MAIN_MENU:
            /* Default selections lead to Game Selection and then file 1; A confirms each. */
            at_pad(0, at_tap(f, 40, 3, A_BUTTON), 0, 0);
            break;
        default:
            break;
    }
    if ((f % 120) == 0) {
        at_prefix(-1);
        recomp_printf(" what=note boot_mode=%d boot_frame=%d cut=%d\n", (int)game_mode, (int)f,
                      (int)is_cutscene_active);
    }
    return 0;
}

/* ---- scenario: coop_smoke --------------------------------------------- */
/* The harness's own proof of life and the base every other scenario stands on:
 *   1. the game made exactly as many players as there are controllers;
 *   2. each one has an Actor, no two share one, and no two are the same Kong;
 *   3. each player's pad moves that player's Kong and nobody else's.
 *
 * Check 3, measured 2026-12-13:
 * - It tries four stick directions in turn, so a wall is not read as a dead pad. In the first
 *   2P run, player 2's "up" and "right" moved only 32 and 15 units (walls), and "down" 148.
 * - It stops pushing the moment the Kong has covered SMOKE_MIN_MOVE. In 1P, the DK Isles arrival
 *   point is right at the Training Grounds exit: a fixed 45-frame push walked DK into it, and
 *   every reload re-ran the same push, bouncing 34 <-> 176 until TIMEOUT.
 * - A map change during the push still proves the pad drove that Kong (into a loading zone), so
 *   it passes the move check; the drift check is skipped, since the other Kongs were reloaded.
 * "Nobody else's" allows a little drift (a Kong standing on a slope slides). */
#define SMOKE_SETTLE 20          /* neutral frames before each measurement */
#define SMOKE_PUSH 45            /* most frames of full stick per direction */
#define SMOKE_MIN_MOVE 40        /* units the pushed Kong must cover */
#define SMOKE_MAX_DRIFT 25       /* units any other Kong may drift meanwhile */

static s32 s_smoke_player;
static s32 s_smoke_dir;
static s32 s_smoke_step;         /* 0 settle, 1 push, 2 measure */
static u32 s_smoke_t;
static s32 s_smoke_map;          /* map the measurement started on */
static f32 s_smoke_x[AT_MAX_PADS];
static f32 s_smoke_z[AT_MAX_PADS];

static s32 sc_coop_smoke(u32 f) {
    static const s32 dir_x[4] = { 0, 100, 0, -100 };
    static const s32 dir_y[4] = { 100, 0, -100, 0 };
    s32 i;

    if (f == 0) {
        s32 j;
        at_check(-1, "player_count", (s32)cc_number_of_players == s_players, cc_number_of_players, s_players);
        for (i = 0; i < s_players; i++) {
            Actor *a = at_player(i);
            at_check(i, "has_actor", a != NULL, (s32)(u32)a, 1);
            for (j = 0; j < i; j++) {
                Actor *b = at_player(j);
                at_check(i, "distinct_actor", a != NULL && a != b, (s32)j, 0);
                at_check(i, "distinct_kong", current_character_index[i] != current_character_index[j],
                         current_character_index[i], current_character_index[j]);
            }
        }
        s_smoke_player = 0;
        s_smoke_dir = 0;
        s_smoke_step = 0;
        s_smoke_t = 0;
        return 0;
    }

    at_pads_neutral();
    if (s_smoke_player >= s_players) {
        return 1;
    }
    /* The pushed Kong reached a loading zone: the pad clearly drove it. */
    if (s_smoke_step == 1 && (s32)current_map != s_smoke_map) {
        at_prefix(s_smoke_player);
        recomp_printf(" what=note dir=%d left_map=%d entered=%d\n", (int)s_smoke_dir, (int)s_smoke_map,
                      (int)current_map);
        at_check(s_smoke_player, "pad_moves_own_kong", 1, SMOKE_MIN_MOVE, SMOKE_MIN_MOVE);
        at_prefix(s_smoke_player);
        recomp_printf(" what=note skipped=pad_moves_only_own_kong why=map_changed\n");
        s_smoke_player++;
        s_smoke_dir = 0;
        s_smoke_step = 0;
        s_smoke_t = 0;
        return 0;
    }
    /* A cutscene or load mid-test would freeze everyone and read as a dead pad: wait it out. */
    if (!at_gameplay_ready(s_players)) {
        s_smoke_step = (s_smoke_step == 1) ? 1 : 0;
        s_smoke_t = 0;
        return 0;
    }

    s_smoke_t++;
    if (s_smoke_step == 0) {
        if (s_smoke_t >= SMOKE_SETTLE) {
            for (i = 0; i < s_players; i++) {
                Actor *a = at_player(i);
                s_smoke_x[i] = a->x_position;
                s_smoke_z[i] = a->z_position;
            }
            s_smoke_map = (s32)current_map;
            s_smoke_step = 1;
            s_smoke_t = 0;
        }
        return 0;
    }
    if (s_smoke_step == 1) {
        Actor *me = at_player(s_smoke_player);
        s32 so_far = at_isqrt(at_planar_dist2(me->x_position, me->z_position,
                                              s_smoke_x[s_smoke_player], s_smoke_z[s_smoke_player]));
        if (so_far >= SMOKE_MIN_MOVE || s_smoke_t >= SMOKE_PUSH) {
            s_smoke_step = 2;    /* released this frame: measure next frame */
            return 0;
        }
        at_pad(s_smoke_player, 0, dir_x[s_smoke_dir], dir_y[s_smoke_dir]);
        return 0;
    }

    /* measure */
    {
        s32 moved = 0;
        s32 worst_drift = 0;
        s32 worst_who = -1;
        for (i = 0; i < s_players; i++) {
            Actor *a = at_player(i);
            s32 d = at_isqrt(at_planar_dist2(a->x_position, a->z_position, s_smoke_x[i], s_smoke_z[i]));
            if (i == s_smoke_player) {
                moved = d;
            } else if (d > worst_drift) {
                worst_drift = d;
                worst_who = i;
            }
        }
        at_prefix(s_smoke_player);
        recomp_printf(" what=note dir=%d moved=%d worst_drift=%d drift_by=%d\n",
                      (int)s_smoke_dir, (int)moved, (int)worst_drift, (int)worst_who);
        if (moved >= SMOKE_MIN_MOVE || s_smoke_dir == 3) {
            at_check(s_smoke_player, "pad_moves_own_kong", moved >= SMOKE_MIN_MOVE, moved, SMOKE_MIN_MOVE);
            at_check(s_smoke_player, "pad_moves_only_own_kong", worst_drift <= SMOKE_MAX_DRIFT,
                     worst_drift, SMOKE_MAX_DRIFT);
            s_smoke_player++;
            s_smoke_dir = 0;
        } else {
            s_smoke_dir++;
        }
        s_smoke_step = 0;
        s_smoke_t = 0;
    }
    return 0;
}

/* ---- scenario: coop_warp ---------------------------------------------- */
/* Shared transitions: one player's loading zone takes everyone, and everyone is put down on the
 * same arrival point (splitscreen_share_arrival_point). Entering a level from DK Isles is listed
 * as working (ARCHITECTURE.md status table), so this is also the harness's calibration for any
 * scenario that changes map. The transition is the game's own (805FF378), exactly what a loading
 * zone calls, rather than walking: walking to the Japes entrance depends on the save's spawn. */
#define WARP_ARRIVE_LIMIT 1800   /* ticks (~60 s) to arrive and settle */
#define WARP_STACK_RADIUS 120    /* units: everyone lands on player 1's arrival point */

static s32 s_warp_step;
static u32 s_warp_t;
static u32 s_warp_streak;
static u32 s_warp_sub;

static s32 sc_coop_warp(u32 f) {
    s32 i;
    if (f == 0) {
        s_warp_step = 0;
        s_warp_t = 0;
        s_warp_streak = 0;
        s_warp_sub = 0;
    }
    at_pads_neutral();
    switch (s_warp_step) {
        case 0:
            at_prefix(-1);
            recomp_printf(" what=note warp_from=%d warp_to=%d exit=0\n", (int)current_map, (int)MAP_JAPES);
            func_global_asm_805FF378(MAP_JAPES, 0);
            s_warp_step = 1;
            return 0;
        case 1:
            s_warp_t++;
            if (current_map == MAP_JAPES && at_gameplay_ready(s_players)) {
                if (++s_warp_streak >= 60) {
                    Actor *lead = at_player(0);
                    at_check(-1, "warp_arrived", 1, current_map, MAP_JAPES);
                    at_check(-1, "warp_player_count", (s32)cc_number_of_players == s_players,
                             cc_number_of_players, s_players);
                    for (i = 1; i < s_players; i++) {
                        Actor *a = at_player(i);
                        s32 d = at_isqrt(at_planar_dist2(a->x_position, a->z_position,
                                                         lead->x_position, lead->z_position));
                        at_check(i, "warp_arrived_with_player1", d <= WARP_STACK_RADIUS, d, WARP_STACK_RADIUS);
                    }
                    s_warp_step = 2;
                }
            } else {
                s_warp_streak = 0;
            }
            if (s_warp_t > WARP_ARRIVE_LIMIT) {
                at_check(-1, "warp_arrived", 0, current_map, MAP_JAPES);
                return 1;
            }
            return 0;
        default:
            /* The per-pad checks again, on the new map. */
            return sc_coop_smoke(s_warp_sub++);
    }
}

/* ---- scenario: coop_arrival_health ------------------------------------ */
/* Found by the first automated run (2026-12-13, 2P, user's save): player 1's health went 4 -> 3
 * two frames after arriving on DK Isles (t=765 -> t=767) with no input at all; player 2 stayed
 * at 4. The same scenario in 1P stayed at 4. Players arrive stacked on one point in co-op
 * (splitscreen_share_arrival_point), which is the first suspect. Full health is 4 segments per
 * melon in Adventure (8070943C, patches_ui.c). Expected to FAIL until the cause is fixed. */
static s32 sc_coop_arrival_health(u32 f) {
    s32 i;
    for (i = 0; i < s_players; i++) {
        s32 hp = D_global_asm_807FC950[i].health;
        s32 full = (s32)D_global_asm_807FC950[i].melons * 4;
        /* Proof the read means something: a player always has at least one melon. */
        at_check(i, "health_readable", D_global_asm_807FC950[i].melons >= 1, D_global_asm_807FC950[i].melons, 1);
        at_check(i, "full_health_on_arrival", hp == full, hp, full);
    }
    return 1;
}

/* ---- scenario: coop_bananaport ---------------------------------------- */
/* Each player in turn uses a DK Isles bananaport next to the arrival point, and only that player
 * warps. The bananaport for players 2-4 is user-confirmed working (2026-10-26) and the warp is
 * routed to the player on the pad by the fork (us.toml hook at 0x80641578, the 0x49 prop-script
 * opcode), so this is the calibration for every pad-driven fix still awaiting a play-test.
 *
 * What a human does, read from the user's 1P session on 2026-12-18 (map 34, state records, and
 * the input recorder on the first autotest run):
 * - Z on an ACTIVE pad: control state 12 -> 0x52 within ~3 ticks, no crouch in between. The warp
 *   then runs progress 1 -> 2 -> 8 -> 10 -> 14 over ~125 ticks and lands on the paired pad:
 *   (2795,504,2397) -> (3483,504,3150) and back; on Japes (912,284,805) -> (1515,284,1202).
 * - Z on an INACTIVE pad is an ordinary crouch: 12 -> 0x3C -> 0x3D -> 12. The user did exactly
 *   that on the pad nearest the arrival point, type 0x212 at (2780,500,2310), whose partner is up
 *   at y=1200; so did the first run of this scenario. A pad pair has to be activated first.
 * So the scenario lets player 1 try the pads near the arrival point, nearest first, until one
 * warps; an inactive pad is a note, not a failure. Players 2-4 must then warp from that same pad.
 *
 * Each Kong is placed on the pad rather than walked there: the stick is camera-relative and the
 * camera depends on the save. The placement uses the writes the game's own exit placement makes
 * (806C90C4: position, unkA0 = y, unkAC = -10000), after 80672C30 has released the Kong from any
 * pad. It is setup, not the thing under test: "locked_on_pad" proves it before Z is judged.
 *
 * Pads are found at run time: bananaport props are types 0x210-0x214, two per type (AUTOTEST.md,
 * read from the ROM setup files); a pad's partner is the other prop of its type. */
#define BP_TYPE_MIN 0x210
#define BP_TYPE_MAX 0x214
#define BP_WARP_CS 0x52          /* bananaport warp, measured 2026-12-18 */
#define BP_MAX_CAND 6            /* pads tried by player 1 */
#define BP_CAND_RADIUS 700.0f    /* units from player 1's arrival point */
#define BP_DROP 8.0f             /* place the Kong this far above the pad so it lands on it */
#define BP_LOCK_LIMIT 90         /* ticks to land locked on the pad */
#define BP_SETTLE 10             /* ticks locked and idle before the Z press */
#define BP_Z_HOLD 6              /* ticks of Z: a human's tap was ~3 */
#define BP_START_LIMIT 45        /* ticks from the Z press to the warp state (human: 3) */
#define BP_ARRIVE_LIMIT 400      /* ticks for the whole warp (measured ~125) and settling */
#define BP_ARRIVE_RADIUS 60      /* units from the destination pad */
#define BP_MAX_DRIFT 25          /* units any other Kong may move meanwhile */
#define BP_WALK_OFF 30           /* ticks of full stick to leave the arrival pad */
#define BP_UNLOCK_LIMIT 120      /* ticks to be off the pad */

extern Prop *D_global_asm_807F6000;
extern s32 D_global_asm_80747D70;
extern void func_global_asm_80672C30(Actor *arg0);

static s32 s_bp_step;            /* 0 place, 1 wait for lock, 2 settle, 3 Z, 4 wait for warp end, 5 walk off */
static s32 s_bp_stay;            /* 0 walk off the arrival pad; 1 stay on it (_stacked); 2 everyone
                                  * shares the source pad (_shared) */
static s32 s_bp_player;
static u32 s_bp_t;
static s32 s_bp_ready;           /* ticks of ready gameplay after the warp */
static s32 s_bp_other_warped;    /* 1 + a player other than the one tested who entered BP_WARP_CS */
static s32 s_bp_cand[BP_MAX_CAND];
static s32 s_bp_ncand;
static s32 s_bp_ci;              /* candidate being tried */
static s32 s_bp_active;          /* 1 once player 1 has warped from s_bp_cand[s_bp_ci] */
static f32 s_bp_src[3];
static f32 s_bp_dst[3];
static f32 s_bp_x[AT_MAX_PADS];
static f32 s_bp_z[AT_MAX_PADS];

/* Bananaport pads within BP_CAND_RADIUS of player 1, nearest first. */
static void at_bp_candidates(void) {
    Actor *lead = at_player(0);
    s32 n = D_global_asm_80747D70;
    f32 dist[BP_MAX_CAND];
    s32 i, k;
    s_bp_ncand = 0;
    if (lead == NULL || D_global_asm_807F6000 == NULL) {
        return;
    }
    for (i = 0; i < n; i++) {
        Prop *p = &D_global_asm_807F6000[i];
        f32 d;
        if (p->object_type < BP_TYPE_MIN || p->object_type > BP_TYPE_MAX) {
            continue;
        }
        d = at_planar_dist2(p->x_position, p->z_position, lead->x_position, lead->z_position);
        if (d > BP_CAND_RADIUS * BP_CAND_RADIUS) {
            continue;
        }
        /* insertion into the sorted list, dropping the farthest when full */
        k = s_bp_ncand;
        if (k == BP_MAX_CAND) {
            if (d >= dist[k - 1]) {
                continue;
            }
            k--;
        } else {
            s_bp_ncand++;
        }
        while (k > 0 && dist[k - 1] > d) {
            dist[k] = dist[k - 1];
            s_bp_cand[k] = s_bp_cand[k - 1];
            k--;
        }
        dist[k] = d;
        s_bp_cand[k] = i;
    }
}

/* Make candidate ci the source pad and its partner the destination. 0 if it has no partner. */
static s32 at_bp_select(s32 ci) {
    s32 n = D_global_asm_80747D70;
    Prop *b = &D_global_asm_807F6000[s_bp_cand[ci]];
    s32 j;
    for (j = 0; j < n; j++) {
        Prop *p = &D_global_asm_807F6000[j];
        if (j == s_bp_cand[ci] || p->object_type != b->object_type) {
            continue;
        }
        s_bp_src[0] = b->x_position; s_bp_src[1] = b->y_position; s_bp_src[2] = b->z_position;
        s_bp_dst[0] = p->x_position; s_bp_dst[1] = p->y_position; s_bp_dst[2] = p->z_position;
        at_prefix(-1);
        recomp_printf(" what=note try_pad=%d pad_type=%d src_index=%d src=%d,%d,%d dst_index=%d dst=%d,%d,%d\n",
                      (int)ci, (int)b->object_type, (int)s_bp_cand[ci], (int)b->x_position,
                      (int)b->y_position, (int)b->z_position, (int)j, (int)p->x_position,
                      (int)p->y_position, (int)p->z_position);
        return 1;
    }
    return 0;
}

static void at_place(Actor *a, f32 x, f32 y, f32 z) {
    if (a->locked_to_pad) {
        func_global_asm_80672C30(a);
    }
    a->x_position = x;
    a->y_position = y;
    a->z_position = z;
    a->unkA0 = y;
    a->unkAC = -10000.0f;
}

static s32 sc_coop_bananaport_body(u32 f);

/* How many other Kongs are locked to the pad `me` is locked to. */
static s32 at_bp_sharers(Actor *me) {
    s32 i, n = 0;
    for (i = 0; i < s_players; i++) {
        Actor *a = at_player(i);
        if (a != NULL && a != me && a->locked_to_pad && a->unk10C == me->unk10C) {
            n++;
        }
    }
    return n;
}

static s32 sc_coop_bananaport(u32 f) {
    if (f == 0) {
        s_bp_stay = 0;
    }
    return sc_coop_bananaport_body(f);
}

static void at_bp_next(void) {
    s_bp_player++;
    s_bp_step = 0;
    s_bp_t = 0;
}

/* Player 1's warp did not start: move on to the next pad, or give up. Returns 1 when out of pads. */
static s32 at_bp_next_candidate(void) {
    at_prefix(0);
    recomp_printf(" what=note pad_inactive=%d cs=%d\n", (int)s_bp_ci, (int)at_player(0)->control_state);
    while (++s_bp_ci < s_bp_ncand) {
        if (at_bp_select(s_bp_ci)) {
            s_bp_step = 0;
            s_bp_t = 0;
            return 0;
        }
    }
    at_check(-1, "found_active_bananaport", 0, s_bp_ncand, 1);
    return 1;
}

static s32 sc_coop_bananaport_body(u32 f) {
    s32 i;
    Actor *me;

    if (f == 0) {
        at_check(-1, "on_dk_isles", current_map == MAP_DK_ISLES_OVERWORLD, current_map, MAP_DK_ISLES_OVERWORLD);
        at_bp_candidates();
        at_check(-1, "bananaports_near_arrival", s_bp_ncand > 0, s_bp_ncand, 1);
        s_bp_ci = 0;
        s_bp_active = 0;
        while (s_bp_ci < s_bp_ncand && !at_bp_select(s_bp_ci)) {
            s_bp_ci++;
        }
        if (s_bp_ci >= s_bp_ncand) {
            return 1;
        }
        s_bp_player = 0;
        s_bp_step = 0;
        s_bp_t = 0;
        return 0;
    }
    at_pads_neutral();
    if (s_bp_player >= s_players) {
        return 1;
    }
    me = at_player(s_bp_player);
    if (me == NULL) {
        at_check(s_bp_player, "has_actor", 0, 0, 1);
        at_bp_next();
        return 0;
    }
    /* Anyone else entering the warp while this player is tested is a routing bug. */
    for (i = 0; i < s_players; i++) {
        Actor *a = at_player(i);
        if (i != s_bp_player && a != NULL && a->control_state == BP_WARP_CS) {
            s_bp_other_warped = i + 1;
        }
    }
    s_bp_t++;
    switch (s_bp_step) {
        case 0:
            if (!at_gameplay_ready(s_players)) {
                s_bp_t = 0;
                return 0;
            }
            at_place(me, s_bp_src[0], s_bp_src[1] + BP_DROP, s_bp_src[2]);
            if (s_bp_stay == 2 && s_bp_player > 0) {
                /* _shared: every other Kong onto the same pad, player 1 included */
                for (i = 0; i < s_players; i++) {
                    Actor *a = at_player(i);
                    if (i != s_bp_player && a != NULL) {
                        at_place(a, s_bp_src[0], s_bp_src[1] + BP_DROP, s_bp_src[2]);
                    }
                }
            }
            for (i = 0; i < s_players; i++) {
                Actor *a = at_player(i);
                s_bp_x[i] = (a != NULL) ? a->x_position : 0.0f;
                s_bp_z[i] = (a != NULL) ? a->z_position : 0.0f;
            }
            s_bp_other_warped = 0;
            s_bp_step = 1;
            s_bp_t = 0;
            return 0;
        case 1:
            if (me->locked_to_pad && at_gameplay_ready(s_players) &&
                    (s_bp_stay != 2 || s_bp_player == 0 || at_bp_sharers(me) == s_players - 1)) {
                at_check(s_bp_player, "locked_on_pad", 1, me->unk10C, 1);
                if (s_bp_stay == 2 && s_bp_player > 0) {
                    /* Proof the case under test was set up: the others really are locked to
                     * this player's pad at the moment Z is judged. */
                    at_check(s_bp_player, "pad_shared", 1, at_bp_sharers(me), s_players - 1);
                }
                s_bp_step = 2;
                s_bp_t = 0;
            } else if (s_bp_t > BP_LOCK_LIMIT) {
                if (me->locked_to_pad) {
                    at_check(s_bp_player, "pad_shared", 0, at_bp_sharers(me), s_players - 1);
                } else {
                    at_check(s_bp_player, "locked_on_pad", 0, (s32)me->control_state, 1);
                }
                at_bp_next();
            }
            return 0;
        case 2:
            if (s_bp_t >= BP_SETTLE && me->control_state == 0x0C) {
                s_bp_step = 3;
                s_bp_t = 0;
            }
            return 0;
        case 3:
            if (s_bp_t <= BP_Z_HOLD) {
                at_pad(s_bp_player, Z_TRIG, 0, 0);
            }
            if (me->control_state == BP_WARP_CS) {
                at_check(s_bp_player, "warp_started", 1, (s32)s_bp_t, BP_START_LIMIT);
                s_bp_active = 1;
                s_bp_step = 4;
                s_bp_t = 0;
                s_bp_ready = 0;
            } else if (s_bp_t > BP_START_LIMIT) {
                if (!s_bp_active) {
                    return at_bp_next_candidate();
                }
                at_check(s_bp_player, "warp_started", 0, (s32)me->control_state, BP_WARP_CS);
                at_bp_next();
            }
            return 0;
        default:
            if (me->control_state != BP_WARP_CS && at_gameplay_ready(s_players)) {
                s_bp_ready++;
            } else {
                s_bp_ready = 0;
            }
            if (s_bp_ready >= BP_SETTLE || s_bp_t > BP_ARRIVE_LIMIT) {
                s32 d = at_isqrt(at_planar_dist2(me->x_position, me->z_position, s_bp_dst[0], s_bp_dst[2]));
                s32 worst = 0, who = -1;
                at_check(s_bp_player, "warp_arrived_at_partner", d <= BP_ARRIVE_RADIUS, d, BP_ARRIVE_RADIUS);
                for (i = 0; i < s_players; i++) {
                    Actor *a = at_player(i);
                    s32 dd;
                    if (i == s_bp_player || a == NULL) {
                        continue;
                    }
                    dd = at_isqrt(at_planar_dist2(a->x_position, a->z_position, s_bp_x[i], s_bp_z[i]));
                    if (dd > worst) {
                        worst = dd;
                        who = i;
                    }
                }
                at_prefix(s_bp_player);
                recomp_printf(" what=note warp_ticks=%d worst_other_drift=%d by=%d\n", (int)s_bp_t,
                              (int)worst, (int)who);
                at_check(s_bp_player, "only_this_player_warped", s_bp_other_warped == 0 && worst <= BP_MAX_DRIFT,
                         s_bp_other_warped ? s_bp_other_warped - 1 : worst, BP_MAX_DRIFT);
                if (s_bp_stay || s_bp_player + 1 >= s_players) {
                    at_bp_next();
                } else {
                    s_bp_step = 5;
                    s_bp_t = 0;
                }
            }
            return 0;
        case 5:
            /* Leave the arrival pad, as a player normally does: any direction will do, the pad is
             * small. Done once the Kong is no longer locked to it. */
            if (s_bp_t <= BP_WALK_OFF) {
                at_pad(s_bp_player, 0, 0, 100);
            } else if (!me->locked_to_pad && at_gameplay_ready(s_players)) {
                at_prefix(s_bp_player);
                recomp_printf(" what=note left_arrival_pad=1 dist=%d\n",
                              (int)at_isqrt(at_planar_dist2(me->x_position, me->z_position, s_bp_dst[0], s_bp_dst[2])));
                at_bp_next();
            } else if (s_bp_t > BP_UNLOCK_LIMIT) {
                at_check(s_bp_player, "left_arrival_pad", 0, (s32)me->locked_to_pad, 0);
                at_bp_next();
            }
            return 0;
    }
}

static s32 sc_coop_bananaport_stacked(u32 f) {
    if (f == 0) {
        s_bp_stay = 1;
    }
    return sc_coop_bananaport_body(f);
}

/* Every Kong stands on the source pad and one that is not player 1 presses Z. The pad's warp is
 * a message to one actor per frame, and with equal claims the routing hook picks the lowest
 * index, so before 2026-12-18 player 2 crouching beside player 1 could not warp. */
static s32 sc_coop_bananaport_shared(u32 f) {
    if (f == 0) {
        s_bp_stay = 2;
    }
    return sc_coop_bananaport_body(f);
}

/* ---- scenario: coop_scoff_feed ---------------------------------------- */
/* Troff 'n' Scoff (map 42). Standing on the pad in front of Scoff feeds him the coloured bananas
 * the standing Kong holds for the level; enough of them, summed over the Kongs, opens the boss
 * door. User, 2026-11-01: the pad works in single player and did nothing in 3P; after the first
 * fix (the 8064F358 patch in patches_ui.c) "it still only works for player 1".
 *
 * Measured signature of a feed (func_global_asm_806BE09C, code_C2A90.c:93-200): every 4 ticks one
 * banana moves from record0.character_progress[kong].coloured_bananas[lvl] to
 * .coloured_bananas_fed_to_tns[lvl], with Scoff in control state 0x12. The door opens when the
 * five Kongs' fed counts reach D_global_asm_807446C0[lvl], so the scenario feeds only a few, and
 * refuses to run if they could open it (that would start a cutscene and use up the save's door).
 *
 * Setup, not under test, on the throwaway save only:
 * - The route is the player's: Isles -> Japes (805FF378) -> Troff 'n' Scoff (805FF9AC, the
 *   portal's own call, which records Japes as the parent map), because the level the bananas count for comes from where
 *   you came from (getLevelIndex(D_global_asm_8076A0AB)).
 * - The fixture save has already fed Japes's 60 (measured 2026-12-18: fed_sum=60, door_needs=60),
 *   so Scoff was gone. While still in Japes, before his map loads, every Kong's Japes fed count
 *   and the session total D_global_asm_807FC930[0] are zeroed.
 * - Each Kong in play is given SCOFF_GIVE bananas for the level, since the save need not hold any.
 * - The Kong is placed on the pad (prop id 0, found through the game's id -> index hash
 *   func_global_asm_80659470), as in coop_bananaport. The other players stay where they arrived,
 *   which is just below the pad - as in a real session.
 * Player 1 is tested first and is the calibration: it is known to work in single player. */
#define SCOFF_PAD_ID 0
#define SCOFF_GIVE 3              /* bananas per Kong: a whole feed is 12 ticks */
#define SCOFF_ARRIVE_LIMIT 1800   /* ticks for each map change and settle */
#define SCOFF_LOCK_LIMIT 90       /* ticks to land locked on the pad */
#define SCOFF_START_LIMIT 300     /* ticks from locking on the pad to the first banana fed */
#define SCOFF_QUIET 150           /* ticks without any count changing: Scoff has finished */
#define SCOFF_DONE_LIMIT 900      /* ticks for the whole feed */

extern u16 D_global_asm_807446C0[];
/* Bananas fed this session per level: summed from the save at file load (8060DC3C), +1 as each
 * flying banana reaches Scoff (8071D0F0). Scoff's spawn compares it with the requirement
 * (805FF0C8) and leaves if the door is already paid for. */
extern u16 D_global_asm_807FC930[];
extern u8 D_global_asm_8076A0AB;
extern u8 getLevelIndex(u8 map, u8 arg1);
extern s32 func_global_asm_80659470(s32 id);
/* Loaded actors, layout-identical to GlobalASMStruct53 (variables.h, not included here), as in
 * splitscreen_main.c. */
typedef struct { Actor *unk0; s32 unk4; } AtActorListEntry;
extern AtActorListEntry D_global_asm_807FB930[];
extern u16 D_global_asm_807FBB34;
#define SCOFF_CROWD_OFFSET 70.0f /* units beside Scoff (x) for the _crowd variant's bystanders */
/* The portal's own transition. getLevelIndex resolves map 42 (level 13, "shared") through the
 * parent-map snapshot that 805FF9AC records with flag 2 (805FF800 looks for it). Plain 805FF378
 * records none, and nor does 805FF628 (its 805FFEF8 frees a record): both runs read level 13.
 * The Japes portal is prop-script execution 0x86 (code_42630.c:1385):
 * 805FF9AC(0x2A, 0, args[0], 2), args[0] being the exit to return to - not needed here. */
extern void func_global_asm_805FF9AC(Maps map, s32 exit, s32 return_exit, s16 flags);

static s32 s_tns_step;
static u32 s_tns_t;
static u32 s_tns_streak;
static s32 s_tns_player;
static s32 s_tns_lvl;
static s32 s_tns_started;
static u32 s_tns_quiet;
static f32 s_tns_pad[3];
static f32 s_tns_home[3];        /* where the tested player stood before the pad */
static u16 s_tns_cb[6];          /* per Kong, at the start of this player's turn */
static u16 s_tns_fed[6];
static u16 s_tns_last_sum;
static s32 s_tns_crowd;          /* _crowd: the others stand beside Scoff during each turn */
static s32 s_tns_posed;          /* the feeder entered the feeding pose */
static s32 s_tns_other_posed;    /* 1 + another player who newly entered it */
static u8 s_tns_prev_cs[AT_MAX_PADS];
#define SCOFF_POSE_CS 0x6C       /* pad execution 0x19, setAction(71): measured 2026-12-18 */
static f32 s_tns_scoff[3];

static s32 at_tns_kong(s32 player) {
    s32 k = current_character_index[player];
    return (k == 5) ? 4 : k;     /* Krusha feeds Chunky's bananas (Chunky's double, 2026-11-27) */
}

static u16 at_tns_cb(s32 k) {
    return D_global_asm_807FC950[0].character_progress[k].coloured_bananas[s_tns_lvl];
}

static u16 at_tns_fed(s32 k) {
    return D_global_asm_807FC950[0].character_progress[k].coloured_bananas_fed_to_tns[s_tns_lvl];
}

/* Arrive on `map` and stay ready for 60 ticks. 1 arrived, 0 waiting, -1 timed out. */
static s32 at_tns_arrive(s32 map) {
    s_tns_t++;
    if ((s32)current_map == map && at_gameplay_ready(s_players)) {
        if (++s_tns_streak >= 60) {
            return 1;
        }
    } else {
        s_tns_streak = 0;
    }
    if (s_tns_t > SCOFF_ARRIVE_LIMIT) {
        at_check(-1, "arrived", 0, current_map, map);
        return -1;
    }
    return 0;
}

static s32 sc_coop_scoff_feed_body(u32 f);

static s32 sc_coop_scoff_feed(u32 f) {
    if (f == 0) {
        s_tns_crowd = 0;
    }
    return sc_coop_scoff_feed_body(f);
}

/* The hippo hook (us.toml, 806BE09C entry) makes the player NEAREST Scoff "player 1" for his
 * tick, and the feed amount and the Kong credited both come from that player. In coop_scoff_feed
 * the waiting players stand just below the pad, about as far from Scoff as the Kong on it; here
 * they stand beside him, as players walking around his room would. */
static s32 sc_coop_scoff_feed_crowd(u32 f) {
    if (f == 0) {
        s_tns_crowd = 1;
    }
    return sc_coop_scoff_feed_body(f);
}

static s32 sc_coop_scoff_feed_body(u32 f) {
    s32 i, r;
    Actor *me;
    if (f == 0) {
        s_tns_step = 0;
        s_tns_t = 0;
        s_tns_streak = 0;
    }
    at_pads_neutral();
    switch (s_tns_step) {
        case 0:
            at_check(-1, "on_dk_isles", current_map == MAP_DK_ISLES_OVERWORLD, current_map, MAP_DK_ISLES_OVERWORLD);
            func_global_asm_805FF378(MAP_JAPES, 0);
            s_tns_step = 1;
            s_tns_t = 0;
            s_tns_streak = 0;
            return 0;
        case 1:
            r = at_tns_arrive(MAP_JAPES);
            if (r < 0) {
                return 1;
            }
            if (r > 0) {
                s32 k, lvl = getLevelIndex(D_global_asm_8076A0AB, 0), sum = 0;
                for (k = 0; k < 6; k++) {
                    sum += D_global_asm_807FC950[0].character_progress[k].coloured_bananas_fed_to_tns[lvl];
                    D_global_asm_807FC950[0].character_progress[k].coloured_bananas_fed_to_tns[lvl] = 0;
                }
                at_prefix(-1);
                recomp_printf(" what=note reset_fed_level=%d fed_was=%d session_was=%d\n", (int)lvl, (int)sum,
                              (int)D_global_asm_807FC930[lvl]);
                D_global_asm_807FC930[lvl] = 0;
                func_global_asm_805FF9AC(MAP_TROFF_N_SCOFF, 0, 0, 2);
                s_tns_step = 2;
                s_tns_t = 0;
                s_tns_streak = 0;
            }
            return 0;
        case 2: {
            s32 idx, k, sum = 0, need;
            r = at_tns_arrive(MAP_TROFF_N_SCOFF);
            if (r < 0) {
                return 1;
            }
            if (r == 0) {
                return 0;
            }
            at_check(-1, "arrived", 1, current_map, MAP_TROFF_N_SCOFF);
            s_tns_lvl = getLevelIndex(D_global_asm_8076A0AB, 0);
            need = D_global_asm_807446C0[s_tns_lvl];
            for (k = 0; k < 5; k++) {
                sum += at_tns_fed(k);
            }
            at_prefix(-1);
            recomp_printf(" what=note level=%d fed_sum=%d door_needs=%d\n", (int)s_tns_lvl, (int)sum, (int)need);
            /* Japes is level index 0; anything else means the route did not set the level. */
            at_check(-1, "level_is_japes", s_tns_lvl == 0, s_tns_lvl, 0);
            at_check(-1, "door_stays_shut", sum + s_players * SCOFF_GIVE < need, sum + s_players * SCOFF_GIVE, need);
            idx = func_global_asm_80659470(SCOFF_PAD_ID);
            at_check(-1, "pad_found", idx >= 0, idx, 0);
            if (s_failed) {
                return 1;
            }
            s_tns_pad[0] = D_global_asm_807F6000[idx].x_position;
            s_tns_pad[1] = D_global_asm_807F6000[idx].y_position;
            s_tns_pad[2] = D_global_asm_807F6000[idx].z_position;
            at_prefix(-1);
            recomp_printf(" what=note pad_index=%d pad=%d,%d,%d\n", (int)idx, (int)s_tns_pad[0],
                          (int)s_tns_pad[1], (int)s_tns_pad[2]);
            {
                Actor *scoff = NULL;
                u16 ai;
                for (ai = 0; ai < D_global_asm_807FBB34; ai++) {
                    Actor *a = D_global_asm_807FB930[ai].unk0;
                    if (a != NULL && a->unk58 == ACTOR_SCOFF) {
                        scoff = a;
                        break;
                    }
                }
                at_check(-1, "scoff_found", scoff != NULL, (s32)D_global_asm_807FBB34, 1);
                if (scoff == NULL) {
                    return 1;
                }
                s_tns_scoff[0] = scoff->x_position;
                s_tns_scoff[1] = scoff->y_position;
                s_tns_scoff[2] = scoff->z_position;
                at_prefix(-1);
                recomp_printf(" what=note scoff=%d,%d,%d pad_to_scoff=%d\n", (int)s_tns_scoff[0],
                              (int)s_tns_scoff[1], (int)s_tns_scoff[2],
                              (int)at_isqrt(at_planar_dist2(s_tns_pad[0], s_tns_pad[2], s_tns_scoff[0], s_tns_scoff[2])));
            }
            for (i = 0; i < s_players; i++) {
                k = at_tns_kong(i);
                D_global_asm_807FC950[0].character_progress[k].coloured_bananas[s_tns_lvl] = SCOFF_GIVE;
                at_prefix(i);
                recomp_printf(" what=note kong=%d given=%d fed_before=%d\n", (int)k, SCOFF_GIVE, (int)at_tns_fed(k));
            }
            s_tns_player = 0;
            s_tns_step = 3;
            s_tns_t = 0;
            return 0;
        }
    }

    if (s_tns_player >= s_players) {
        return 1;
    }
    me = at_player(s_tns_player);
    if (me == NULL) {
        at_check(s_tns_player, "has_actor", 0, 0, 1);
        s_tns_player++;
        s_tns_step = 3;
        return 0;
    }
    s_tns_t++;
    switch (s_tns_step) {
        case 3:
            if (!at_gameplay_ready(s_players)) {
                s_tns_t = 0;
                return 0;
            }
            for (i = 0; i < 6; i++) {
                s_tns_cb[i] = at_tns_cb(i);
                s_tns_fed[i] = at_tns_fed(i);
            }
            s_tns_home[0] = me->x_position;
            s_tns_home[1] = me->y_position;
            s_tns_home[2] = me->z_position;
            if (s_tns_crowd) {
                s32 side = 0;
                for (i = 0; i < s_players; i++) {
                    Actor *a = at_player(i);
                    if (i == s_tns_player || a == NULL) {
                        continue;
                    }
                    at_place(a, s_tns_scoff[0] + ((side & 1) ? -SCOFF_CROWD_OFFSET : SCOFF_CROWD_OFFSET),
                             s_tns_scoff[1] + BP_DROP, s_tns_scoff[2] + (f32)(side / 2) * 40.0f);
                    side++;
                }
            }
            at_place(me, s_tns_pad[0], s_tns_pad[1] + BP_DROP, s_tns_pad[2]);
            s_tns_step = 4;
            s_tns_t = 0;
            return 0;
        case 4:
            if (me->locked_to_pad && me->unk10C == SCOFF_PAD_ID && at_gameplay_ready(s_players)) {
                at_check(s_tns_player, "locked_on_pad", 1, me->unk10C, SCOFF_PAD_ID);
                for (i = 0; i < s_players; i++) {
                    Actor *a = at_player(i);
                    if (a != NULL) {
                        at_prefix(i);
                        recomp_printf(" what=note dist_to_scoff=%d on_pad=%d\n",
                                      (int)at_isqrt(at_planar_dist2(a->x_position, a->z_position, s_tns_scoff[0], s_tns_scoff[2])),
                                      (int)(a->locked_to_pad && a->unk10C == SCOFF_PAD_ID));
                    }
                }
                s_tns_step = 5;
                s_tns_t = 0;
                s_tns_started = 0;
                s_tns_posed = 0;
                s_tns_other_posed = 0;
                for (i = 0; i < s_players; i++) {
                    Actor *a = at_player(i);
                    s_tns_prev_cs[i] = (a != NULL) ? a->control_state : 0;
                }
                s_tns_quiet = 0;
                s_tns_last_sum = 0;
            } else if (s_tns_t > SCOFF_LOCK_LIMIT) {
                at_check(s_tns_player, "locked_on_pad", 0, (s32)me->unk10C, SCOFF_PAD_ID);
                s_tns_player++;
                s_tns_step = 3;
            }
            return 0;
        case 5: {
            s32 k = at_tns_kong(s_tns_player);
            u16 sum = 0;
            for (i = 0; i < 6; i++) {
                sum += at_tns_fed(i);
            }
            for (i = 0; i < s_players; i++) {
                Actor *a = at_player(i);
                u8 cs = (a != NULL) ? a->control_state : 0;
                if (cs == SCOFF_POSE_CS && s_tns_prev_cs[i] != SCOFF_POSE_CS) {
                    if (i == s_tns_player) {
                        s_tns_posed = 1;
                    } else {
                        s_tns_other_posed = i + 1;
                    }
                }
                s_tns_prev_cs[i] = cs;
            }
            if (!s_tns_started && at_tns_fed(k) != s_tns_fed[k]) {
                s_tns_started = 1;
                at_check(s_tns_player, "feed_started", 1, (s32)s_tns_t, SCOFF_START_LIMIT);
            }
            if (!s_tns_started && s_tns_t > SCOFF_START_LIMIT) {
                at_check(s_tns_player, "feed_started", 0, (s32)at_tns_cb(k), SCOFF_GIVE); /* a = bananas still held */
                s_tns_step = 6;
                s_tns_t = 0;
                return 0;
            }
            if (s_tns_started) {
                s_tns_quiet = (sum == s_tns_last_sum) ? s_tns_quiet + 1 : 0;
                if (s_tns_quiet >= SCOFF_QUIET || s_tns_t > SCOFF_DONE_LIMIT) {
                    s32 worst = 0, who = -1;
                    s32 ate = at_tns_fed(k) - s_tns_fed[k];
                    at_check(s_tns_player, "ate_own_kongs_bananas", ate == SCOFF_GIVE && at_tns_cb(k) == 0, ate, SCOFF_GIVE);
                    for (i = 0; i < 6; i++) {
                        s32 d;
                        if (i == k) {
                            continue;
                        }
                        d = (at_tns_cb(i) != s_tns_cb[i]) || (at_tns_fed(i) != s_tns_fed[i]);
                        if (d) {
                            worst++;
                            who = i;
                        }
                    }
                    at_check(s_tns_player, "other_kongs_untouched", worst == 0, who, -1);
                    /* The pose is the pad's, so it belongs to the Kong on it: a = 1 posed,
                     * b = 1 + another player who posed instead (0 none). */
                    at_check(s_tns_player, "feeding_pose_on_feeder", s_tns_posed && !s_tns_other_posed,
                             s_tns_posed, s_tns_other_posed);
                    s_tns_step = 6;
                    s_tns_t = 0;
                }
            }
            s_tns_last_sum = sum;
            return 0;
        }
        default:
            /* Off the pad, back where this player stood, so the next player's turn is clean. */
            at_place(me, s_tns_home[0], s_tns_home[1] + BP_DROP, s_tns_home[2]);
            s_tns_player++;
            s_tns_step = 3;
            s_tns_t = 0;
            return 0;
    }
}

/* ---- driver ----------------------------------------------------------- */
/* Limits in game ticks. dk64recomp_every_frame runs once per game logic tick, about 30 a second
 * (code_117880.c's own mode timers are written as seconds * 30), not 60: the first runs measured
 * ~1140 ticks in 42.5 s, startup included. Boot to DK Isles took ~760 ticks. */
#define AT_BOOT_LIMIT 5400       /* ~3 minutes */
#define AT_SETTLE_LIMIT 2700     /* ~90 s: covers the Story-Skip-off intro on an unused file */

static void at_start(void) {
    s32 i;
    s_players = recomp_autotest_players();
    for (i = 0; i < AT_SCENARIO_COUNT; i++) {
        if (recomp_autotest_scenario_is(s_scenarios[i].name)) {
            s_sc = &s_scenarios[i];
            break;
        }
    }
    at_prefix(-1);
    recomp_printf(" what=start scenario=%s players=%d\n", s_sc != NULL ? s_sc->name : "UNKNOWN",
                  (int)s_players);
    if (s_sc == NULL) {
        /* The runner checks the name against this table before launching, so this means the
         * deployed mod is older than the source the runner read. */
        at_check(-1, "scenario_known", 0, 0, 1);
        at_set_phase(AT_PH_DONE, "done");
        recomp_autotest_finish(s_failed);
        return;
    }
    at_set_phase(AT_PH_BOOT, "boot");
}

RECOMP_CALLBACK("*", "dk64recomp_every_frame") void ss_autotest_frame(void) {
    if (s_active < 0) {
        s_active = recomp_autotest_active() ? 1 : 0;
        if (s_active) {
            at_start();
        }
    }
    if (!s_active) {
        return;
    }
    recomp_autotest_tick(s_phase);
    s_phase_frame++;

    switch (s_phase) {
        case AT_PH_BOOT:
            if (at_boot_step(s_phase_frame)) {
                at_set_phase(AT_PH_SETTLE, "settle");
            } else if (s_phase_frame > AT_BOOT_LIMIT) {
                at_check(-1, "boot_reached_adventure", 0, game_mode, GAME_MODE_ADVENTURE);
                at_set_phase(AT_PH_DONE, "done");
            }
            break;
        case AT_PH_SETTLE:
            at_pads_neutral();
            /* 60 consecutive frames of gameplay, so a scenario never starts mid-load. */
            if (at_gameplay_ready(s_players)) {
                if (++s_ready_streak >= 60) {
                    at_set_phase(AT_PH_RUN, s_sc->name);
                }
            } else if (s_phase_frame > AT_SETTLE_LIMIT) {
                at_check(-1, "gameplay_ready", 0, cc_number_of_players, s_players);
                at_set_phase(AT_PH_DONE, "done");
            } else {
                s_ready_streak = 0;
                if ((s_phase_frame % 300) == 0) {
                    at_prefix(-1);
                    recomp_printf(" what=note waiting mode=%d cut=%d pending=%d np=%d\n", (int)game_mode,
                                  (int)is_cutscene_active, (int)(D_global_asm_8076A0B1 & 1),
                                  (int)cc_number_of_players);
                }
            }
            break;
        case AT_PH_RUN:
            if (s_sc->fn(s_phase_frame - 1)) {
                at_set_phase(AT_PH_DONE, "done");
            }
            break;
        case AT_PH_DONE:
            at_pads_neutral();
            if (s_phase_frame == 1) {
                at_prefix(-1);
                recomp_printf(" what=done failed=%d checks=%d\n", (int)s_failed, (int)s_checks);
                /* A run with no checks proved nothing: report it as a failure, never a pass. */
                recomp_autotest_finish(s_checks == 0 ? 1 : s_failed);
            }
            break;
        default:
            break;
    }
    at_pads_commit();
}
