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
static s32 sc_cs_sweep(u32 f);
static s32 sc_cs_sweep_japes(u32 f);
static s32 sc_cs_text_any_player(u32 f);
static s32 sc_boss_lose(u32 f);
static s32 sc_boss_win(u32 f);
static s32 sc_arena_lose(u32 f);
static s32 sc_arena_win(u32 f);
static s32 sc_bonus_lose(u32 f);
static s32 sc_bonus_win(u32 f);
static s32 sc_bonus_retry(u32 f);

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
    { "cs_sweep", sc_cs_sweep, "play every DK Isles map cutscene that is safe out of context: each goes full-screen, runs at single-player speed, ends, and leaves the split as it was" },
    { "cs_sweep_japes", sc_cs_sweep_japes, "cs_sweep on Jungle Japes" },
    { "cs_text_any_player", sc_cs_text_any_player, "a text bubble goes full-screen and any player's B closes it, in gameplay and in a cutscene; a paused player's B does not" },
    { "boss_lose", sc_boss_lose, "Army Dillo (Japes) via Troff 'n' Scoff: everyone in, split, as DK; players die one by one and are knocked out (frozen, tile black) while the rest fight; the last death takes everyone to Troff 'n' Scoff" },
    { "boss_win", sc_boss_win, "boss_lose, but the last player in collects the boss key: everyone leaves together, nobody left frozen" },
    { "arena_lose", sc_arena_lose, "Beaver Brawl battle arena from Japes: everyone in as their own Kong; deaths knock out until the last, whose death takes everyone back to Japes" },
    { "arena_win", sc_arena_win, "arena_lose, but the last player in survives the timer and takes the crown: everyone leaves together" },
    { "bonus_lose", sc_bonus_lose, "Mad Maze Maul (easy) from a Japes barrel: everyone in as their own Kong; falls knock out until the last, whose fall fails the game: the Try Again prompt goes full-screen and the last player's B takes everyone back to Japes" },
    { "bonus_win", sc_bonus_win, "bonus_lose, but the last player in wins the game: everyone leaves together" },
    { "bonus_retry", sc_bonus_retry, "bonus_lose, but the last player answers Try Again with A: the game restarts with everyone back in, nobody knocked out or frozen, split as before" },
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

/* ---- cutscenes -------------------------------------------------------- */
/* User, 2026-12-19: "make sure all the cutscenes work. They should be fullscreen and allow any
 * player to advance the text."
 *
 * Full-screen is the engine's ss_fs_update (patches_ui.c): while a story cutscene runs
 * (is_cutscene_active == 1 and not a Tag Barrel's) or a text bubble is up, character_change_array[0]'s
 * viewport becomes the union of every player's and only that one view is drawn. That is measured
 * here from the game's own data - cc[0].unk270 against the union of the split rects recorded
 * before any cutscene - and cross-checked against the engine's flag (recomp_ss_autotest_state(0)).
 *
 * The bank (filled at map load, code_450.c:1081): D_global_asm_807F5B10[0] is the map's,
 * [1] the global one (GB dance and friends). Layout from patches_interpolation.h CutsceneBank:
 * +0xCC cutscene_count, +0xD0 camera_bank (12-byte entries: point_count, point_array of
 * function indices, length_array of ticks), +0xD4 s16 function_count, +0xD8 function_bank
 * (0x14-byte entries: +1 command, +4/+8/+0xC params). */
RECOMP_IMPORT("*", s32 recomp_ss_autotest_state(s32 what));

typedef struct { s16 point_count; s16 unk2; s16 *point_array; s16 *length_array; } AtCamBank;
typedef struct { u8 unk0; u8 command; u8 unk2; u8 unk3; s32 params[3]; u8 pad10[4]; } AtFuncBank;
typedef struct {
    u8 pad0[0xCC];
    s16 cutscene_count;
    u8 padCE[2];
    AtCamBank *camera_bank;
    s16 function_count;
    u8 padD6[2];
    AtFuncBank *function_bank;
    f32 unkDC;
} AtCsBank;
extern AtCsBank D_global_asm_807F5B10[2];
extern u16 D_global_asm_807F5CF4;        /* running cutscene's flags; 0x40 = waiting for text */
extern s16 D_global_asm_807476F4;        /* running cutscene's index (after jumps) */
extern u16 D_global_asm_807F5CF0;        /* running cutscene's current point */
extern Actor *D_global_asm_807F5D10;     /* player 1's camera */
extern s32 playCutscene(Actor *focus, s16 index, u8 flags);
extern void func_global_asm_8061D4E4(Actor *camera);   /* ends the running cutscene */
extern Actor *getSpawnerTiedActor(s16 spawn_trigger, u16 arg1);
extern void loadText(Actor *speaker, u16 fileIndex, u8 textIndex);

#define AT_FS_ACTIVE 0                   /* recomp_ss_autotest_state selectors */
#define AT_KO_MASK 1

/* The split as it stood before any cutscene: each player's rect, and their union. */
static s16 s_vp[AT_MAX_PADS][4];
static s16 s_vp_union[4];

static void at_vp_record(void) {
    s32 i, k;
    for (i = 0; i < AT_MAX_PADS; i++) {
        for (k = 0; k < 4; k++) {
            s_vp[i][k] = (i < (s32)cc_number_of_players) ? character_change_array[i].unk270[k] : 0;
        }
    }
    for (k = 0; k < 4; k++) {
        s_vp_union[k] = s_vp[0][k];
    }
    for (i = 1; i < (s32)cc_number_of_players && i < AT_MAX_PADS; i++) {
        if (s_vp[i][0] < s_vp_union[0]) s_vp_union[0] = s_vp[i][0];
        if (s_vp[i][1] < s_vp_union[1]) s_vp_union[1] = s_vp[i][1];
        if (s_vp[i][2] > s_vp_union[2]) s_vp_union[2] = s_vp[i][2];
        if (s_vp[i][3] > s_vp_union[3]) s_vp_union[3] = s_vp[i][3];
    }
    at_prefix(-1);
    recomp_printf(" what=note vp0=%d,%d,%d,%d union=%d,%d,%d,%d\n", (int)s_vp[0][0], (int)s_vp[0][1],
                  (int)s_vp[0][2], (int)s_vp[0][3], (int)s_vp_union[0], (int)s_vp_union[1],
                  (int)s_vp_union[2], (int)s_vp_union[3]);
}

/* 1 if player 1's viewport is exactly `r`. */
static s32 at_vp0_is(const s16 *r) {
    s32 k;
    for (k = 0; k < 4; k++) {
        if (character_change_array[0].unk270[k] != r[k]) {
            return 0;
        }
    }
    return 1;
}

/* Encodes player 1's current rect as one number for a=, so a failing check says what it was. */
static s32 at_vp0_code(void) {
    return (s32)character_change_array[0].unk270[2] * 1000 + (s32)character_change_array[0].unk270[3];
}

static Actor *at_find_actor(s32 type) {
    u16 i;
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        Actor *a = D_global_asm_807FB930[i].unk0;
        if (a != NULL && a->unk58 == type) {
            return a;
        }
    }
    return NULL;
}

/* Pre-scan of map-bank cutscene n, before playing it out of context.
 *
 * Expected length follows the camera tick (patches_interpolation.c case 1) and 8061D898
 * (code_201B0.c:861): entering point p loads its function index and length; commands 6, 13 and
 * 14 zero the length and fall straight through to the next point; 12 does when its length is 0;
 * 11 ends the cutscene there; any other point holds for max(length, 1) ticks; one more tick
 * finds the end. Measured against a 1P run before it is trusted (cs_sweep 1P is the calibration).
 *
 * Command 13 runs a sub-op (80627F04, code_2C910.c:170; sub-op = params[0] & 0xFF, s0 =
 * params[1] >> 16). Out of context some of these would leave the map, change mode or Kong, move
 * a player, or dereference a spawner-tied actor that is not loaded (no NULL checks there); those
 * cutscenes are skipped and logged with the reason. Sub-op 8 jumps to another cutscene, and text
 * (0x18, 0x39, 0x1E, 0x1D) waits on a bubble: both are played, but not timed. */
#define CS_PLAY 0
#define CS_SKIP_EMPTY 1
#define CS_SKIP_BAD 2
#define CS_SKIP_SUBOP 3
#define CS_SKIP_TIED 4

static s32 s_cs_subop;           /* the sub-op that caused a skip, for the log */
static s32 s_cs_timed;           /* 1 if the expected length can be trusted */

static s32 at_cs_scan(s32 n, s32 *expected) {
    AtCsBank *b = &D_global_asm_807F5B10[0];
    AtCamBank *cb;
    s32 p, ticks = 0;
    s_cs_subop = -1;
    s_cs_timed = 1;
    *expected = 0;
    if (b->camera_bank == NULL || b->function_bank == NULL) {
        return CS_SKIP_BAD;
    }
    cb = &b->camera_bank[n];
    if (cb->point_count <= 0 || cb->point_array == NULL || cb->length_array == NULL) {
        return CS_SKIP_EMPTY;
    }
    for (p = 0; p < cb->point_count; p++) {
        s32 fi = cb->point_array[p];
        s32 len = cb->length_array[p];
        AtFuncBank *fn;
        if (fi < 0 || fi >= b->function_count) {
            s_cs_subop = 0x10000 + fi;    /* logged as subop= : 65536 + the bad index */
            return CS_SKIP_BAD;
        }
        fn = &b->function_bank[fi];
        if (fn->command == 13) {
            s32 sub = fn->params[0] & 0xFF;
            s16 s0 = (s16)(fn->params[1] >> 16);
            s_cs_subop = sub;
            switch (sub) {
                /* map change, game mode, Kong change */
                case 0x22: case 0x29: case 0x43: case 0x3D: case 0x3E: case 0x41: case 0x3F:
                case 0x40: case 0x2B: case 0x36:
                /* moves or poses a player */
                case 0x00: case 0x16: case 0x20: case 0x25: case 0x33: case 0x34:
                    return CS_SKIP_SUBOP;
                case 0x04:
                case 0x13:
                    if (s0 == 0) {
                        return CS_SKIP_SUBOP;
                    }
                    if (getSpawnerTiedActor(s0, 0) == NULL) {
                        return CS_SKIP_TIED;
                    }
                    break;
                case 0x06: case 0x0A: case 0x14: case 0x2A: case 0x28: case 0x37: case 0x38:
                    if (s0 != 0 && getSpawnerTiedActor(s0, 0) == NULL) {
                        return CS_SKIP_TIED;
                    }
                    break;
                case 0x3C:
                    if (getSpawnerTiedActor(1, 0) == NULL) {
                        return CS_SKIP_TIED;
                    }
                    break;
                case 0x08:
                case 0x18: case 0x39: case 0x1E: case 0x1D:
                    s_cs_timed = 0;
                    break;
                default:
                    break;
            }
            s_cs_subop = -1;
            continue;           /* zero ticks */
        }
        if (fn->command == 6 || fn->command == 14) {
            continue;
        }
        if (fn->command == 12 && len == 0) {
            continue;
        }
        if (fn->command == 11) {
            break;
        }
        ticks += (len > 1) ? len : 1;
    }
    *expected = ticks + 1;
    return CS_PLAY;
}

/* ---- scenario: cs_sweep ----------------------------------------------- */
#define CS_FS_SAMPLE 6           /* ticks into a cutscene before judging full-screen */
#define CS_WATCHDOG 1800         /* ticks before a cutscene is ended by force (~60 s) */
#define CS_TEXT_NUDGE 90         /* ticks waiting on text before a player taps B */
#define CS_SETTLE 15             /* ticks of gameplay between cutscenes */
#define CS_SPEED_TOL_PCT 15      /* measured length within this many % of expected ... */
#define CS_SPEED_TOL_TICKS 6     /* ... or this many ticks */
#define CS_MAX_LEFT_MAP 4

static s32 s_cs_step;            /* 0 arrive, 1 settle, 2 start next, 3 running, 4 after */
static s32 s_cs_map;
static s32 s_cs_n;               /* cutscene being played */
static s32 s_cs_count;
static s32 s_cs_expected;
static u32 s_cs_t;
static u32 s_cs_wait_text;
static s32 s_cs_nudger;
static s32 s_cs_fs_seen;
static s32 s_cs_forced;
static s32 s_cs_played, s_cs_skipped, s_cs_timed_ok, s_cs_timed_n, s_cs_left_map, s_cs_fs_ok;
static s32 s_cs_ratio_sum;       /* sum of measured*100/expected over timed cutscenes */

static s32 sc_cs_sweep_body(u32 f, s32 map) {
    s32 i;
    at_pads_neutral();
    if (f == 0) {
        s_cs_step = ((s32)current_map == map) ? 1 : 0;
        s_cs_map = map;
        s_cs_t = 0;
        s_cs_n = 0;
        s_cs_played = s_cs_skipped = s_cs_timed_ok = s_cs_timed_n = s_cs_left_map = s_cs_fs_ok = 0;
        s_cs_ratio_sum = 0;
        s_warp_streak = 0;
        if (s_cs_step == 0) {
            func_global_asm_805FF378((Maps)map, 0);
        }
        return 0;
    }
    s_cs_t++;
    switch (s_cs_step) {
        case 0:
            if ((s32)current_map == map && at_gameplay_ready(s_players)) {
                if (++s_warp_streak >= 60) {
                    s_cs_step = 1;
                    s_cs_t = 0;
                }
            } else {
                s_warp_streak = 0;
            }
            if (s_cs_t > WARP_ARRIVE_LIMIT) {
                at_check(-1, "arrived", 0, current_map, map);
                return 1;
            }
            return 0;
        case 1:
            /* Calibration: the split is in place and the engine reports no full-screen view. */
            at_check(-1, "arrived", (s32)current_map == map, current_map, map);
            at_vp_record();
            s_cs_count = D_global_asm_807F5B10[0].cutscene_count;
            at_prefix(-1);
            recomp_printf(" what=note cs_count=%d functions=%d\n", (int)s_cs_count,
                          (int)D_global_asm_807F5B10[0].function_count);
            at_check(-1, "bank_has_cutscenes", s_cs_count > 0, s_cs_count, 1);
            at_check(-1, "split_before", recomp_ss_autotest_state(AT_FS_ACTIVE) == 0,
                     recomp_ss_autotest_state(AT_FS_ACTIVE), 0);
            if (s_players >= 2) {
                at_check(-1, "vp0_is_a_split_tile", !at_vp0_is(s_vp_union), at_vp0_code(), 0);
            }
            s_cs_step = 2;
            s_cs_t = 0;
            return 0;
        case 2: {
            s32 why;
            if ((s32)current_map != map) {
                /* A cutscene left the map in spite of the pre-scan: come back and carry on. */
                if (++s_cs_left_map > CS_MAX_LEFT_MAP) {
                    at_check(-1, "stayed_on_map", 0, current_map, map);
                    return 1;
                }
                if (at_gameplay_ready(s_players)) {
                    func_global_asm_805FF378((Maps)map, 0);
                    s_cs_step = 0;
                    s_cs_t = 0;
                    s_warp_streak = 0;
                }
                return 0;
            }
            if (!at_gameplay_ready(s_players)) {
                s_cs_t = 0;
                return 0;
            }
            if (s_cs_t < CS_SETTLE) {
                return 0;
            }
            if (s_cs_n >= s_cs_count) {
                at_prefix(-1);
                recomp_printf(" what=note summary played=%d skipped=%d timed=%d timed_ok=%d fs_ok=%d left_map=%d avg_ratio_pct=%d\n",
                              (int)s_cs_played, (int)s_cs_skipped, (int)s_cs_timed_n, (int)s_cs_timed_ok,
                              (int)s_cs_fs_ok, (int)s_cs_left_map,
                              (int)(s_cs_timed_n ? s_cs_ratio_sum / s_cs_timed_n : 0));
                at_check(-1, "played_some", s_cs_played > 0, s_cs_played, 1);
                return 1;
            }
            why = at_cs_scan(s_cs_n, &s_cs_expected);
            if (why != CS_PLAY) {
                at_prefix(-1);
                recomp_printf(" what=note cs=%d skip=%d subop=%d\n", (int)s_cs_n, (int)why, (int)s_cs_subop);
                s_cs_skipped++;
                s_cs_n++;          /* s_cs_t kept: nothing ran, no need to settle again */
                return 0;
            }
            at_prefix(-1);
            recomp_printf(" what=note cs=%d play expected=%d timed=%d\n", (int)s_cs_n, (int)s_cs_expected,
                          (int)s_cs_timed);
            playCutscene(NULL, (s16)s_cs_n, 1);
            s_cs_step = 3;
            s_cs_t = 0;
            s_cs_wait_text = 0;
            s_cs_fs_seen = 0;
            s_cs_forced = 0;
            return 0;
        }
        case 3:
            if (s_cs_t == 1) {
                at_check(-1, "cutscene_started", is_cutscene_active == 1, is_cutscene_active, 1);
                if (is_cutscene_active != 1) {
                    s_cs_n++;
                    s_cs_step = 2;
                    s_cs_t = 0;
                    return 0;
                }
                s_cs_played++;
            }
            if (is_cutscene_active == 1 && s_cs_t == CS_FS_SAMPLE && s_players >= 2) {
                s32 eng = recomp_ss_autotest_state(AT_FS_ACTIVE);
                s32 geo = at_vp0_is(s_vp_union);
                s_cs_fs_seen = 1;
                at_check(-1, "cutscene_fullscreen", eng == 1 && geo, at_vp0_code(), eng);
                if (eng == 1 && geo) {
                    s_cs_fs_ok++;
                }
            }
            /* Waiting on a text bubble: a player who is not player 1 taps B, which is also the
             * "any player advances text" path inside a cutscene. Rotates over the players. */
            if (is_cutscene_active == 1 && (D_global_asm_807F5CF4 & 0x40)) {
                if (++s_cs_wait_text >= CS_TEXT_NUDGE) {
                    s32 pad = (s_players >= 2) ? 1 + (s_cs_nudger % (s_players - 1)) : 0;
                    at_pad(pad, at_tap(s_cs_wait_text, 20, 3, B_BUTTON), 0, 0);
                    if ((s_cs_wait_text % 20) == 0) {
                        s_cs_nudger++;
                    }
                }
            } else {
                s_cs_wait_text = 0;
            }
            if (is_cutscene_active != 1) {
                s32 took = (s32)s_cs_t - 1;
                at_prefix(-1);
                recomp_printf(" what=note cs=%d ended ticks=%d expected=%d idx_now=%d forced=%d\n", (int)s_cs_n,
                              (int)took, (int)s_cs_expected, (int)D_global_asm_807476F4, (int)s_cs_forced);
                if (s_cs_timed && !s_cs_forced && s_cs_expected > CS_FS_SAMPLE) {
                    s32 diff = took - s_cs_expected;
                    s32 tol = s_cs_expected * CS_SPEED_TOL_PCT / 100;
                    s32 ok;
                    if (diff < 0) diff = -diff;
                    if (tol < CS_SPEED_TOL_TICKS) tol = CS_SPEED_TOL_TICKS;
                    ok = diff <= tol;
                    s_cs_timed_n++;
                    s_cs_ratio_sum += took * 100 / s_cs_expected;
                    if (ok) s_cs_timed_ok++;
                    at_check(-1, "cutscene_single_player_speed", ok, took, s_cs_expected);
                }
                s_cs_step = 4;
                s_cs_t = 0;
                return 0;
            }
            if (s_cs_t > CS_WATCHDOG && !s_cs_forced) {
                at_prefix(-1);
                recomp_printf(" what=note cs=%d watchdog_end at_point=%d flags=%d\n", (int)s_cs_n,
                              (int)D_global_asm_807F5CF0, (int)D_global_asm_807F5CF4);
                s_cs_forced = 1;
                func_global_asm_8061D4E4(D_global_asm_807F5D10);
            }
            return 0;
        default:
            /* After: back to the split exactly as it was, unless the cutscene changed map. */
            if ((s32)current_map != map) {
                at_prefix(-1);
                recomp_printf(" what=note cs=%d left_map_to=%d\n", (int)s_cs_n, (int)current_map);
                s_cs_n++;
                s_cs_step = 2;
                s_cs_t = 0;
                return 0;
            }
            if (!at_gameplay_ready(s_players)) {
                if (s_cs_t > CS_WATCHDOG) {
                    at_check(-1, "gameplay_resumed", 0, is_cutscene_active, 0);
                    return 1;
                }
                return 0;
            }
            if (s_cs_t < 10) {
                return 0;
            }
            if (s_players >= 2) {
                s32 eng = recomp_ss_autotest_state(AT_FS_ACTIVE);
                at_check(-1, "split_restored", eng == 0 && at_vp0_is(s_vp[0]), at_vp0_code(), eng);
            }
            for (i = 0; i < s_players; i++) {
                if (at_player(i) == NULL) {
                    at_check(i, "has_actor_after_cutscene", 0, s_cs_n, 1);
                }
            }
            s_cs_n++;
            s_cs_step = 2;
            s_cs_t = 0;
            return 0;
    }
}

static s32 sc_cs_sweep(u32 f) {
    return sc_cs_sweep_body(f, MAP_DK_ISLES_OVERWORLD);
}

static s32 sc_cs_sweep_japes(u32 f) {
    return sc_cs_sweep_body(f, MAP_JAPES);
}

/* ---- scenario: cs_text_any_player ------------------------------------- */
/* The bubble (ACTOR_TEXT_BUBBLE, behaviour 806A5868) accepts input once its opening counter
 * (aaD u16 +0) passes 15; B newly pressed closes the whole bubble (state 5, then deleted next
 * tick). Players 2-4's B reaches it through ss_pad_or_newly (us.toml hook 0x806A5934), fed by
 * ss_pad_snapshot from the raw pads, so it works inside a cutscene too, where the input poll
 * zeroes every pad but player 1's. A player whose PaaD->unk1F4 has 0x20 (personal pause, or
 * knocked out - the same bit) is masked out.
 *
 * Text: file 0x1F line 0, the Fungi "no bean" line, which the game itself shows in free gameplay
 * from gPlayerPointer (done/code_A6280.c:136), so loading it here outside a cutscene is a
 * situation the game creates. Order: each player in turn from the last to player 1 in free
 * gameplay; then the last player while paused; then the last player inside a cutscene. */
#define TXT_READY 15             /* bubble opening counter that unlocks input (806A5868) */
#define TXT_OPEN_LIMIT 120
#define TXT_CLOSE_LIMIT 20
#define TXT_SURVIVE 20           /* ticks a paused player's B must leave the bubble alone */
#define TXT_FREEZE_BIT 0x20      /* SS_PAUSE_FREEZE_BIT, patches_ui.c */

static s32 s_tx_stage;           /* 0 free (per player), 1 paused, 2 in a cutscene, 3 done */
static s32 s_tx_step;
static s32 s_tx_player;
static u32 s_tx_t;
static s32 s_tx_cs;              /* cutscene used for stage 2 */

static Actor *at_bubble(void) {
    return at_find_actor(ACTOR_TEXT_BUBBLE);
}

static s32 at_bubble_ready(Actor *b) {
    return b != NULL && *(u16 *)b->additional_actor_data > TXT_READY && b->control_state < 4;
}

/* The longest map-bank cutscene the sweep would play and can time, so a bubble has room. */
static s32 at_pick_long_cutscene(void) {
    s32 n, best = -1, best_len = 0, len;
    for (n = 0; n < D_global_asm_807F5B10[0].cutscene_count; n++) {
        if (at_cs_scan(n, &len) == CS_PLAY && s_cs_timed && len > best_len) {
            best = n;
            best_len = len;
        }
    }
    at_prefix(-1);
    recomp_printf(" what=note text_cutscene=%d expected=%d\n", (int)best, (int)best_len);
    return best;
}

static s32 sc_cs_text_any_player(u32 f) {
    Actor *b;
    s32 last = s_players - 1;
    if (f == 0) {
        s_tx_stage = 0;
        s_tx_step = 0;
        s_tx_player = last;
        s_tx_t = 0;
        at_vp_record();
        at_check(-1, "split_before", recomp_ss_autotest_state(AT_FS_ACTIVE) == 0,
                 recomp_ss_autotest_state(AT_FS_ACTIVE), 0);
        return 0;
    }
    at_pads_neutral();
    s_tx_t++;
    b = at_bubble();
    switch (s_tx_step) {
        case 0:
            /* Set up the stage: gameplay settled, no bubble left over. */
            if (!at_gameplay_ready(s_players) || b != NULL || s_tx_t < 20) {
                if (s_tx_t > 600) {
                    at_check(-1, "settled", 0, (s32)(b != NULL), 0);
                    return 1;
                }
                return 0;
            }
            if (s_tx_stage == 3) {
                return 1;
            }
            if (s_tx_stage == 1) {
                if (s_players < 2) {
                    s_tx_stage = 2;
                    return 0;
                }
                /* The last player opens their own pause menu with Start. */
                if (s_tx_t < 23) {
                    at_pad(last, START_BUTTON, 0, 0);
                    return 0;
                }
                if (s_tx_t < 40) {
                    return 0;
                }
                {
                    Actor *p = at_player(last);
                    s32 bits = (p != NULL) ? p->PaaD->unk1F4 : 0;
                    at_check(last, "pause_sets_freeze_bit", (bits & TXT_FREEZE_BIT) != 0, bits, TXT_FREEZE_BIT);
                }
                s_tx_player = last;
            }
            if (s_tx_stage == 2) {
                s_tx_cs = at_pick_long_cutscene();
                at_check(-1, "have_cutscene_for_text", s_tx_cs >= 0, s_tx_cs, 0);
                if (s_tx_cs < 0) {
                    return 1;
                }
                s_tx_player = last;
                playCutscene(NULL, (s16)s_tx_cs, 1);
            }
            loadText(at_player(0), 0x1F, 0);
            s_tx_step = 1;
            s_tx_t = 0;
            return 0;
        case 1:
            /* Wait for the bubble to accept input. */
            if (at_bubble_ready(b)) {
                at_check(s_tx_player, "bubble_ready", 1, (s32)s_tx_t, TXT_OPEN_LIMIT);
                if (s_players >= 2) {
                    s32 eng = recomp_ss_autotest_state(AT_FS_ACTIVE);
                    at_check(-1, "bubble_fullscreen", eng == 1 && at_vp0_is(s_vp_union), at_vp0_code(), eng);
                }
                if (s_tx_stage == 2) {
                    at_check(-1, "bubble_in_cutscene", is_cutscene_active == 1, is_cutscene_active, 1);
                }
                s_tx_step = 2;
                s_tx_t = 0;
            } else if (s_tx_t > TXT_OPEN_LIMIT) {
                at_check(s_tx_player, "bubble_ready", 0, (s32)(b != NULL), 1);
                return 1;
            }
            return 0;
        case 2:
            /* Only this player's pad presses B. */
            if (s_tx_t <= 3) {
                at_pad(s_tx_player, B_BUTTON, 0, 0);
                return 0;
            }
            if (s_tx_stage == 1) {
                /* Paused: the bubble must still be there. */
                if (b == NULL || b->control_state >= 4) {
                    at_check(s_tx_player, "paused_player_cannot_close", 0, (s32)s_tx_t, TXT_SURVIVE);
                    s_tx_step = 4;
                    s_tx_t = 0;
                    return 0;
                }
                if (s_tx_t >= TXT_SURVIVE) {
                    Actor *p = at_player(s_tx_player);
                    at_check(s_tx_player, "paused_player_cannot_close", 1, (s32)s_tx_t, TXT_SURVIVE);
                    at_prefix(s_tx_player);
                    recomp_printf(" what=note freeze_bits_after_b=%d\n", (p != NULL) ? (int)p->PaaD->unk1F4 : -1);
                    s_tx_step = 3;     /* the pause has closed on that B: now the same pad again */
                    s_tx_t = 0;
                }
                return 0;
            }
            if (b == NULL) {
                at_check(s_tx_player, (s_tx_stage == 2) ? "closed_in_cutscene_by_player" : "closed_by_player",
                         1, (s32)s_tx_t, TXT_CLOSE_LIMIT);
                s_tx_step = 4;
                s_tx_t = 0;
            } else if (s_tx_t > TXT_CLOSE_LIMIT) {
                at_check(s_tx_player, (s_tx_stage == 2) ? "closed_in_cutscene_by_player" : "closed_by_player",
                         0, (s32)b->control_state, 5);
                s_tx_step = 4;
                s_tx_t = 0;
            }
            return 0;
        case 3: {
            /* Paused stage, second half: once the pause is gone, the same B closes it. */
            Actor *p = at_player(s_tx_player);
            if (p != NULL && (p->PaaD->unk1F4 & TXT_FREEZE_BIT)) {
                if (s_tx_t > 60) {
                    at_check(s_tx_player, "pause_closed_by_b", 0, p->PaaD->unk1F4, 0);
                    s_tx_step = 4;
                    s_tx_t = 0;
                }
                return 0;
            }
            if (s_tx_t < 6) {
                return 0;
            }
            if (s_tx_t <= 9) {
                at_pad(s_tx_player, B_BUTTON, 0, 0);
                return 0;
            }
            if (b == NULL) {
                at_check(s_tx_player, "closed_after_unpause", 1, (s32)s_tx_t, TXT_CLOSE_LIMIT);
                s_tx_step = 4;
                s_tx_t = 0;
            } else if (s_tx_t > 9 + TXT_CLOSE_LIMIT) {
                at_check(s_tx_player, "closed_after_unpause", 0, (s32)b->control_state, 5);
                s_tx_step = 4;
                s_tx_t = 0;
            }
            return 0;
        }
        default:
            /* Bubble gone: the split comes back once it and any cutscene are over. */
            if (b != NULL || is_cutscene_active != 0) {
                if (s_tx_stage == 2 && b == NULL && s_tx_t > 30) {
                    /* the cutscene still has time to run: end it, it is not under test here */
                    func_global_asm_8061D4E4(D_global_asm_807F5D10);
                }
                if (s_tx_t > 600) {
                    at_check(-1, "bubble_gone", 0, (s32)(b != NULL), 0);
                    return 1;
                }
                return 0;
            }
            if (s_tx_t < 30) {
                return 0;
            }
            if (s_players >= 2) {
                s32 eng = recomp_ss_autotest_state(AT_FS_ACTIVE);
                at_check(-1, "split_restored", eng == 0 && at_vp0_is(s_vp[0]), at_vp0_code(), eng);
            }
            if (s_tx_stage == 0 && s_tx_player > 0) {
                s_tx_player--;
            } else {
                s_tx_stage++;
            }
            s_tx_step = 0;
            s_tx_t = 0;
            return 0;
    }
}

/* ---- challenges: bosses, battle arenas, bonus games ------------------- */
/* User, 2026-12-19: "Make sure that boss fights, barrel minigames, battle pads, races and cart
 * rides etc run as four player split screen and that if you die your screen remains black until
 * all players die, or one player wins."
 *
 * One driver, one row per challenge:
 *   1. Isles -> Japes (805FF378), then into the challenge the way the game goes in:
 *        barrel / crown pad: 805FF9AC(map, 0, 0, 3) - the bonus barrel's state-2 call (RF
 *          0x806813C4) and the crown pad's (code_D78D0.c:2447), which record Japes as the way back;
 *        boss: Japes -> Troff 'n' Scoff through the portal's own 805FF9AC(0x2A, 0, 0, 2)
 *          (code_42630.c:1387), then the boss door's plain 805FF378(boss, 0).
 *   2. On arrival: every player is there, each in their own tile (no full-screen view once any
 *      intro has ended), as the right Kongs (the boss's Kong for a boss, their own otherwise).
 *   3. Players 1..N-1 are killed one at a time with the game's instant-kill hit,
 *      func_global_asm_806C9974(p, -0x40) (what 806EE994 and the arena's own fall use): each must
 *      be knocked out (engine's ss_out, the bit that blacks the tile), frozen (pad dead), on the
 *      same map, while the others stay in.
 *   4. The end, by row: the last player dies too -> the vanilla failure exit for everyone; or the
 *      last player wins -> the vanilla win exit for everyone. Either way everyone arrives
 *      together, nobody still frozen.
 * In 1P there is nobody to knock out: step 3 is skipped and step 4 is the single-player baseline
 * of the same exit, which is what calibrates the destination each row expects. */
extern s32 func_global_asm_806C9974(u8 playerIndex, s8 arg1);
extern void func_global_asm_806A5DF0(s16 actor, f32 x, f32 y, f32 z, s16 yaw, u8 launch, s16 flag, s32 arg7);

enum { CH_VIA_BARREL = 0, CH_VIA_BOSS_DOOR = 1 };
enum { CH_END_LOSE = 0, CH_END_WIN_BONUS = 1, CH_END_WIN_ARENA = 2, CH_END_WIN_BOSS = 3 };
/* How a player is put out. A hit only works where health can change: the bonus games all carry
 * map bit 0x800, which makes 806C9974 ignore it (code_CC800.c:711; measured on Mad Maze Maul,
 * health stayed 4). Those are lost by falling - the controller's own test is y < 0
 * (bonus/code_0.c:356-370) - so the player is dropped below the floor, as a fall off the maze. */
enum { CH_KILL_HIT = 0, CH_KILL_FALL = 1 };

typedef struct {
    s32 map;
    s32 via;
    s32 boss_kong;        /* -1: every player keeps their own Kong */
    s32 end;
    s32 exit_map;         /* where everyone must arrive afterwards */
    s32 key_flag;         /* CH_END_WIN_BOSS: the key's permanent flag (D_80744710) */
    s32 kill;             /* CH_KILL_* */
    s32 hostile;          /* 1: enemies knock players out and shove knocked-out Kongs about on their
                           * own (the arenas: in the first 4P Beaver Brawl run the beavers put out
                           * players 2 and 3 while player 1's death played, and moved a frozen Kong
                           * 62 units), so other players going out is expected and a knocked-out
                           * Kong's movement is only noted - the freeze bit is still checked */
    s32 prompt;           /* CH_PROMPT_*: a lost bonus game ends in the "Try Again?" dialog
                           * (ACTOR_TRY_AGAIN_DIALOG, spawned 90 frames into player 1's failure
                           * state 0x73 - code_EFDC0.c:1210-1232, 806D1F28, 806ACC00), which waits
                           * for A (restart) or B (back to the level) in single player too: the
                           * first bonus_lose runs, 1P and 4P, sat on it for the full 1800 ticks */
} AtChallenge;

enum { CH_PROMPT_NONE = 0, CH_PROMPT_QUIT = 1, CH_PROMPT_RETRY = 2 };
#define CH_PROMPT_LEAD 45        /* ticks the dialog is up before answering: its own 30-frame lead-in
                                  * (unk168 = 0x1E, code_ACDC0.c:742) plus a frame for the layout */
#define CH_PROMPT_REACT 60       /* ticks for the dialog to take the answer (control_state 0 -> 1) */

#define CH_ARRIVE_LIMIT 2400     /* ticks: transition, intro cutscene, settle */
#define CH_READY_STREAK 90
#define CH_KO_LIMIT 900          /* ticks from the hit to the knock-out (death animation) */
#define CH_FROZEN_PUSH 30        /* ticks of full stick on a knocked-out player's pad */
#define CH_FROZEN_MAX 12         /* units it may still move (sliding) */
#define CH_EXIT_LIMIT 1800       /* ticks from the decisive moment to the map change */

static const AtChallenge *s_ch;
static s32 s_ch_step;
static u32 s_ch_t;
static u32 s_ch_streak;
static s32 s_ch_victim;
static s32 s_ch_expect_mask;
static f32 s_ch_x, s_ch_z;
static Actor *s_ch_prop;         /* key / crown being collected */

static void at_ch_kill(s32 p) {
    Actor *a = at_player(p);
    if (s_ch->kill == CH_KILL_FALL && a != NULL) {
        a->y_position = -200.0f;
    } else {
        func_global_asm_806C9974((u8)p, -0x40);
    }
}

static s32 at_ko_mask(void) {
    return recomp_ss_autotest_state(AT_KO_MASK);
}

static s32 at_any_frozen(void) {
    s32 i, m = 0;
    for (i = 0; i < s_players; i++) {
        Actor *a = at_player(i);
        if (a != NULL && (a->PaaD->unk1F4 & TXT_FREEZE_BIT)) {
            m |= 1 << i;
        }
    }
    return m;
}

/* Every player in their own tile: no two viewports alike, no full-screen view. */
static s32 at_split_ok(void) {
    s32 i, j, k;
    if (recomp_ss_autotest_state(AT_FS_ACTIVE) != 0) {
        return 0;
    }
    for (i = 0; i < s_players; i++) {
        for (j = 0; j < i; j++) {
            s32 same = 1;
            for (k = 0; k < 4; k++) {
                if (character_change_array[i].unk270[k] != character_change_array[j].unk270[k]) {
                    same = 0;
                }
            }
            if (same) {
                return 0;
            }
        }
    }
    return 1;
}

/* Arrive on `map` and stay ready for CH_READY_STREAK ticks. 1 arrived, 0 waiting, -1 timed out. */
static s32 at_ch_arrive(s32 map) {
    s_ch_t++;
    if ((s32)current_map == map && at_gameplay_ready(s_players)) {
        if (++s_ch_streak >= CH_READY_STREAK) {
            return 1;
        }
    } else {
        s_ch_streak = 0;
    }
    if (s_ch_t > CH_ARRIVE_LIMIT) {
        at_check(-1, "arrived", 0, current_map, map);
        return -1;
    }
    return 0;
}

static void at_ch_next(s32 step) {
    s_ch_step = step;
    s_ch_t = 0;
    s_ch_streak = 0;
}

/* The decisive moment for this row's end. Returns 1 once set in motion, 0 still preparing,
 * -1 if it cannot be done. */
static s32 at_ch_finish(void) {
    s32 last = s_players - 1;
    Actor *me = at_player(last);
    if (me == NULL) {
        return -1;
    }
    switch (s_ch->end) {
        case CH_END_LOSE:
            at_prefix(last);
            recomp_printf(" what=note kill_last=1\n");
            at_ch_kill(last);
            return 1;
        case CH_END_WIN_BONUS: {
            /* The controller's universal WIN state (func_bonus_80024158: control_state 0x12 ->
             * 800264E0(1, 0xE)), the state other actors' messages put it in. Set only while it is
             * running its game (state 0, intro over: a178 +0 >= 2). */
            Actor *c = at_find_actor(ACTOR_MINIGAME_CONTROLLER);
            if (c == NULL) {
                at_check(-1, "controller_found", 0, 0, 1);
                return -1;
            }
            if (c->control_state != 0 || *(u16 *)c->unk178 < 2) {
                return 0;
            }
            at_prefix(last);
            recomp_printf(" what=note win_bonus controller_state=%d intro=%d\n", (int)c->control_state,
                          (int)*(u16 *)c->unk178);
            c->control_state = 0x12;
            return 1;
        }
        case CH_END_WIN_ARENA:
        case CH_END_WIN_BOSS:
            /* Two stages: make the prize (the arena's timer runs out / a boss key is dropped), then
             * the last player walks into it - collecting it is what ends the fight. */
            if (s_ch_prop == NULL) {
                if (s_ch->end == CH_END_WIN_ARENA) {
                    /* func_bonus_80024E38 case 1: timer (controller->unk11C) state 5 = survived,
                     * which spawns ACTOR_CROWN at (588, 240, 582). */
                    Actor *c = at_find_actor(ACTOR_BATTLE_CROWN_CONTROLLER);
                    Actor *crown = at_find_actor(ACTOR_CROWN);
                    if (c == NULL) {
                        at_check(-1, "controller_found", 0, 0, 1);
                        return -1;
                    }
                    if (crown == NULL) {
                        if (c->control_state == 1 && c->unk11C != NULL && c->unk11C->control_state != 5) {
                            at_prefix(last);
                            recomp_printf(" what=note win_arena timer_state=%d\n", (int)c->unk11C->control_state);
                            c->unk11C->control_state = 5;
                        }
                        return 0;
                    }
                    s_ch_prop = crown;
                } else {
                    /* What the boss's death runs (func_boss_80028478, KRoolGeneric.c:414) minus
                     * the music and sparkles: ACTOR_BOSS_KEY carrying the level's key flag, here
                     * dropped (launch 0) beside the last player rather than launched. */
                    Actor *key = at_find_actor(ACTOR_BOSS_KEY);
                    if (key == NULL) {
                        at_prefix(last);
                        recomp_printf(" what=note win_boss drop_key flag=%d\n", (int)s_ch->key_flag);
                        func_global_asm_806A5DF0(ACTOR_BOSS_KEY, me->x_position + 60.0f, me->y_position + 20.0f,
                                                 me->z_position, 0, 0, (s16)s_ch->key_flag, 0);
                        return 0;
                    }
                    s_ch_prop = key;
                }
                at_prefix(last);
                recomp_printf(" what=note prize=%d at=%d,%d,%d\n", (int)s_ch_prop->unk58, (int)s_ch_prop->x_position,
                              (int)s_ch_prop->y_position, (int)s_ch_prop->z_position);
                return 0;
            }
            /* Walk in: placed on the prize (setup), the game's own pickup does the rest. */
            at_place(me, s_ch_prop->x_position, s_ch_prop->y_position + BP_DROP, s_ch_prop->z_position);
            return 1;
    }
    return -1;
}

static s32 sc_challenge(u32 f, const AtChallenge *ch) {
    s32 i, r;
    if (f == 0) {
        s_ch = ch;
        s_ch_prop = NULL;
        at_ch_next(0);
        at_check(-1, "on_dk_isles", current_map == MAP_DK_ISLES_OVERWORLD, current_map, MAP_DK_ISLES_OVERWORLD);
        func_global_asm_805FF378(MAP_JAPES, 0);
        return 0;
    }
    at_pads_neutral();
    /* Boss rows: the boss fights on for the whole test, and in the first 4P boss_win run it killed
     * the last player (health 4 -> 2 -> 1 -> 0 between ticks 2460 and 3043) while the others were
     * still being knocked out - the "win" became a loss, with a key dropped beside a living boss.
     * The players the test still needs in are kept at full health (4 per melon); a player already
     * at 0 is dying and is left alone. What is under test is the knock-outs and the ending, not
     * the fight. */
    if (ch->via == CH_VIA_BOSS_DOOR && s_ch_step >= 3 && s_ch_step <= 7) {
        for (i = 0; i < s_players; i++) {
            s32 keep = (i > s_ch_victim) || (i == s_players - 1 && ch->end != CH_END_LOSE);
            s32 full = D_global_asm_807FC950[i].melons * 4;
            if (keep && D_global_asm_807FC950[i].health > 0 && D_global_asm_807FC950[i].health < full) {
                D_global_asm_807FC950[i].health = full;
            }
        }
    }
    switch (s_ch_step) {
        case 0:
            r = at_ch_arrive(MAP_JAPES);
            if (r < 0) return 1;
            if (r > 0) {
                if (ch->via == CH_VIA_BOSS_DOOR) {
                    func_global_asm_805FF9AC(MAP_TROFF_N_SCOFF, 0, 0, 2);
                    at_ch_next(1);
                } else {
                    func_global_asm_805FF9AC((Maps)ch->map, 0, 0, 3);
                    at_ch_next(2);
                }
            }
            return 0;
        case 1:
            r = at_ch_arrive(MAP_TROFF_N_SCOFF);
            if (r < 0) return 1;
            if (r > 0) {
                func_global_asm_805FF378((Maps)ch->map, 0);
                at_ch_next(2);
            }
            return 0;
        case 2:
            r = at_ch_arrive(ch->map);
            if (r < 0) return 1;
            if (r == 0) return 0;
            /* Arrival: the challenge as a co-op one. */
            at_check(-1, "challenge_arrived", 1, current_map, ch->map);
            at_check(-1, "challenge_player_count", (s32)cc_number_of_players == s_players, cc_number_of_players, s_players);
            for (i = 0; i < s_players; i++) {
                at_check(i, "challenge_has_actor", at_player(i) != NULL, 0, 1);
            }
            if (s_failed) return 1;
            if (s_players >= 2) {
                at_check(-1, "challenge_splitscreen", at_split_ok(), recomp_ss_autotest_state(AT_FS_ACTIVE), 0);
            }
            for (i = 0; i < s_players; i++) {
                s32 k = current_character_index[i];
                if (ch->boss_kong >= 0) {
                    at_check(i, "challenge_kong_is_boss_kong", k == ch->boss_kong, k, ch->boss_kong);
                } else if (i > 0) {
                    at_check(i, "challenge_kong_distinct", k != current_character_index[0], k, current_character_index[0]);
                }
            }
            at_check(-1, "nobody_out_at_start", at_ko_mask() == 0 && at_any_frozen() == 0, at_ko_mask(), at_any_frozen());
            s_ch_victim = 0;
            s_ch_expect_mask = 0;
            at_ch_next(s_players >= 2 ? 3 : 6);
            return 0;
        case 3: {
            /* Knock out player s_ch_victim. */
            s32 m = at_ko_mask();
            if (s_ch_victim >= s_players - 1) {
                at_ch_next(6);
                return 0;
            }
            if (m & (1 << s_ch_victim)) {
                /* The game got there first (an enemy, a fall): still a knock-out, note it. */
                at_prefix(s_ch_victim);
                recomp_printf(" what=note already_out=1 mask=%d\n", (int)m);
            } else {
                at_prefix(s_ch_victim);
                recomp_printf(" what=note kill=1 health=%d\n", (int)D_global_asm_807FC950[s_ch_victim].health);
                at_ch_kill(s_ch_victim);
            }
            s_ch_expect_mask |= 1 << s_ch_victim;
            at_ch_next(4);
            return 0;
        }
        case 4: {
            s32 m = at_ko_mask();
            s_ch_t++;
            if ((s32)current_map != ch->map) {
                at_check(s_ch_victim, "no_exit_while_others_in", 0, current_map, ch->map);
                return 1;
            }
            if (m & (1 << s_ch_victim)) {
                Actor *me = at_player(s_ch_victim);
                at_check(s_ch_victim, "knocked_out", 1, (s32)s_ch_t, CH_KO_LIMIT);
                s_ch_x = me->x_position;
                s_ch_z = me->z_position;
                at_ch_next(5);
            } else if (s_ch_t > CH_KO_LIMIT) {
                Actor *me = at_player(s_ch_victim);
                at_check(s_ch_victim, "knocked_out", 0, (me != NULL) ? me->control_state : -1, CH_KO_LIMIT);
                return 1;
            }
            return 0;
        }
        case 5: {
            /* Knocked out: frozen (their pad does nothing), the rest still in, still here. */
            Actor *me = at_player(s_ch_victim);
            s_ch_t++;
            if (s_ch_t <= CH_FROZEN_PUSH) {
                at_pad(s_ch_victim, 0, 100, 0);
                return 0;
            }
            if (s_ch_t < CH_FROZEN_PUSH + 10) {
                return 0;
            }
            {
                s32 moved = at_isqrt(at_planar_dist2(me->x_position, me->z_position, s_ch_x, s_ch_z));
                s32 m = at_ko_mask();
                if (ch->hostile) {
                    at_check(s_ch_victim, "knocked_out_is_frozen", (me->PaaD->unk1F4 & TXT_FREEZE_BIT) != 0,
                             me->PaaD->unk1F4, TXT_FREEZE_BIT);
                    at_prefix(s_ch_victim);
                    recomp_printf(" what=note moved_while_out=%d (enemies push)\n", (int)moved);
                    /* The fight goes on while anyone is still in, whoever else the enemies got. */
                    at_check(s_ch_victim, "fight_goes_on", (m != (1 << s_players) - 1) && (s32)current_map == ch->map,
                             m, s_ch_expect_mask);
                } else {
                    at_check(s_ch_victim, "knocked_out_is_frozen", (me->PaaD->unk1F4 & TXT_FREEZE_BIT) && moved <= CH_FROZEN_MAX,
                             moved, CH_FROZEN_MAX);
                    at_check(s_ch_victim, "others_still_in", (m & ~s_ch_expect_mask) == 0 && (s32)current_map == ch->map,
                             m, s_ch_expect_mask);
                }
                at_check(s_ch_victim, "knocked_out_has_health", D_global_asm_807FC950[s_ch_victim].health > 0,
                         D_global_asm_807FC950[s_ch_victim].health, 1);
            }
            s_ch_victim++;
            at_ch_next(3);
            return 0;
        }
        case 6:
            /* The decisive moment. */
            r = at_ch_finish();
            s_ch_t++;
            if (r < 0) return 1;
            if (r > 0) {
                at_ch_next((s_ch->prompt != CH_PROMPT_NONE) ? 10 : 7);
            } else if (s_ch_t > CH_EXIT_LIMIT) {
                at_check(-1, "finish_prepared", 0, s_ch->end, 1);
                return 1;
            }
            return 0;
        case 7:
            /* Everyone leaves together: the map changes for all. */
            s_ch_t++;
            if (s_ch->end == CH_END_WIN_ARENA || s_ch->end == CH_END_WIN_BOSS) {
                at_ch_finish();     /* keep the last player on the prize until it is taken */
            }
            if ((s32)current_map != ch->map) {
                at_check(-1, "challenge_ended", 1, (s32)s_ch_t, CH_EXIT_LIMIT);
                at_ch_next(8);
            } else if (s_ch_t > CH_EXIT_LIMIT) {
                at_check(-1, "challenge_ended", 0, at_ko_mask(), 0);
                return 1;
            }
            return 0;
        case 10: {
            /* The lost game's "Try Again?" prompt comes up - and in co-op it must be visible:
             * full-screen, because every tile is black by now (ss_try_again_up). */
            Actor *d = at_find_actor(ACTOR_TRY_AGAIN_DIALOG);
            s_ch_t++;
            if (d != NULL) {
                at_check(-1, "try_again_shown", 1, (s32)s_ch_t, CH_EXIT_LIMIT);
                at_ch_next(11);
            } else if ((s32)current_map != ch->map || s_ch_t > CH_EXIT_LIMIT) {
                at_check(-1, "try_again_shown", 0, current_map, ch->map);
                return 1;
            }
            return 0;
        }
        case 11: {
            /* Answered from the LAST player's pad: in co-op a player other than player 1, whose pad
             * alone the vanilla dialog reads (us.toml hook 0x806ACDCC). */
            s32 last = s_players - 1;
            u32 btn = (s_ch->prompt == CH_PROMPT_RETRY) ? A_BUTTON : B_BUTTON;
            Actor *d = at_find_actor(ACTOR_TRY_AGAIN_DIALOG);
            s_ch_t++;
            if (s_ch_t < CH_PROMPT_LEAD) {
                if (d == NULL) {
                    /* Gone before anyone answered it. */
                    at_check(last, "try_again_waits", 0, (s32)s_ch_t, CH_PROMPT_LEAD);
                    return 1;
                }
                return 0;
            }
            if (s_ch_t == CH_PROMPT_LEAD) {
                if (d == NULL) {
                    at_check(last, "try_again_waits", 0, (s32)s_ch_t, CH_PROMPT_LEAD);
                    return 1;
                }
                if (s_players >= 2) {
                    at_check(-1, "try_again_fullscreen", recomp_ss_autotest_state(AT_FS_ACTIVE) == 1,
                             recomp_ss_autotest_state(AT_FS_ACTIVE), 1);
                }
                at_check(-1, "try_again_waits", d->control_state == 0 && (s32)current_map == ch->map,
                         d->control_state, 0);
                at_prefix(last);
                recomp_printf(" what=note answer=%s\n", (s_ch->prompt == CH_PROMPT_RETRY) ? "A" : "B");
            }
            if (s_ch_t < CH_PROMPT_LEAD + 3) {
                at_pad(last, btn, 0, 0);
                return 0;
            }
            if (d == NULL || d->control_state != 0 || (D_global_asm_8076A0B1 & 1)) {
                at_check(last, "try_again_answered", 1, (s32)s_ch_t - CH_PROMPT_LEAD, CH_PROMPT_REACT);
                at_ch_next((s_ch->prompt == CH_PROMPT_RETRY) ? 12 : 7);
            } else if (s_ch_t > CH_PROMPT_LEAD + CH_PROMPT_REACT) {
                at_check(last, "try_again_answered", 0, d->control_state, 1);
                return 1;
            }
            return 0;
        }
        case 12:
            /* Retry: the same map loads again (func_global_asm_805FF378(current_map, 0)), so wait
             * for the load to start before waiting for arrival. */
            s_ch_t++;
            if (D_global_asm_8076A0B1 & 1) {
                at_ch_next(13);
            } else if (s_ch_t > CH_EXIT_LIMIT) {
                at_check(-1, "retry_reloads", 0, current_map, ch->map);
                return 1;
            }
            return 0;
        case 13:
            if (D_global_asm_8076A0B1 & 1) {
                return 0;
            }
            r = at_ch_arrive(ch->map);
            if (r < 0) return 1;
            if (r == 0) return 0;
            /* Everyone back in a fresh game: the knock-outs belonged to the lost attempt. */
            at_check(-1, "retry_same_map", 1, current_map, ch->map);
            at_check(-1, "everyone_back", (s32)cc_number_of_players == s_players, cc_number_of_players, s_players);
            at_check(-1, "nobody_left_frozen", at_any_frozen() == 0 && at_ko_mask() == 0, at_any_frozen(), at_ko_mask());
            if (s_players >= 2) {
                at_check(-1, "retry_splitscreen", at_split_ok(), recomp_ss_autotest_state(AT_FS_ACTIVE), 0);
                for (i = 1; i < s_players; i++) {
                    at_check(i, "retry_kong_distinct", current_character_index[i] != current_character_index[0],
                             current_character_index[i], current_character_index[0]);
                }
            }
            at_check(-1, "retry_game_running", at_find_actor(ACTOR_MINIGAME_CONTROLLER) != NULL, 0, 1);
            return 1;
        default:
            r = at_ch_arrive(ch->exit_map);
            if (r < 0) return 1;
            if (r == 0) return 0;
            at_check(-1, "exit_map", 1, current_map, ch->exit_map);
            at_check(-1, "everyone_back", (s32)cc_number_of_players == s_players, cc_number_of_players, s_players);
            at_check(-1, "nobody_left_frozen", at_any_frozen() == 0 && at_ko_mask() == 0, at_any_frozen(), at_ko_mask());
            return 1;
    }
}

static const AtChallenge s_ch_boss_lose  = { MAP_JAPES_ARMY_DILLO, CH_VIA_BOSS_DOOR, 0, CH_END_LOSE, MAP_TROFF_N_SCOFF, 0, CH_KILL_HIT, 0 };
static const AtChallenge s_ch_boss_win   = { MAP_JAPES_ARMY_DILLO, CH_VIA_BOSS_DOOR, 0, CH_END_WIN_BOSS, MAP_JAPES, 0x1A, CH_KILL_HIT, 0 };
static const AtChallenge s_ch_arena_lose = { MAP_BATTLE_ARENA_BEAVER_BRAWL, CH_VIA_BARREL, -1, CH_END_LOSE, MAP_JAPES, 0, CH_KILL_HIT, 1 };
static const AtChallenge s_ch_arena_win  = { MAP_BATTLE_ARENA_BEAVER_BRAWL, CH_VIA_BARREL, -1, CH_END_WIN_ARENA, MAP_JAPES, 0, CH_KILL_HIT, 1 };
static const AtChallenge s_ch_bonus_lose = { MAP_MAD_MAZE_MAUL_EASY, CH_VIA_BARREL, -1, CH_END_LOSE, MAP_JAPES, 0, CH_KILL_FALL, 0, CH_PROMPT_QUIT };
static const AtChallenge s_ch_bonus_win  = { MAP_MAD_MAZE_MAUL_EASY, CH_VIA_BARREL, -1, CH_END_WIN_BONUS, MAP_JAPES, 0, CH_KILL_FALL, 0, CH_PROMPT_NONE };
static const AtChallenge s_ch_bonus_retry = { MAP_MAD_MAZE_MAUL_EASY, CH_VIA_BARREL, -1, CH_END_LOSE, MAP_MAD_MAZE_MAUL_EASY, 0, CH_KILL_FALL, 0, CH_PROMPT_RETRY };

static s32 sc_boss_lose(u32 f)  { return sc_challenge(f, &s_ch_boss_lose); }
static s32 sc_boss_win(u32 f)   { return sc_challenge(f, &s_ch_boss_win); }
static s32 sc_arena_lose(u32 f) { return sc_challenge(f, &s_ch_arena_lose); }
static s32 sc_arena_win(u32 f)  { return sc_challenge(f, &s_ch_arena_win); }
static s32 sc_bonus_lose(u32 f) { return sc_challenge(f, &s_ch_bonus_lose); }
static s32 sc_bonus_win(u32 f)  { return sc_challenge(f, &s_ch_bonus_win); }
static s32 sc_bonus_retry(u32 f) { return sc_challenge(f, &s_ch_bonus_retry); }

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
