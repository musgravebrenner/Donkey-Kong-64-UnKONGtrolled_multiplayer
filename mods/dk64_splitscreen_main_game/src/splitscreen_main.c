#include "recomp_macros.h"
#include "kong_unlocks.h"
#include "player_alloc.h"
#include "ss_telemetry.h"
#include "PR/ultratypes.h"
#include "enums.h"
/* Must follow enums.h: structs.h uses the Actors enum by name. Gives us the real
 * CharacterChange and Actor layouts, which beats hand-computed offsets - the field
 * offsets this file depends on (CharacterChange stride 0x2F0, playerPointer +0x04,
 * Actor x/y/z_position +0x7C/+0x80/+0x84, y_rotation +0xE6) were checked against the
 * decomp's own documented values with static assertions. */
#include "structs.h"

/* WHERE THE PLAYER COUNT ACTUALLY MATTERS
 *
 * cc_number_of_players is what the whole game branches on, and it is written
 * in exactly one place: `cc_number_of_players = D_global_asm_80750AC0;`, the
 * first statement of func_global_asm_806C7C10 (code_CC800.c:82). That runs
 * once per map load, from func_global_asm_805FE7FC (code_450.c:1037).
 *
 * So D_global_asm_80750AC0 only has to hold the right value during the few
 * instructions before that snapshot - its value at any other time is inert.
 * Two earlier attempts failed because of this:
 *
 *   1. Setting the count from a per-frame callback that runs before the map
 *      load. func_global_asm_805FE7FC calls func_global_asm_805FB944(1) ->
 *      func_global_asm_806003EC (code_3C10.c:751-754), which *assigns*
 *      D_global_asm_807FBB64 from a static per-map table, erasing the
 *      0x4000000 "multiplayer allowed" bit we had just set. The clamp on the
 *      next line (code_450.c:1032-1035) then sees the bit missing and writes
 *      D_global_asm_80750AC0 = 1, immediately before the snapshot.
 *   2. Re-asserting the count every frame afterwards. That does make
 *      D_global_asm_80750AC0 read as 4 whenever it is sampled, which looks
 *      like success and means nothing - the snapshot already happened, so
 *      cc_number_of_players stayed 1. It was also actively harmful: on every
 *      frame the count momentarily read 1 (all menus, and the whole map
 *      transition) the controller sync called back into
 *      recomp_set_splitscreen_player_count(1), which re-enabled the host's
 *      single-player mode and re-merged every controller into player 1.
 *
 * Taking over func_global_asm_806C7C10 instead lands on the one instant where
 * every precondition holds at once: the clamp has already fired (so nothing
 * will overwrite us), current_map has already been updated to the
 * destination map (code_450.c:1011, so eligibility tests the right map),
 * cc_number_of_players has not been assigned yet, and the per-player spawn
 * loop has not run yet (so current_character_index[] writes still take).
 *
 * This is a full RECOMP_PATCH replacement rather than a RECOMP_HOOK because
 * RECOMP_HOOK requires the runtime to live-recompile the target function at
 * mod-load time, and that fails here (the mod silently refuses to load).
 * Replacement needs no live recompilation. It is only safe because this
 * function is trivial - 17 lines with no loops or unmatched calls - so its
 * body can be reproduced exactly; the same approach on the much larger
 * func_global_asm_805FE7FC crashed. The original body below is copied
 * verbatim from lib/dk64_decomp/src/global_asm/code_CC800.c:81-97 and must
 * stay in sync with it. */

extern u8 D_global_asm_80750AC0;
extern u8 cc_number_of_players;
extern s32 D_global_asm_807FBB64;
extern Maps current_map;
#define SPLITSCREEN_ALLOW_MULTIPLAYER_BIT 0x4000000

/* Camera/viewport split style, and the derived on-screen viewport count -
 * both consumed by the function we are replacing. D_global_asm_80750AB8:
 * 0 = split-screen (one viewport per player), 1 = shared single camera. */
extern u8 D_global_asm_80750AB8;
extern u8 D_global_asm_80750AB4;
/* variables.h:26. Allocated per map load as cc_number_of_players * 0x2F0
 * (code_CC800.c:135), one entry per splitscreen player. */
extern CharacterChange *character_change_array;

/* 0x807FBB60. NOT the same symbol as D_global_asm_807FBB64 above - this is the
 * one carrying the sky-enable bit 0x10 and the loading-zone lockout bit 0x400. */
extern u32 global_properties_bitfield;

/* Active controller port table. The single-player "Start Game" path narrows
 * this to port 0 only via func_global_asm_8060AA58(1) (menu/code_3E10.c:574);
 * re-running it with 0xFF re-widens it to every connected port, which is what
 * makes newly_pressed_input[1..3] update and stops the spawn loop
 * (code_CC800.c:248-250) from handing every player player 0's Kong.
 * It must run exactly once per map load, because it also clears the
 * newly-pressed edge-detection history (code_F600.c:73-79). */
extern void func_global_asm_8060AA58(u8 mask);
extern u8 D_global_asm_807ECD09;    /* controller-present bitmask from osContInit */
extern u8 D_global_asm_807ECDF8;    /* present mask AND our requested mask */
extern u8 D_global_asm_807ECDFC[4]; /* compacted port table */

/* Native bridge (src/game/recomp_api.cpp). The recomp runtime's input layer
 * defaults to "single player mode", which ORs every physical controller into
 * player 0 regardless of what the recompiled game does. This exits that mode
 * and binds the first N controllers to player slots 0..N-1. */
RECOMP_IMPORT("*", void recomp_set_splitscreen_player_count(s32 count));
/* Tag Barrel Krusha slot: publish GLOBALFLAG_KRUSHA_MENU (0x21) each frame:
 *   recomp_ss_set_krusha_unlocked(isFlagSet(0x21, FLAG_TYPE_GLOBAL)); */
RECOMP_IMPORT("*", void recomp_ss_set_krusha_unlocked(s32 unlocked));
extern u8 isFlagSet(s16 flagIndex, u8 flagType); /* same declaration as kong_unlocks.c */
/* Mid-map controller change: keep surviving pads on their slots (src/game/recomp_api.cpp). */
RECOMP_IMPORT("*", void recomp_splitscreen_refresh_controllers(s32 count));

/* How many physical controllers SDL currently sees. The player count must be
 * capped to this: once single-player mode is off, any player slot without an
 * assigned controller gets Device::None from get_connected_device_info
 * (src/main/main.cpp), i.e. a Kong nobody can control. */
RECOMP_IMPORT("*", s32 recomp_get_connected_controller_count(void));

/* How many players the HOST is set up to drive, which is what the game should
 * scale to. Once the player commits an assignment through the Assign Players
 * UI that assignment is authoritative and auto-assignment stops overriding it,
 * so the effective count is the assigned-player count rather than however many
 * pads happen to be enumerated. Before any manual assignment - the startup
 * case - the two are identical.
 *
 * This distinction is the fix for a pad switched off mid-session coming back
 * to life on the next area transition: SDL still enumerates a powered-down
 * wireless pad, so the raw count never dropped and the per-map-load
 * auto-assign kept re-binding it. */
RECOMP_IMPORT("*", s32 recomp_get_effective_player_count(void));

/* "Leave the session" bridge (src/game/recomp_api.cpp, 2026-11-01). A player's
 * personal pause menu (patches_ui.c, LEAVE GAME) benches their controller in the
 * host - recomp_get_effective_player_count drops by one from then on - and
 * reloads the current map. These let the mod finish the job on that reload: drop
 * the leaver from the per-slot tables (Kongs, saved positions) so everyone after
 * them shifts down a slot with their own Kong and position. */
RECOMP_IMPORT("*", s32 recomp_splitscreen_left_pending(void));
RECOMP_IMPORT("*", s32 recomp_splitscreen_take_left_slot(void));
RECOMP_IMPORT("*", void recomp_splitscreen_clear_left(void));

/* Set only when WE are the reason cc_number_of_players is >= 2. Used to gate
 * the spawnActor patch below, so a genuine Kong Battle session (where the
 * .multiplayer overlay really is resident) keeps its vanilla behaviour. */
static u8 s_we_forced_multiplayer = 0;

/* Splitscreen is enabled by WHITELIST, not blacklist. Of the 217 maps only a
 * minority are free-roam areas where several Kongs running around
 * independently makes sense; the rest force a single specific Kong, run on a
 * scripted camera, or are effectively menus. An earlier blacklist of four
 * maps let splitscreen turn on during the DK Rap intro (MAP_DK_RAP), which is
 * how this list came to exist.
 *
 * Deliberately excluded, and why:
 *   - cutscenes and story maps (DK_RAP, *_INTRO_STORY, DK_THEATRE, endings,
 *     bloopers, HELM_LEVEL_INTROS_GAME_OVER) - scripted cameras
 *   - menus/logos (MAIN_MENU, TITLE_SCREEN, NINTENDO_LOGO, TEST_MAP)
 *   - shops (Cranky, Funky, Candy, Snide) - single-Kong menu rooms
 *   - every bonus-barrel minigame and K. Rool barrel minigame - single-Kong, timed, custom HUD
 *     (battle arenas were on this list until 2026-11-01; they are now included, below)
 *   - races and minecarts - single-Kong vehicle physics
 *   - boss fights and the K. Rool phases - each forces one specific Kong
 *   - animal-buddy arenas (RAMBI_ARENA, ENGUARDE_ARENA), which vanilla itself
 *     special-cases right after the player-count clamp (code_450.c:1041-1047)
 *   - DK_ARCADE and JETPAC - whole separate emulated games
 *   - the Kong Battle arenas, which belong to the native multiplayer mode
 */
static const u16 splitscreen_eligible_maps[] = {
    /* Battle arenas (2026-11-01, user: "all minigames ... should start for all players if any one
     * of them begins it"; arenas first). Everyone goes in; a player who dies or falls is knocked
     * out (black screen, frozen) rather than ending the arena for everyone, and the vanilla
     * failure exit runs only when the last player still in is out - see ss_coop_death
     * (patches_ui.c). Winning is vanilla: whoever is left when the timer ends takes the crown. */
    MAP_BATTLE_ARENA_BEAVER_BRAWL, MAP_BATTLE_ARENA_KRITTER_KARNAGE,
    MAP_BATTLE_ARENA_ARENA_AMBUSH, MAP_BATTLE_ARENA_MORE_KRITTER_KARNAGE,
    MAP_BATTLE_ARENA_FOREST_FRACAS, MAP_BATTLE_ARENA_BISH_BASH_BRAWL,
    MAP_BATTLE_ARENA_KAMIKAZE_KREMLINGS, MAP_BATTLE_ARENA_PLINTH_PANIC,
    MAP_BATTLE_ARENA_PINNACLE_PALAVER, MAP_BATTLE_ARENA_SHOCKWAVE_SHOWDOWN,
    /* Free-roam bonus minigames (2026-12-08): everyone in at once, each as their own Kong. Their
     * goals are team totals already (enemies_killed, and the minigame coin counter every player's
     * HUD points at, D_global_asm_80750AC4), exits are triggers that fire for any player, and a
     * player who fails (falls, is caught) is knocked out until the last one is - see
     * ss_minigame_coop_tick (patches_ui.c). Bonus games built around one player (crosshair
     * games, the slot machine, Kremling Kosh, Beaver Bother, Minecart Mayhem) are NOT here: they
     * stay single-player and RELAY - a failed attempt passes the game to the next player
     * (patches_ui.c ss_relay_*). */
    MAP_MAD_MAZE_MAUL_EASY, MAP_MAD_MAZE_MAUL_NORMAL, MAP_MAD_MAZE_MAUL_HARD,
    MAP_MAD_MAZE_MAUL_INSANE,
    MAP_STEALTHY_SNOOP_VERY_EASY, MAP_STEALTHY_SNOOP_EASY, MAP_STEALTHY_SNOOP_NORMAL,
    MAP_STEALTHY_SNOOP_NORMAL_NO_LOGO, MAP_STEALTHY_SNOOP_HARD,
    MAP_STASH_SNATCH_EASY, MAP_STASH_SNATCH_NORMAL, MAP_STASH_SNATCH_HARD,
    MAP_STASH_SNATCH_INSANE,
    MAP_SPLISH_SPLASH_SALVAGE_EASY, MAP_SPLISH_SPLASH_SALVAGE_NORMAL,
    MAP_SPLISH_SPLASH_SALVAGE_HARD,
    MAP_SPEEDY_SWING_SORTIE_EASY, MAP_SPEEDY_SWING_SORTIE_NORMAL,
    MAP_SPEEDY_SWING_SORTIE_HARD,
    /* Hub and overworld */
    MAP_DK_ISLES_OVERWORLD, MAP_DK_ISLES_SNIDES_ROOM, MAP_DK_HOUSE, MAP_KLUMSY,
    MAP_TRAINING_GROUNDS, MAP_FAIRY_ISLAND, MAP_TROFF_N_SCOFF,
    /* Lobbies */
    MAP_JAPES_LOBBY, MAP_AZTEC_LOBBY, MAP_FACTORY_LOBBY, MAP_GALLEON_LOBBY,
    MAP_FUNGI_LOBBY, MAP_CAVES_LOBBY, MAP_CASTLE_LOBBY, MAP_HELM_LOBBY,
    /* Jungle Japes */
    MAP_JAPES, MAP_JAPES_MOUNTAIN, MAP_JAPES_SHELL, MAP_JAPES_LANKY_CAVE,
    MAP_JAPES_CHUNKY_CAVE,
    /* Angry Aztec */
    MAP_AZTEC, MAP_AZTEC_TINY_TEMPLE, MAP_AZTEC_LLAMA_TEMPLE,
    MAP_AZTEC_FIVE_DOOR_TEMPLE_DK, MAP_AZTEC_FIVE_DOOR_TEMPLE_DIDDY,
    MAP_AZTEC_FIVE_DOOR_TEMPLE_TINY, MAP_AZTEC_FIVE_DOOR_TEMPLE_LANKY,
    MAP_AZTEC_FIVE_DOOR_TEMPLE_CHUNKY,
    /* Frantic Factory */
    MAP_FACTORY, MAP_FACTORY_POWER_SHED, MAP_FACTORY_CRUSHER_ROOM,
    /* Gloomy Galleon */
    MAP_GALLEON, MAP_GALLEON_KROOLS_SHIP, MAP_GALLEON_TREASURE_CHEST,
    MAP_GALLEON_MERMAID, MAP_GALLEON_LIGHTHOUSE, MAP_GALLEON_MECHANICAL_FISH,
    MAP_GALLEON_SUBMARINE, MAP_GALLEON_SHIPWRECK_DK_TINY,
    MAP_GALLEON_SHIPWRECK_LANKY_TINY,
    MAP_GALLEON_SHIPWRECK_DIDDY_LANKY_CHUNKY,
    /* Fungi Forest */
    MAP_FUNGI, MAP_FUNGI_ANT_HILL, MAP_FUNGI_DIDDY_BARN, MAP_FUNGI_DIDDY_ATTIC,
    MAP_FUNGI_LANKY_ATTIC, MAP_FUNGI_DK_BARN, MAP_FUNGI_SPIDER,
    MAP_FUNGI_FRONT_PART_OF_MILL, MAP_FUNGI_REAR_PART_OF_MILL,
    MAP_FUNGI_MUSHROOM_PUZZLE, MAP_FUNGI_GIANT_MUSHROOM,
    MAP_FUNGI_MUSHROOM_LEAP,
    /* Crystal Caves */
    MAP_CAVES, MAP_CAVES_ROTATING_ROOM, MAP_CAVES_ICE_CASTLE,
    MAP_CAVES_LANKY_HUT, MAP_CAVES_IGLOO_DK, MAP_CAVES_IGLOO_DIDDY,
    MAP_CAVES_IGLOO_LANKY, MAP_CAVES_IGLOO_TINY, MAP_CAVES_IGLOO_CHUNKY,
    MAP_CAVES_SHACK_DK, MAP_CAVES_SHACK_DIDDY_MIDDLE_PART,
    MAP_CAVES_SHACK_DIDDY_UPPER_PART, MAP_CAVES_SHACK_TINY,
    MAP_CAVES_SHACK_CHUNKY,
    /* Creepy Castle */
    MAP_CASTLE, MAP_CASTLE_BALLROOM, MAP_CASTLE_TOWER, MAP_CASTLE_MUSEUM,
    MAP_CASTLE_LIBRARY, MAP_CASTLE_DUNGEON, MAP_CASTLE_BASEMENT,
    MAP_CASTLE_TREE, MAP_CASTLE_CRYPT, MAP_CASTLE_CRYPT_LANKY_TINY,
    MAP_CASTLE_CRYPT_DK_DIDDY_CHUNKY, MAP_CASTLE_GREENHOUSE,
    MAP_CASTLE_TRASH_CAN, MAP_CASTLE_CHUNKY_TOOLSHED,
    /* Hideout Helm */
    MAP_HELM,
};

static u8 map_is_splitscreen_eligible(Maps map) {
    u32 i;
    for (i = 0; i < sizeof(splitscreen_eligible_maps) / sizeof(splitscreen_eligible_maps[0]); i++) {
        if ((u16)map == splitscreen_eligible_maps[i]) {
            return 1;
        }
    }
    return 0;
}

/* Co-op boss fights (2026-12-08). User's spec (play-test 2026-11-28): the fight stays
 * MULTIPLAYER - one shared fight, every player spawns as the boss's required Kong, only the
 * entering player has to be that Kong (the user reported "both players must be the correct Kong
 * and enter together" as a bug), a death blacks out that player's screen until everyone is out
 * or someone wins, the key counts for everyone, and afterwards everyone goes back to their own
 * Kong and position.
 *
 * Deliberately NOT in splitscreen_eligible_maps: a boss map is still a "detour" as far as the
 * transition bookkeeping in func_global_asm_805FF5A0 is concerned (source eligible, destination
 * not), which is exactly what saves everyone's position and captures who walked in. The decision
 * in splitscreen_decide_player_count then makes it multiplayer anyway.
 *
 * The seven level bosses only. Not here, and why:
 *   - MAP_FUNGI_SPIDER is already splitscreen-eligible (a mini-boss inside the level);
 *   - the K. Rool phases change Kong (and map) between rounds through their own sequencing, and
 *     the Tiny/Chunky phases are built around one player - left single player until the level
 *     bosses are play-tested. */
static u8 map_is_coop_boss(Maps map) {
    switch ((u16)map) {
        case MAP_JAPES_ARMY_DILLO:
        case MAP_AZTEC_DOGADON:
        case MAP_FACTORY_MAD_JACK:
        case MAP_GALLEON_PUFFTOSS:
        case MAP_FUNGI_DOGADON:
        case MAP_CAVES_ARMY_DILLO:
        case MAP_CASTLE_KING_KUT_OUT:
            return 1;
        default:
            return 0;
    }
}

/* Co-op beetle races (2026-12-19, the user asked for races as 4P splitscreen). Handled exactly like
 * a co-op boss: not splitscreen-eligible (so the detour bookkeeping saves everyone's position and
 * the Kong snapshot holds their own Kongs), made multiplayer by splitscreen_decide_player_count,
 * everyone as the race's Kong. That Kong is fixed per map - the race's banana and its intro are
 * that Kong's. The engine side (us.toml hooks on func_race_8002E2C8 / 8002D524, rationale at
 * ss_race_racers in src/game/recomp_api.cpp) spawns the AI beetle in co-op and ends the race at
 * the first finisher. Unlike a boss, a race has a Try Again that reloads the race map from itself;
 * the capture in 805FF5A0 keeps that reload co-op (ev=race_retry).
 * Not here yet: the seal race, the car races, and the Fungi and Castle minecarts - see ARCHITECTURE.md. */
static u8 map_coop_race_kong(Maps map) {
    switch ((u16)map) {
        case MAP_AZTEC_BEETLE_RACE:
            return KONG_TINY;
        case MAP_CAVES_BEETLE_RACE:
            return KONG_LANKY;
        /* The Jungle Japes minecart ride (2026-12-20): one cart per player, each bound to its own
         * rider by the engine (ss_minecart_rider, recomp_api.cpp). Diddy's ride, like the race's
         * Kong. Fungi's and Castle's rides are not here yet: their cart is placed by the map
         * setup, one per map, and Castle's reverses the shared track in place. */
        case MAP_JAPES_MINECART:
            return KONG_DIDDY;
        /* Baboon Blast (2026-12-20, the user: a DK on the pad takes everyone in, 4P splitscreen,
         * whatever Kong the others are). The pad's own condition 0x12 already passes for ANY DK
         * locked on it (8063F370-8063F418 loops over every actor). The course always plays as DK,
         * whoever walked in: its golden banana is DK's. Before this, the course was a single-player
         * detour as the Kong the 805FF5A0 capture guessed walked in. The warp is the delayed
         * 806E5C2C -> 805FF9AC, run from the main loop outside any actor tick, so that guess was
         * the "near" fallback, which can pick a non-DK: a 2P entry logged ev=detour how=near
         * kong=1 (Diddy). A non-DK cannot finish the course. The engine half - launching players
         * 2-4, knock-outs, barrels that wait for each other - is ss_blast_* in patches_ui.c. */
        case MAP_JAPES_BARREL_BLAST:
        case MAP_AZTEC_BARREL_BLAST:
        case MAP_GALLEON_BARREL_BLAST:
        case MAP_FACTORY_BARREL_BLAST:
        case MAP_CAVES_BARREL_BLAST:
        case MAP_CASTLE_BARREL_BLAST:
        case MAP_FUNGI_BARREL_BLAST:
            return KONG_DK;
        default:
            return 0xFF;
    }
}

/* Maps that run multiplayer with every player as one fixed Kong: the co-op bosses and races. */
static u8 map_is_coop_single_kong(Maps map) {
    return map_is_coop_boss(map) || (map_coop_race_kong(map) != 0xFF);
}

/* The boss's required Kong, captured by func_global_asm_805FF5A0 while we are still on the map
 * with the boss door (Troff 'n' Scoff), from the same table and level index the door's own check
 * reads (func_global_asm_8064EB9C, propScripts.c:3272-3280). Captured there rather than at the
 * boss map's load so the level index is read in exactly the context the vanilla check reads it.
 * Consumed by splitscreen_decide_player_count. 0xFF = nothing captured. */
static u8 s_boss_kong = 0xFF;
extern u8 D_global_asm_807446F0[];
extern u8 D_global_asm_8076A0AB;
extern u8 getLevelIndex(u8 map, u8 arg1);

static u8 s_shop_entry_kong = 0xFF; /* 0xFF = nothing captured */

/* Where each player stood before somebody stepped into a shop. Applied by the
 * map-load callback on the way back out, in place of the shared arrival point.
 * s_shop_return_count is 0 when there is nothing pending. */
typedef struct {
    f32 x, y, z;
    f32 shadow_y;
    f32 ground;
    s16 y_rot;
    u8 kong;
} SsShopReturn;

static SsShopReturn s_shop_return[MAX_SPLITSCREEN_PLAYERS];
static u8 s_shop_return_count = 0;
/* The map the positions belong to; the restore only fires on returning here. */
static Maps s_shop_return_map = (Maps)-1;

static u8 map_is_single_kong_shop(Maps map) {
    switch ((u16)map) {
        case MAP_FUNKYS_STORE:
        case MAP_CRANKYS_LAB:
        case MAP_CANDYS_MUSIC_SHOP:
        case MAP_SNIDES_HQ:
            return 1;
        default:
            return 0;
    }
}

/* Also declared at its original site further down, next to the probe. */
extern u8 current_character_index[];
extern PlayerProgress D_global_asm_807FC950[4];

/* Live actor list. Layout-identical to GlobalASMStruct53 (variables.h),
 * declared locally because pulling that header in would collide with the
 * externs here. Used by the warp diagnostic and the Kong Battle
 * character-select detection. */
typedef struct { Actor *unk0; s32 unk4; } SsActorListEntry;
extern SsActorListEntry D_global_asm_807FB930[];
/* The single shared "current pad / interaction" record (variables.h:21). */
extern GlobalASMStruct35 D_global_asm_807FBB70;
extern u16 D_global_asm_807FBB34;
/* The game's own per-player "restore to full health": recomputes health from
 * melons via func_global_asm_8070943C (code_10D2D0.c:226-230). */
extern void func_global_asm_80709464(u8 playerIndex);
extern u8 cc_player_index;

/* Per-player Kong as last seen during play, so transitions preserve Tag Barrel
 * swaps. s_kong_snapshot_count is 0 until a session has been observed. */
static u8 s_kong_snapshot[MAX_SPLITSCREEN_PLAYERS];
static u8 s_kong_snapshot_count = 0;

static u8 splitscreen_take_shop_kong(void);

/* Krusha (2026-11-27): may the snapshot be restored for n players? Every entry must be a
 * character this save can play (kong_character_allowed: an unlocked Kong, or Krusha while he is
 * available - so 0xFF "no record yet" and the 6/7 transforms are refused), and Chunky and Krusha
 * must not both be present (Krusha is Chunky's double, never in play alongside him). Refusing
 * also stops a snapshot from one save file carrying a Kong the next file has not unlocked:
 * s_kong_snapshot is not cleared at the main menu. */
static u8 splitscreen_snapshot_valid(const UnlockedKongsInfo *info, u8 n) {
    u8 i, chunky = 0, krusha = 0;

    for (i = 0; i < n; i++) {
        u8 c = s_kong_snapshot[i];
        if (!kong_character_allowed(info, c)) {
            return 0;
        }
        if (c == KONG_CHUNKY) {
            chunky = 1;
        }
        if (c == KONG_KRUSHA) {
            krusha = 1;
        }
    }
    return !(chunky && krusha);
}

/* Set by the reload that follows a player leaving, until the next map load; it
 * lets a single remaining player keep their own Kong and position. */
static u8 s_after_leave = 0;
/* Players 2-4 get a copy of player 1's ammo once per session (see
 * splitscreen_share_arrival_point); cleared at the main menu. */
static u8 s_ammo_seeded = 0;

/* A player left from their pause menu (patches_ui.c, LEAVE GAME): the host has
 * already benched their controller and moved later controllers down a slot.
 * Move the mod's own per-slot state down with them - each remaining player keeps
 * their Kong (s_kong_snapshot) and, on this reload, their position
 * (s_shop_return, saved by func_global_asm_805FF5A0 for the same-map reload). */
static void splitscreen_compact_after_leave(u8 left) {
    extern u32 object_timer;
    u8 i;

    if (left < s_kong_snapshot_count) {
        for (i = left; i + 1 < s_kong_snapshot_count; i++) {
            s_kong_snapshot[i] = s_kong_snapshot[i + 1];
        }
        s_kong_snapshot_count--;
    }
    if (left < s_shop_return_count) {
        for (i = left; i + 1 < s_shop_return_count; i++) {
            s_shop_return[i] = s_shop_return[i + 1];
        }
        s_shop_return_count--;
    }
    s_after_leave = 1;
    recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=leave kongs=%d positions=%d\n",
        (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)left,
        (int)s_kong_snapshot_count, (int)s_shop_return_count);
}

static void splitscreen_decide_player_count(void) {
    UnlockedKongsInfo info;
    u8 active_count;
    s32 controller_count;

    s_we_forced_multiplayer = 0;
    s_after_leave = 0;

    /* Back at the main menu: the session is over, every controller is back in
     * play and the next session starts its ammo afresh. */
    if (current_map == MAP_MAIN_MENU) {
        recomp_splitscreen_clear_left();
        s_ammo_seeded = 0;
    }
    {
        s32 left = recomp_splitscreen_take_left_slot();
        if (left >= 0) {
            splitscreen_compact_after_leave((u8)left);
        }
    }

    if (D_global_asm_80750AC0 > 1) {
        /* The engine itself asked for multiplayer - its map carries the
         * 0x4000000 bit, so the clamp left the count alone. This is a genuine
         * Kong Battle arena. Don't re-decide the Kong assignment; just make
         * sure the host is out of single-player input mode.
         *
         * Deliberately NOT calling func_global_asm_8060AA58(0xFF) here. The
         * character-select commit already called it with a mask of exactly the
         * ports that joined (0x8002AF98), which is what builds the
         * player-index -> controller-port table D_global_asm_807ECDFC
         * (code_F600.c:63-88). Re-running it with 0xFF rewrites that table to
         * {0,1,2,3}. Today that is invisible, because merge mode makes all four
         * ports join together so the joined mask is already 0x0F - but with
         * per-controller joining (below) the joined set can have a GAP, e.g.
         * ports {0,2} when the middle player sits out. The arena runs in
         * GAME_MODE_ADVENTURE, so func_global_asm_8060AC7C really does use that
         * compaction table (code_F600.c:198-199), and clobbering it would give
         * player 1 port 1's never-initialised pad and Kong.
         *
         * Bind the CONNECTED controller count rather than the joined count: the
         * host slot index IS the N64 port index, so with a gapped join set the
         * highest joined port can be above the joined count, and that port
         * still needs a controller bound to it. */
        controller_count = recomp_get_effective_player_count();
        if (controller_count < (s32)D_global_asm_80750AC0) {
            controller_count = (s32)D_global_asm_80750AC0;
        }
        recomp_set_splitscreen_player_count(controller_count);
        return;
    }

    if (!map_is_splitscreen_eligible(current_map)) {
        /* A shop keeps its vanilla single-Kong presentation, but as the Kong who
         * actually walked in rather than always DK. Setting
         * current_character_index[0] here works because this runs before the
         * per-player spawn loop in func_global_asm_806C7D40, which is what reads
         * it to decide which model to spawn. */
        u8 shop_kong = splitscreen_take_shop_kong();
        u8 boss_kong = s_boss_kong;

        s_boss_kong = 0xFF;
        /* Co-op boss fight (2026-12-08): everyone goes in, as the boss's Kong. Only when the
         * boss door was walked through from a co-op session (s_boss_kong is captured only
         * then), so a true single-player session's boss is untouched. */
        if (map_is_coop_single_kong(current_map) && boss_kong <= KONG_CHUNKY) {
            info = get_unlocked_kongs();
            active_count = calculate_active_player_count(info.roster_count);
            controller_count = recomp_get_effective_player_count();
            if (controller_count < 1) {
                controller_count = 1;
            }
            if (active_count > (u8)controller_count) {
                active_count = (u8)controller_count;
            }
            if (active_count >= 2) {
                u8 i;
                s_we_forced_multiplayer = 1;
                for (i = 0; i < active_count; i++) {
                    current_character_index[i] = boss_kong;
                }
                D_global_asm_807FBB64 |= SPLITSCREEN_ALLOW_MULTIPLAYER_BIT;
                D_global_asm_80750AB8 = 0;
                D_global_asm_80750AC0 = active_count;
                func_global_asm_8060AA58(0xFF);
                recomp_set_splitscreen_player_count((s32)active_count);
                recomp_printf("[SS] t=0 m=%d np=%d p=* ev=bossentry kong=%d entered_as=%d\n",
                    (int)current_map, (int)active_count, (int)boss_kong, (int)shop_kong);
                return;
            }
            /* Down to one player (a controller went away): the co-op boss door opens when ANY
             * player is the boss Kong, so whoever walked in may not be; go in as the boss Kong. */
            shop_kong = boss_kong;
        }
        /* Krusha (2026-11-27) only exists in co-op: a detour runs with cc_number_of_players == 1,
         * where none of the Adventure-splitscreen-gated Chunky-double rules apply and the shop /
         * boss Kong tables have five entries. He walks in as Chunky - whose progress record is
         * his anyway - and the snapshot (untouched while single player) restores Krusha on the
         * way back out. */
        if (shop_kong == KONG_KRUSHA) {
            shop_kong = KONG_CHUNKY;
        }
        if (shop_kong != 0xFF) {
            current_character_index[0] = shop_kong;
        }
        recomp_printf("[ss] map=%d not splitscreen-eligible, staying single player\n", (int)current_map);
        recomp_set_splitscreen_player_count(1);
        return;
    }

    info = get_unlocked_kongs();
    active_count = calculate_active_player_count(info.roster_count); /* Kongs + Krusha while Chunky is locked */

    controller_count = recomp_get_effective_player_count();
    if (controller_count < 1) {
        controller_count = 1;
    }
    if (active_count > (u8)controller_count) {
        active_count = (u8)controller_count;
    }

    if (active_count <= 1) {
        /* One player left after the others quit: they keep their own Kong (the
         * spawn loop reads current_character_index[0]). Position is restored in
         * splitscreen_share_arrival_point. */
        if (s_after_leave && s_kong_snapshot_count >= 1 && s_kong_snapshot[0] <= KONG_KRUSHA) {
            current_character_index[0] = s_kong_snapshot[0];
        }
        /* Krusha (2026-11-27) only exists in co-op - every rule that makes him Chunky's double is
         * gated on Adventure splitscreen - so a session that drops to one player turns him into
         * Chunky, or into DK while Chunky is still locked (a locked Chunky could never come back
         * through the Tag Barrel). */
        if (current_character_index[0] == KONG_KRUSHA) {
            current_character_index[0] = (info.unlocked_mask & KONG_BIT_CHUNKY) ? KONG_CHUNKY : KONG_DK;
        }
        recomp_set_splitscreen_player_count(1);
        return;
    }

    s_we_forced_multiplayer = 1;

    /* Keep whatever Kong each player is currently playing as, instead of
     * reassigning from the unlocked list on every map load.
     *
     * assign_active_player_kongs() hands player i the i'th unlocked Kong, which
     * is what you want on the FIRST eligible map load of a session and actively
     * wrong afterwards: it silently undoes Tag Barrel swaps, so swapping to
     * Lanky and then leaving the area put you back on Diddy. The live Kongs are
     * snapshotted every frame by the per-frame callback while a splitscreen
     * session is running, and restored here.
     *
     * The snapshot is only trusted when it covers at least as many players as
     * are about to spawn and every entry is a real Kong index; otherwise fall
     * back to a fresh assignment. That covers the first load of a session and
     * any change in player count. */
    if (s_kong_snapshot_count >= active_count && splitscreen_snapshot_valid(&info, active_count)) {
        u8 i;
        for (i = 0; i < active_count; i++) {
            current_character_index[i] = s_kong_snapshot[i];
        }
    }
    else {
        assign_active_player_kongs(&info, active_count);
    }
    D_global_asm_807FBB64 |= SPLITSCREEN_ALLOW_MULTIPLAYER_BIT;
    D_global_asm_80750AB8 = 0;
    D_global_asm_80750AC0 = active_count;
    func_global_asm_8060AA58(0xFF);
    recomp_set_splitscreen_player_count((s32)active_count);

    recomp_printf("[ss] hook: map=%d unlocked=%d roster=%d krusha=%d controllers=%d active=%d present_mask=%02X active_mask=%02X ports=%d,%d,%d,%d\n",
        (int)current_map, (int)info.unlocked_count, (int)info.roster_count, (int)info.krusha_available,
        (int)controller_count, (int)active_count,
        (unsigned)D_global_asm_807ECD09, (unsigned)D_global_asm_807ECDF8,
        (int)D_global_asm_807ECDFC[0], (int)D_global_asm_807ECDFC[1],
        (int)D_global_asm_807ECDFC[2], (int)D_global_asm_807ECDFC[3]);
}

RECOMP_PATCH void func_global_asm_806C7C10(void) {
    splitscreen_decide_player_count();

    /* --- original body, verbatim from code_CC800.c:81-97 --- */
    cc_number_of_players = D_global_asm_80750AC0;
    character_change_array = NULL;
    if (cc_number_of_players >= 2) {
        switch (D_global_asm_80750AB8) {
            case 0:
                D_global_asm_80750AB4 = cc_number_of_players;
                break;
            case 1:
                D_global_asm_80750AB4 = 1;
                break;
        }
    } else {
        D_global_asm_80750AB4 = 1;
        D_global_asm_80750AB8 = 0;
    }
    /* --- end original body --- */

    /* The decisive measurement: cc_number_of_players as actually committed.
     * Every previous diagnostic logged the source global instead of this
     * snapshot, which is why the bug survived so long. */
    recomp_printf("[ss] snapshot committed: map=%d cc_number_of_players=%d viewports=%d split_style=%d 807FBB64=%08X\n",
        (int)current_map, (int)cc_number_of_players, (int)D_global_asm_80750AB4,
        (int)D_global_asm_80750AB8, (unsigned)D_global_asm_807FBB64);
}

RECOMP_CALLBACK("*", "recomp_on_init") void splitscreen_on_init(void) {
    splitscreen_init_player_alloc();
}


/* --------------------------------------------------------------------------
 * Every player arrives at the SAME door.
 *
 * The map load commits ONE destination for the whole game -
 * func_global_asm_805FF378 sets a single global next_map/next_exit pair
 * (code_3C10.c:370-371) - and code_450.c:1086 hands that single index to
 * func_global_asm_806C7D40(next_exit). So "any one Kong entering a level
 * entrance takes everybody there" is already the vanilla semantics; no
 * cross-player plumbing is needed for it.
 *
 * What is NOT vanilla-correct is where each player is put down. The spawn loop
 * post-increments the exit index per player:
 *
 *     for (i = 0; i < cc_number_of_players; i++) {
 *         ...
 *         func_global_asm_806C850C(arg0++, i);      (code_CC800.c:137-141)
 *     }
 *
 * so player i is placed at exit index next_exit + i, and each one ends up on a
 * different door's arrival pad (getExitData clamps an out-of-range index to
 * exit_array[0], code_CC800.c:661-663, so in a small map they pile onto exit 0).
 * That is deliberate for Kong Battle - it spreads four Kongs around an arena -
 * and wrong for co-op, where it has two knock-on effects beyond the obvious:
 *
 *   1. A Kong parked on a foreign loading-zone pad pins that trigger's arming
 *      latch. func_global_asm_8072EA90 computes "is ANY player inside" as an OR
 *      over all players (triggers.c:247-256) and collapses it into the
 *      trigger's single shared not_in_zone byte (triggers.c:285-289). An
 *      edge-triggered entrance needs `not_in_zone == 1` to fire
 *      (triggers.c:259-262), so a permanently-inside Kong makes that entrance
 *      dead for EVERYONE, including the player walking into it.
 *   2. The last player's exit may be an autowalk exit, which leaves the
 *      loading-zone lockout latched - see
 *      SPLITSCREEN_LOADING_ZONE_LOCKOUT_BIT above.
 *
 * Correcting it at the source would mean replacing func_global_asm_806C7D40
 * (233 instructions, judged too risky) or func_global_asm_806C90C4
 * (128 instructions, above anything proven here). This callback needs no patch
 * at all: recomp_on_map_load fires from the main loop immediately after
 * func_global_asm_805FE7FC returns (patches/boot_logos_patches.c:314), i.e.
 * after every player's Kong exists and has been positioned, so it can simply
 * move everyone onto player 0's arrival point. The wrong placement therefore
 * exists for less than one visible frame, during the load.
 *
 * Players do land stacked on one pad rather than spread out. That is the
 * intended co-op behaviour ("all start at the entrance") and is preferable to
 * guessing a lateral offset, which could put a Kong inside level geometry.
 * ------------------------------------------------------------------------ */
RECOMP_CALLBACK("*", "recomp_on_map_load") void splitscreen_share_arrival_point(void) {
    Actor *lead;
    Actor *other;
    u8 i;

    /* Unconditional, and before the early-out: a map transition is the single
     * most useful anchor in the log, and it is just as informative on the runs
     * where we do NOT force splitscreen (the single-player baseline, and the
     * maps that drop back to 1P) as on the ones where we do. */
    ss_telemetry_map_load();

    /* The last player standing after the others left (2026-11-01): single
     * player now, so nothing below runs - put them back where they were. */
    if (s_after_leave && cc_number_of_players == 1 && character_change_array != NULL
            && s_shop_return_count != 0 && current_map == s_shop_return_map) {
        Actor *a = character_change_array[0].playerPointer;
        if (a != NULL) {
            a->x_position = s_shop_return[0].x;
            a->y_position = s_shop_return[0].y;
            a->z_position = s_shop_return[0].z;
            a->unkA0 = s_shop_return[0].shadow_y;
            a->unkAC = s_shop_return[0].ground;
            a->y_rotation = s_shop_return[0].y_rot;
            a->unkEE = s_shop_return[0].y_rot;
            recomp_printf("[ss] leave: last player restored on map=%d\n", (int)current_map);
        }
        s_shop_return_count = 0;
    }

    if (!s_we_forced_multiplayer || cc_number_of_players < 2 || character_change_array == NULL) {
        return;
    }

    /* Starting ammo for players 2-4, once per session (2026-11-01).
     *
     * User: "the health is accurate per-player, but the number of bullets you
     * have seems to be tied only to Player 1." Measured ([probe2], whole
     * session): player 1 held 25 then 50 standard ammo, player 2 held 0 from the
     * first frame to the last. Spending and pickups are both per player already
     * (func_global_asm_806E225C spends for cc_player_index in the shooter's own
     * tick; func_global_asm_806F6204 credits the player who touched the item), but
     * only record 0 is ever loaded from the save (saveFile.c:874), and records
     * 1-3 hold the fresh-file zero. Health hid the same gap because the melon
     * block below refills it from melons on every arrival. Ammo must NOT be
     * refilled on every arrival - that would mint ammo on each area change - so
     * players 2-4 get a copy of player 1's consumables once, on the first
     * splitscreen arrival of a session, and are their own from then on. */
    if (!s_ammo_seeded) {
        u8 k;
        for (k = 1; k < cc_number_of_players && k < 4; k++) {
            D_global_asm_807FC950[k].standardAmmo = D_global_asm_807FC950[0].standardAmmo;
            D_global_asm_807FC950[k].homingAmmo = D_global_asm_807FC950[0].homingAmmo;
            D_global_asm_807FC950[k].oranges = D_global_asm_807FC950[0].oranges;
            D_global_asm_807FC950[k].crystals = D_global_asm_807FC950[0].crystals;
            D_global_asm_807FC950[k].film = D_global_asm_807FC950[0].film;
        }
        s_ammo_seeded = 1;
        recomp_printf("[SS] t=0 m=%d np=%d p=* ev=ammoseed std=%d hom=%d oranges=%d\n",
            (int)current_map, (int)cc_number_of_players,
            (int)D_global_asm_807FC950[0].standardAmmo, (int)D_global_asm_807FC950[0].homingAmmo,
            (int)D_global_asm_807FC950[0].oranges);
    }

    lead = character_change_array[0].playerPointer;
    if (lead == NULL) {
        return;
    }

    /* Coming back out of a shop: put everyone back where they were standing
     * instead of stacking them on the shop door.
     *
     * Consumed only on returning to the exact map the positions were taken on.
     *
     * Note this callback early-returns above when the player count is below 2,
     * which is what lets the pending set survive the detour map itself: a shop
     * or minigame runs as one player, so nothing here executes while we are in
     * there, and the data is still waiting when we come back out. The clear
     * below therefore only runs on a splitscreen map - the return - after which
     * a normal transition falls back to the shared arrival point.
     *
     * A co-op boss map (2026-12-08) is the exception to "a detour runs as one player": it is
     * multiplayer, so this callback does run there, and must leave the pending set alone -
     * a lost fight exits back to Troff 'n' Scoff, where everyone should be put back. */
    if (s_shop_return_count != 0 && !map_is_coop_single_kong(current_map)) {
        u8 restored = 0;

        /* Only restore on returning to the exact map the positions were taken
         * on. Testing "not a detour map" was not enough: a detour that exits
         * somewhere else entirely would have applied coordinates from a
         * different map. */
        if (current_map == s_shop_return_map) {
            u8 i;
            for (i = 0; i < cc_number_of_players && i < s_shop_return_count; i++) {
                Actor *a = character_change_array[i].playerPointer;
                if (a == NULL || !character_change_array[i].does_player_exist) {
                    continue;
                }
                a->x_position = s_shop_return[i].x;
                a->y_position = s_shop_return[i].y;
                a->z_position = s_shop_return[i].z;
                a->unkA0 = s_shop_return[i].shadow_y;
                a->unkAC = s_shop_return[i].ground;
                a->y_rotation = s_shop_return[i].y_rot;
                a->unkEE = s_shop_return[i].y_rot;
                restored++;
            }
        }

        s_shop_return_count = 0;
        if (restored != 0) {
            recomp_printf("[ss] detour return: restored %d player position(s) on map=%d\n",
                (int)restored, (int)current_map);
            return; /* skip the shared arrival point below */
        }
    }

    for (i = 1; i < cc_number_of_players; i++) {
        if (!character_change_array[i].does_player_exist) {
            continue;
        }
        other = character_change_array[i].playerPointer;
        if (other == NULL) {
            continue;
        }
        /* The same fields func_global_asm_806C90C4 writes from the exit record
         * (code_CC800.c:543-548): position, its y shadow unkA0, the ground-probe
         * reset unkAC, and the facing angle plus its unkEE copy. */
        other->x_position = lead->x_position;
        other->y_position = lead->y_position;
        other->z_position = lead->z_position;
        other->unkA0 = lead->unkA0;
        other->unkAC = lead->unkAC;
        other->y_rotation = lead->y_rotation;
        other->unkEE = lead->unkEE;
    }

    /* Give every player the same health capacity, and send them in at full.
     *
     * func_global_asm_806C9AE0 (code_CC800.c:722-744) installs the fresh-file
     * defaults and sets PP->melons = 1 for EVERY PlayerProgress record, in both
     * of its branches. loadTheGame then fills record 0 from the save file
     * (saveFile.c:889) and leaves records 1..3 alone - so player 1 plays with
     * however many melons the save has while players 2..N are permanently stuck
     * on one. Max health is melons * func_global_asm_8070943C()
     * (code_10D2D0.c:226-230), and that helper returns 10 segments per melon in
     * multiplayer, so a two-melon save leaves player 2 on a third of player 1's
     * health. That is almost certainly why player 2 kept dying, and a dead
     * player's viewport is what goes black.
     *
     * Copying melons from record 0 matches the shared-progress model the rest of
     * this mod uses, and func_global_asm_80709464 is the game's own per-player
     * "restore to full" - it recomputes health from melons, so it stays correct
     * if the melon count later changes. Doing it here also means every area
     * transition revives anyone who died, which is a reasonable co-op default
     * until the Tag Barrel revive lands. */
    {
        u8 i;
        for (i = 0; i < cc_number_of_players && i < 4; i++) {
            if (i != 0) {
                D_global_asm_807FC950[i].melons = D_global_asm_807FC950[0].melons;
            }
            func_global_asm_80709464(i);
        }
    }

    recomp_printf("[ss] arrival shared: map=%d players=%d at %d,%d,%d\n",
        (int)current_map, (int)cc_number_of_players,
        (int)lead->x_position, (int)lead->y_position, (int)lead->z_position);
}


/* --------------------------------------------------------------------------
 * Why Adventure Mode crashed the instant cc_number_of_players went >= 2.
 *
 * func_global_asm_806C7D40 (code_CC800.c:199-201) does:
 *     if (cc_number_of_players >= 2) { spawnActor(ACTOR_UNKNOWN_318, 0); }
 * ACTOR_UNKNOWN_318 (318) is the Kong Battle manager actor. The ROM's actor
 * behaviour table has D_global_asm_8074C0A0[318] = 0x80026094, which is
 * func_multiplayer_80026094 - a function that only exists while the
 * .multiplayer overlay is resident. On an Adventure map it never is
 * (.critter occupies that same vram), so the actor spawns fine and then, on
 * the very first actor tick, the indirect dispatch fails to resolve. The
 * runtime's get_function() responds to an unresolved address with an
 * assert(false) + exit, which surfaces as the 0xC0000409 fastfail we kept
 * seeing one frame after the count was committed.
 *
 * Force-loading the overlay is not an option: besides evicting .critter,
 * that actor's own init calls func_global_asm_806C9AE0, which bzeros all
 * four PlayerProgress records and installs Kong Battle defaults - it would
 * wipe the adventure save state in RAM.
 *
 * So the manager actor simply must not spawn in our splitscreen sessions.
 * Patching spawnActor is much safer than patching the 233-instruction
 * func_global_asm_806C7D40 that contains the call: spawnActor is 11 lines
 * with no struct field access, comfortably smaller than the
 * func_global_asm_806C7C10 replacement above that already works.
 * ------------------------------------------------------------------------ */

extern s32 (*D_global_asm_8074DA30[])(s32*);
extern Actor *gLastSpawnedActor;
extern Actor *gCurrentPlayer; /* also declared further down */
extern u8 D_global_asm_8074D8D4[];
extern s32 func_global_asm_80678050(u16 arg0);

RECOMP_PATCH s32 spawnActor(Actors actorIndex, s32 modelIndex) {
    s32 master_type;

    if (actorIndex == ACTOR_UNKNOWN_318 && s_we_forced_multiplayer) {
        return 0;
    }

    /* Give co-op the FULL adventure pause menu.
     *
     * code_450.c:520-526 picks the pause menu by player count:
     *
     *     if ((cc_number_of_players < 2) && (gameIsInMysteryMenuMinigameMode() == 0)) {
     *         spawnActor(ACTOR_PAUSE_MENU, 0);
     *         global_properties_bitfield |= 0x100000;
     *     } else {
     *         spawnActor(ACTOR_PAUSE_MENU_MYSTERY_MENU, 0);
     *     }
     *
     * so any session with two or more players gets the cut-down minigame menu -
     * Return and Quit Game only - which is right for Kong Battle and a real loss
     * in Adventure, where Save & Exit and Exit Level matter.
     *
     * Redirecting the spawn here is enough because those two actors are each
     * referenced in exactly one place in the whole game: this spawn and the
     * matching teardown at code_450.c:497-502, which looks the actor up by type
     * (see the func_global_asm_8067ADB4 patch below - both halves must agree, or
     * the teardown finds nothing and the pause menu never closes).
     *
     * s_we_forced_multiplayer is only ever set on a whitelisted Adventure map, so
     * this cannot reach a minigame or Kong Battle - which is also why the
     * gameIsInMysteryMenuMinigameMode() half of the original test needs no
     * equivalent here. The 0x100000 store mirrors what the single-player branch
     * does; nothing in the matched source reads it, but matching vanilla costs
     * nothing. */
    /* REVERTED: this used to redirect ACTOR_PAUSE_MENU_MYSTERY_MENU to
     * ACTOR_PAUSE_MENU so co-op got the full adventure pause menu with Save &
     * Exit and Exit Level. It CRASHED the game on pressing Start, so it is off
     * until the cause is understood.
     *
     * The redirect itself was consistent - the teardown lookup was redirected
     * to match, see the func_global_asm_8067ADB4 patch below, which is also
     * disabled - so the crash is something inside the full pause menu that does
     * not hold with cc_number_of_players >= 2. That menu is only ever reached
     * with one player in vanilla, so it is entirely plausible that it indexes
     * something per-player, or sizes something from a single viewport. Worth
     * finding, because Save & Exit and Exit Level are genuinely wanted here -
     * but not worth shipping a crash for. */
#if 0
    if (actorIndex == ACTOR_PAUSE_MENU_MYSTERY_MENU && s_we_forced_multiplayer) {
        actorIndex = ACTOR_PAUSE_MENU;
        global_properties_bitfield |= 0x100000;
    }
#endif

    /* --- original body, verbatim from code_7CA80.c:124-134 --- */
    if (func_global_asm_80678050(actorIndex)) {
        master_type = D_global_asm_8074D8D4[actorIndex];
        if (D_global_asm_8074DA30[master_type](&modelIndex)) {
            /* Plant the warping player on the bananaport sparkle actor.
             *
             * Its behaviour func_global_asm_8069B3FC is what advances the warp
             * state machine, and it used gPlayerPointer - always player 1 - so
             * anyone else warping stalled forever while player 1's machine got
             * pumped instead. The actor carries no owner of its own, so one is
             * recorded here: both spawn sites (code_D78D0.c:2925 and :2979) are
             * inside the warping player's own control state, so gCurrentPlayer
             * is exactly the right player at this instant.
             *
             * unk11C is the Actor parent pointer and is untouched for this
             * actor. It is safe to key on because every actor allocation is
             * zeroed - func_global_asm_80678050 mallocs then calls
             * func_global_asm_80611690 (heap.c:346-355), which zeroes the whole
             * block - so it reads NULL unless set, and the patched behaviour
             * falls back to gPlayerPointer on NULL. That keeps single player and
             * genuine Kong Battle bit-identical. */
            if (actorIndex == ACTOR_BANAPORTER && s_we_forced_multiplayer
                    && gLastSpawnedActor != NULL) {
                gLastSpawnedActor->unk11C = gCurrentPlayer;
            }
            return 1;
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * TEMPORARY diagnostic (remove before release).
 *
 * The host input layer is confirmed working: recompinput reports
 * single_player=0, both slots bound to distinct controllers, and real
 * per-slot input registering. Yet neither Kong responds. This logs what the
 * GAME sees, which splits the remaining possibilities cleanly:
 *   - pads move for port 1 when controller 2 moves  -> host->game handoff is
 *     fine and the break is in per-player actor control
 *   - port 1's pad stays dead                       -> the break is in the
 *     game's own per-port read, upstream of the actors
 * ------------------------------------------------------------------------ */
typedef struct {
    u16 button;
    s8 stick_x;
    s8 stick_y;
    u8 errno_val;
} SsContPad;

extern SsContPad D_global_asm_807ECD10[];
extern u16 newly_pressed_input[];
extern u8 cc_player_index;
extern u8 current_character_index[];

/* object_timer is incremented once per frame by func_global_asm_805FC2B0, the
 * per-frame game update - the reference copy in code_450.c shows
 * `object_timer++` sitting between the controller-read start
 * (func_global_asm_8060A9BC) and the controller-read processing
 * (func_global_asm_8060AC7C). So if object_timer is FROZEN, that entire
 * update is not running, which would explain every symptom at once: dead
 * pads, frozen water, an un-rebuilt sky, and Kongs stuck mid-pose - with
 * audio still playing because it runs independently of this loop.
 *
 * is_cutscene_active selects which per-frame function the outer loop
 * dispatches to (patches/boot_logos_patches.c:331-343). Only the default case
 * calls func_global_asm_805FC2B0; case 5 skips the game update entirely. */
extern Actor *gPlayerPointer;
extern u32 object_timer;
extern u8 is_cutscene_active;
extern u8 D_global_asm_8076A0B1;
extern s8 D_global_asm_80744460;
extern u8 is_autowalking;

/* Transition request state, so the log can distinguish "the loading zone never
 * fired" from "it fired and something vetoed it". next_map/next_exit are written
 * only by func_global_asm_805FF378 (code_3C10.c:370-371) and its sibling, which
 * also sets D_global_asm_8076A0B1 bit 0x1 - so if bit 0x1 never appears, nothing
 * ever requested a transition in the first place. */
extern Maps next_map;
extern s32 next_exit;

/* Per-player save records - FOUR of them, one per player (variables.h:45), which
 * is right for Kong Battle and wrong for Adventure co-op. Logging record 0
 * against record 1 shows directly whether players 2..N are reading a blank save,
 * which would explain a Tag Barrel full of question marks and any progress-gated
 * door refusing to open. The outer index is the PLAYER; the inner
 * character_progress[] index is the Kong. */
extern PlayerProgress D_global_asm_807FC950[4];

/* Bit 0x10 of D_global_asm_8076A0B1 means "cutscene letterbox / camera pan in
 * progress", and the input processor suppresses all gameplay input while it is
 * set (it tests D_global_asm_8076A0B1 & 0x11, then zeroes the pad's buttons
 * and stick). The map load clears it (code_450.c:1003, `&= 0xFFCF`), cutscene
 * starts set it (code_201B0.c:333/345/567), and the cutscene END function
 * func_global_asm_8061D4E4 (code_201B0.c:758-768) is what clears it again -
 * but only `if (is_cutscene_active == 1)`.
 *
 * The autowalk starter sets it too: func_global_asm_806F386C does
 * `is_autowalking = 3; D_global_asm_8076A0B1 |= 0x10;` in the same breath
 * (code_F56F0.c:931-932). THAT is why the probe showed mapstate=0x1C with
 * is_cutscene_active == 0 - a cancelled autowalk left its half of the state
 * behind, with no cutscene running to ever clear it, so input stayed
 * suppressed. The fix is to release the bit together with the walk that set
 * it (see below), NOT to clear it whenever no cutscene is active.
 *
 * Clearing it unconditionally is actively harmful, and was the cause of the
 * cutscene glitches: bit 0x10 is half of the game's universal
 * "cutscene/camera sequence in progress" predicate,
 *
 *     u8 func_global_asm_8061CB50(void) {
 *         return (is_cutscene_active == 1) || (D_global_asm_8076A0B1 & 0x10);
 *     }                                              (code_201B0.c:500-502)
 *
 * which around forty call sites across the boss, critter and gameplay code
 * consult. Scripted camera sequences set bit 0x10 WITHOUT setting
 * is_cutscene_active, so a blanket `if (is_cutscene_active == 0) clear 0x10`
 * makes every one of them report "finished" one frame after it starts - which
 * lets its owner re-trigger it (the cutscene firing twice) and leaves the
 * camera wedged mid-pan (the cutscene appearing to freeze). */
#define SPLITSCREEN_MAPSTATE_LETTERBOX_BITS 0x30

/* Bit 0x400 of global_properties_bitfield is the "an autowalk owns the player,
 * ignore loading zones" lockout. Every map-changing loading-zone message type
 * is wrapped in `if (!(global_properties_bitfield & 0x400))` by the live
 * loading-zone controller (patches/patches_lightning.c:202/219/225/241/252/259).
 *
 * It is set by the two autowalk starters (code_F56F0.c:985 and :1013) and
 * cleared in exactly one place: func_global_asm_806C90C4 (code_CC800.c:530),
 * which runs once per player during the map-load spawn loop and does
 * clear-then-maybe-set - it clears 0x400 and then, for an exit whose
 * has_autowalk == 1, calls func_global_asm_806F39E8, which sets it again
 * (code_CC800.c:549-551).
 *
 * With one player only exit `next_exit` is ever consulted. With N players the
 * spawn loop walks exit indices next_exit .. next_exit+N-1 (code_CC800.c:141,
 * `func_global_asm_806C850C(arg0++, i)`), so if the LAST index happens to be an
 * autowalk exit the latch is left set with no player after it to clear it - and
 * then every loading zone on the map is inert for the whole visit. That is the
 * "can't enter other areas from DK Isles" symptom. Cancelling the autowalk was
 * never enough on its own, because the cancel did not touch this latch. */
#define SPLITSCREEN_LOADING_ZONE_LOCKOUT_BIT 0x400

static void splitscreen_charselect_input(void);

/* ==========================================================================
 * Same Kong twice -> alternate colours, the way Monkey Smash does it.
 * ==========================================================================
 *
 * The renderer half already runs in Adventure splitscreen. func_global_asm_8068A508 (base
 * patch, patches/patches_interpolation.c:500; vanilla code_8F050.c:72-126) is called every frame
 * from the main loop and, gated ONLY on cc_number_of_players >= 2, applies colour slot
 * D_global_asm_807552F4[PaaD->unk1A4] to every Kong actor through func_global_asm_8068A404
 * (texture-animation frame on actor->unk158; reloads the model file when actor->unk4C == 0).
 * PaaD->unk1A4 is the player index (func_global_asm_8067B100 derives cc_player_index from it).
 *
 * What Adventure lacks is the VALUE. Only Kong Battle's character select writes
 * D_global_asm_807552F4[n] (inside the unmatched func_menu_8002ADC8, RecompiledFuncs/funcs_75.c
 * ~15830-15880: the lowest free slot per Kong, so the first player on a Kong gets 0 = normal and
 * a second gets 1..3). Its ROM default is all zeros, so Adventure players always looked
 * identical - or, latent bug, inherited whatever colours the last Kong Battle left behind.
 *
 * So assign it here with the menu's rule, by seniority: whoever has been that Kong longest keeps
 * slot 0 and the newcomer gets the next free slot. Recomputed every frame because the applier
 * reads it every frame and repairs itself after a model swap (806C8F8C -> 806136B4 ->
 * 80613794(actor, 1) frees and zeroes unk4C, so the next 8068A508 reloads and re-colours) - which
 * means a Tag Barrel swap needs no call of its own, and when a clash ends the remaining player
 * drops back to 0 automatically. 0 (not -1) is "normal": -1 makes 8068A508 skip the update and
 * leave the old frame on screen.
 *
 * Only in a session the mod forced into splitscreen: a real Kong Battle keeps its menu's values.
 * Index 5 is Krusha (2026-11-27): the applier's table D_global_asm_80750100 is keyed by actor type
 * and has a row for actor 7 (model 0xDB) - read from the ROM - so he takes slots like a Kong.
 * 6/7 (Rambi / Enguarde transforms, actors 8/9) have no row and are ignored. */
extern s32 D_global_asm_807552F4[];

static u8 s_col_active = 0;
static u8 s_col_kong[MAX_SPLITSCREEN_PLAYERS];
static u32 s_col_since[MAX_SPLITSCREEN_PLAYERS];
static u32 s_col_clock = 0;

static void splitscreen_assign_kong_colours(void) {
    u8 n, i, j, k;
    u8 taken[8][4];
    u8 visited[MAX_SPLITSCREEN_PLAYERS];

    if (!s_we_forced_multiplayer || cc_number_of_players < 2 || character_change_array == NULL) {
        s_col_active = 0;
        return;
    }
    n = (cc_number_of_players > MAX_SPLITSCREEN_PLAYERS) ? MAX_SPLITSCREEN_PLAYERS : cc_number_of_players;
    s_col_clock++;
    if (!s_col_active) {
        /* First frame of a forced session: clear any Kong Battle leftovers. */
        s_col_active = 1;
        for (i = 0; i < 4; i++) {
            D_global_asm_807552F4[i] = 0;
        }
        for (i = 0; i < MAX_SPLITSCREEN_PLAYERS; i++) {
            s_col_kong[i] = 0xFF;
            s_col_since[i] = 0;
        }
    }
    for (i = 0; i < n; i++) {
        if (current_character_index[i] != s_col_kong[i]) {
            s_col_kong[i] = current_character_index[i];
            s_col_since[i] = s_col_clock;
        }
    }
    for (i = 0; i < 8; i++) {
        for (j = 0; j < 4; j++) {
            taken[i][j] = 0;
        }
    }
    for (i = 0; i < MAX_SPLITSCREEN_PLAYERS; i++) {
        visited[i] = 0;
    }
    /* Visit players oldest-first (ties by index) so seniority decides who keeps slot 0. */
    for (k = 0; k < n; k++) {
        u8 best = 0xFF;
        u8 kong;
        s32 slot = 0;
        for (i = 0; i < n; i++) {
            if (visited[i]) {
                continue;
            }
            if (best == 0xFF || s_col_since[i] < s_col_since[best]) {
                best = i;
            }
        }
        if (best == 0xFF) {
            break;
        }
        visited[best] = 1;
        kong = s_col_kong[best];
        if (kong <= KONG_KRUSHA) {
            while (slot < 3 && taken[kong][slot]) {
                slot++;
            }
            taken[kong][slot] = 1;
        }
        if (D_global_asm_807552F4[best] != slot) {
            D_global_asm_807552F4[best] = slot;
            ss_telemetry_event(best, "kongcol", "kong", (s32)kong, "slot", slot);
        }
    }
}

/* Per-player ammo, logged on change (2026-11-01). The user saw "bullets tied to
 * player 1"; the code says spending and pickups are per player, and the one
 * capture showed player 2 simply never had any. This records every change with
 * the player it landed on, so a pickup credited to the wrong player is visible
 * at once. Gated on cc_number_of_players >= 2 so Kong Battle logs the same
 * records for comparison. */
static void ss_ammo_probe(void) {
    static s16 s_std[4] = { -1, -1, -1, -1 };
    static s16 s_hom[4] = { -1, -1, -1, -1 };
    u8 i;

    if (cc_number_of_players < 2) {
        return;
    }
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        s16 std = (s16)D_global_asm_807FC950[i].standardAmmo;
        s16 hom = (s16)D_global_asm_807FC950[i].homingAmmo;
        if (std != s_std[i] || hom != s_hom[i]) {
            recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=ammo std=%d hom=%d was=%d,%d\n",
                (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)i,
                (int)std, (int)hom, (int)s_std[i], (int)s_hom[i]);
            s_std[i] = std;
            s_hom[i] = hom;
        }
    }
}

/* Where collected bananas land (2026-11-01). Players 2-4's coloured and golden banana counters
 * pointed into their own unsaved PlayerProgress records; a us.toml hook on
 * func_global_asm_806F833C now repoints them at record 0, the shared save. This logs, on change,
 * this level's coloured bananas (all five Kongs) in record 0 and in records 1-3, plus the bananas
 * fed to Troff 'n' Scoff (record 0): fed rises when the hippo eats. Gated on two or more players.
 * Since 2026-11-28, records 1-3 are a per-frame copy of record 0 in Adventure co-op
 * (ss_coop_progress_share, which runs after this probe), so rec1-3 now trail rec0 by one frame
 * instead of staying 0, and only rec0 and fed trigger a line. A pickup that lands in records 1-3 is
 * reported by ev=recleak instead. */
extern u8 getLevelIndex(u8 map, u8 arg1);
extern u8 D_global_asm_8076A0AB;
static void ss_banana_probe(void) {
    static s32 s_last[5] = { -1, -1, -1, -1, -1 };
    s32 now[5];
    u8 lvl, r, k;
    u8 changed = 0;

    if (cc_number_of_players < 2) {
        return;
    }
    lvl = getLevelIndex(D_global_asm_8076A0AB, 1);
    if (lvl >= 14) {
        return;
    }
    for (r = 0; r < 4; r++) {
        now[r] = 0;
        for (k = 0; k < 5; k++) {
            now[r] += D_global_asm_807FC950[r].character_progress[k].coloured_bananas[lvl];
        }
    }
    now[4] = 0;
    for (k = 0; k < 5; k++) {
        now[4] += D_global_asm_807FC950[0].character_progress[k].coloured_bananas_fed_to_tns[lvl];
    }
    for (r = 0; r < 5; r++) {
        if (now[r] != s_last[r]) {
            if ((r == 0) || (r == 4)) {   /* rec0 and fed; rec1-3 just follow rec0 (see above) */
                changed = 1;
            }
            s_last[r] = now[r];
        }
    }
    if (changed) {
        recomp_printf("[SS] t=%d m=%d np=%d p=* ev=bananas lvl=%d rec0=%d rec1=%d rec2=%d rec3=%d fed=%d\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)lvl,
            (int)now[0], (int)now[1], (int)now[2], (int)now[3], (int)now[4]);
    }
}

/* Krusha's progress record mirrors Chunky's (Adventure co-op, 2026-11-27).
 *
 * Krusha (current_character_index 5) is Chunky's double: same bananas, coins, moves, ammo. The us.toml
 * identity hooks send the main progress paths (806C8DE0, the barrel gate, flags) to character_progress[4],
 * but ~15 sites index character_progress[current_character_index[...]] directly (D_807FD568 in the
 * 8067B100 patch, the weapon gates in 806F6644, Troff 'n' Scoff 806BE09C, the prop-script banana gate
 * 8064F358, the pause screens) and would read or write record 5, which is never saved (saveFile.c:893
 * and :943 loop kongIndex < 5). Rather than hook each one, record 5 is kept a copy of record 4: once a
 * frame, whatever changed in record 5 since the last copy (a delta per field, so a pickup, a spend or a
 * bit set all carry over) is added to record 4, then record 4 is copied back into record 5. Chunky and
 * Krusha are never in play together, so the two records are not written for different events in the
 * same frame. Record 0 only: in Adventure co-op every player reads and writes record 0 (8067B100 patch,
 * changeCollectableCount patch).
 *
 * Disarmed (no fold, just re-copied) whenever this is not Adventure splitscreen, and whenever record 5
 * reads all-zero while the shadow does not: that is a reload/bzero of the progress block, and folding
 * it would subtract the old totals from Chunky's freshly loaded record. */
extern int gameIsInAdventureMode(void); /* same declaration as further down this file (:1779) */
static u8 s_kr_armed = 0;
static u8 s_kr_shadow_b[6];
static u16 s_kr_shadow_h[44];
static void ss_krusha_progress_mirror(void) {
    u8 *b4, *b5;
    u16 *h4, *h5;
    s32 i;
    u8 zero5 = 1, zeroS = 1;

    if (!s_we_forced_multiplayer || (cc_number_of_players < 2) || !gameIsInAdventureMode()) {
        s_kr_armed = 0;
        return;
    }
    /* CharacterProgress (structs.h:152): u8 moves..unk5 at 0x0-0x5, then 44 u16 (coins,
     * instrument_ammo, coloured_bananas[14], fed_to_tns[14], golden_bananas[14]); stride 0x5E. */
    b4 = (u8 *)&D_global_asm_807FC950[0].character_progress[4];
    b5 = (u8 *)&D_global_asm_807FC950[0].character_progress[5];
    h4 = (u16 *)(b4 + 6);
    h5 = (u16 *)(b5 + 6);
    for (i = 0; i < 6; i++) {
        if (b5[i]) zero5 = 0;
        if (s_kr_shadow_b[i]) zeroS = 0;
    }
    for (i = 0; i < 44; i++) {
        if (h5[i]) zero5 = 0;
        if (s_kr_shadow_h[i]) zeroS = 0;
    }
    if (s_kr_armed && !(zero5 && !zeroS)) {
        for (i = 0; i < 6; i++) {
            b4[i] = (u8)(b4[i] + (u8)(b5[i] - s_kr_shadow_b[i]));
        }
        for (i = 0; i < 44; i++) {
            h4[i] = (u16)(h4[i] + (u16)(h5[i] - s_kr_shadow_h[i]));
        }
    }
    for (i = 0; i < 6; i++) {
        b5[i] = b4[i];
        s_kr_shadow_b[i] = b4[i];
    }
    for (i = 0; i < 44; i++) {
        h5[i] = h4[i];
        s_kr_shadow_h[i] = h4[i];
    }
    s_kr_armed = 1;
}

/* Records 1-3 share record 0's progress in Adventure co-op (2026-11-28).
 *
 * PlayerProgress D_global_asm_807FC950[4] has one record per PLAYER. In Adventure only record 0 is
 * loaded and saved; records 1-3 are zeroed and never filled, and the 8067B100 patch below repoints
 * only the live pointer D_global_asm_807FD568 at record 0. Vanilla code that indexes
 * D_global_asm_807FC950[player] DIRECTLY therefore gave players 2-4 an empty record. Found by the
 * Krusha review: 806E4740 reads moves from record cc_player_index, so as player 2-4 Diddy had no
 * Chimpy Charge, Lanky no B move, and Chunky and Krusha no Primate Punch. A multiplier scan of
 * RecompiledFuncs (every index with a coefficient that is a multiple of 0x306 added onto a
 * PlayerProgress base) then found the rest. They are listed in us.toml, "Per-player progress
 * records in Adventure co-op": Tiny's moves, the collectable weapon gates, a prop-script moves
 * condition, the golden-banana count, the ammo-belt / instrument caps and the per-player HUD.
 *
 * Rather than one hook per read, character_progress (moves, Simian Slam, weapon, ammo belt,
 * instrument, coins, instrument energy, bananas, fed bananas, golden bananas: bytes 0-0x233) of
 * records 1-3 is overwritten with record 0's at every frame top. That also covers any reader the
 * scan cannot see, such as one through a stored pointer. Nothing is folded back. The one live
 * per-player WRITER, the rainbow coin (806F54E0), is pointed at record 0 by a us.toml hook. A fold
 * would also let an unexpected writer reach the save. Instead the copy first compares each record
 * with what it wrote last frame and logs any difference as ev=recleak - a per-player write that
 * the copy is about to discard - so a writer the scan missed shows up in the next play-test. A
 * record that reads all-zero was reset by the game, not written, and is not reported.
 * Runs after ss_krusha_progress_mirror, so record 0's Krusha entry is already settled. Health,
 * melons, ammo, oranges, crystals and film (0x2F0 on) are per player on purpose and are left alone.
 * Same gate as the mirror: off in single player and Kong Battle, whose records really are per
 * player. Stack-trivial: the shadow is static, and the loop is u16 because the 0x306 stride leaves
 * records 1 and 3 only 2-byte aligned. */
#define SS_CP_HALVES (0x234 / 2)
static u8 s_share_armed = 0;
static u16 s_share_shadow[SS_CP_HALVES];
static u16 s_share_leak_logs = 0;
static void ss_coop_progress_share(void) {
    u16 *r0, *rp;
    s32 p, i, diffs, first;
    u8 zero;

    if (!s_we_forced_multiplayer || (cc_number_of_players < 2) || !gameIsInAdventureMode()) {
        s_share_armed = 0;
        return;
    }
    r0 = (u16 *)&D_global_asm_807FC950[0].character_progress[0];
    for (p = 1; p < 4; p++) {
        rp = (u16 *)&D_global_asm_807FC950[p].character_progress[0];
        if (s_share_armed) {
            diffs = 0;
            first = -1;
            zero = 1;
            for (i = 0; i < SS_CP_HALVES; i++) {
                if (rp[i] != 0) {
                    zero = 0;
                }
                if (rp[i] != s_share_shadow[i]) {
                    if (first < 0) {
                        first = i;
                    }
                    diffs++;
                }
            }
            if ((diffs != 0) && !zero && (s_share_leak_logs < 64)) {
                s_share_leak_logs++;
                recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=recleak off=0x%X was=%d now=%d n=%d\n",
                    (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)p,
                    (int)(first * 2), (int)s_share_shadow[first], (int)rp[first], (int)diffs);
            }
        }
        for (i = 0; i < SS_CP_HALVES; i++) {
            rp[i] = r0[i];
        }
    }
    for (i = 0; i < SS_CP_HALVES; i++) {
        s_share_shadow[i] = r0[i];
    }
    if (!s_share_armed) {
        /* Liveness, once per arming (each co-op map stretch): without it, "no recleak" could just
         * mean the copy never ran (CLAUDE.md rule 4). ss_logcheck.py reports recleak against it. */
        recomp_printf("[SS] t=%d m=%d np=%d p=* ev=recshare\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players);
    }
    s_share_armed = 1;
}

RECOMP_CALLBACK("*", "dk64recomp_every_frame") void splitscreen_input_probe(void) {
    static u16 s_frames = 0;
    static u16 s_btn_seen[4] = { 0, 0, 0, 0 };
    static u16 s_np_seen[4] = { 0, 0, 0, 0 };

    /* Runs on the main menu, where the player count is still 1, so it has to
     * come before the early-out below. */
    splitscreen_charselect_input();
    ss_ammo_probe();
    ss_banana_probe();
    ss_krusha_progress_mirror();
    ss_coop_progress_share();   /* after the mirror: records 1-3 get record 0 with Krusha's entry settled */
    /* Tag Barrel Krusha slot (2026-11-27): the host predicate ss_krusha_slot_open (recomp_api.cpp)
     * needs to know whether Krusha is unlocked - GLOBALFLAG_KRUSHA_MENU, 15 fairies - and a us.toml
     * hook cannot call isFlagSet mid-function without saving the whole register context, so the
     * mod publishes it here once a frame, at the frame top, before any barrel ticks. The batch's
     * spec added the import but left the call site open; without this call the slot stays locked
     * (the host defaults to "not unlocked", which is the safe side). */
    recomp_ss_set_krusha_unlocked(isFlagSet(FLAG_KRUSHA_AVAILABLE, FLAG_TYPE_GLOBAL) ? 1 : 0);

    /* Telemetry samples FIRST, and deliberately before the early-out below.
     *
     * Before, because everything after this point is the mod correcting game
     * state; sampling first is what makes the log a record of what the GAME
     * produced rather than of what we already fixed.
     *
     * Before the early-out, because a single-player run is the reference the
     * multiplayer run gets compared against - tools/ss_logcheck.py diffs a 1P
     * capture against each player of a 2P capture to answer "does this behave
     * the way it did before we changed anything?". No 1P sampling, no baseline.
     *
     * See src/ss_telemetry.h for the record format and the invariant table. */
    ss_telemetry_set_adventure(s_we_forced_multiplayer);
    ss_telemetry_frame();

    if (cc_number_of_players < 2) {
        return;
    }

    /* Cancel the scripted autowalk.
     *
     * On arriving at a level the game can start an "autowalk"
     * (func_global_asm_806F386C, mirrored by the RECOMP_PATCH at
     * patches/patches_interpolation.c:1474): a cutscene that walks ONE Kong
     * along a scripted path. It sets is_autowalking = 3, which makes the
     * per-frame input read (func_global_asm_8060AC7C's switch on
     * is_autowalking, code_F600.c:179-198) route controller data into
     * D_global_asm_807ECDF4 instead of D_global_asm_807ECD10 - so the pads
     * gameplay reads are deliberately left untouched while the script drives
     * the Kong.
     *
     * In splitscreen it never ends, and it accounts for every symptom we saw:
     * one Kong walking forever on its scripted path, the other standing still
     * (the script drives a single actor, D_global_asm_807FD710), both
     * controllers dead, and the gameplay pads frozen at whatever they held
     * when the map loaded. Its tick/end code is unmatched assembly so there
     * is no C to inspect for why it never completes.
     *
     * An autowalk is a single-Kong scripted intro and has no meaning with
     * several players, so cancel it outright - the same reasoning as skipping
     * the Kong Battle manager actor. */
    if (s_we_forced_multiplayer && is_autowalking != 0) {
        recomp_printf("[ss] cancelling autowalk (was %d) for splitscreen\n", (int)is_autowalking);
        is_autowalking = 0;
        /* Release the rest of the state func_global_asm_806F386C set alongside
         * is_autowalking, in the same place, so the cancel is symmetric with the
         * start. Doing it HERE rather than on every frame is what keeps
         * func_global_asm_8061CB50 honest for real camera sequences - see the
         * long note on SPLITSCREEN_MAPSTATE_LETTERBOX_BITS above. */
        D_global_asm_8076A0B1 &= ~SPLITSCREEN_MAPSTATE_LETTERBOX_BITS;
        global_properties_bitfield &= ~SPLITSCREEN_LOADING_ZONE_LOCKOUT_BIT;
    }

    /* Safety net for the loading-zone lockout. The paired release above handles
     * the autowalks we actually catch, but the latch can also be left set by an
     * autowalk that ended on its own (see the note on the bit above), and there
     * is then nothing left to clear it. Since we cancel every autowalk in a
     * forced-splitscreen session, the bit has no legitimate reason to be set
     * here at all.
     *
     * The `& 1` guard matters: bit 0 of D_global_asm_8076A0B1 is "map change
     * pending", set by func_global_asm_805FF378 (code_3C10.c:368) and cleared by
     * the map load (code_450.c:1132). Honouring the lockout while a transition
     * is in flight keeps vanilla's one-shot protection against a second loading
     * zone firing mid-fade; we only re-arm once nothing is pending. */
    if (s_we_forced_multiplayer && !(D_global_asm_8076A0B1 & 1)) {
        global_properties_bitfield &= ~SPLITSCREEN_LOADING_ZONE_LOCKOUT_BIT;
    }

    /* Shared-pad diagnostic.
     *
     * D_global_asm_807FBB70 is a SINGLE GlobalASMStruct35 - one record for the
     * whole game, not one per player - and func_global_asm_806E56EC reads the
     * pad out of it while using cc_player_index only for setAction. That is why
     * player 1 pressing Z on a bananaport walked into Beaver Brawl: player 2 was
     * standing on the Beaver Brawl pad, so the shared record held THAT pad, and
     * player 1's button press consumed it. It is almost certainly also why
     * player 2 cannot warp - when player 2 presses Z the record may hold player
     * 1's pad, or nothing.
     *
     * unk14 is the pad type, and it decides which warp path runs
     * (code_E4090.c:1763): type 9 -> setAction(0x1E), types 5 and 3 ->
     * setAction(0x1C)/(0x1D). Those are different control states, and only some
     * of them wait on the ACTOR_BANAPORTER sparkle. So this also answers whether
     * Kong Battle works because its pads are a different type rather than
     * because it has different code - it does not have different code, both
     * modes go through this same function.
     *
     * Logged whenever the record is occupied, so stepping on a pad is visible
     * even without pressing anything. */
    /* Gated on the PLAYER COUNT, not on s_we_forced_multiplayer, so Kong
     * Battle produces these lines too. Kong Battle warps work, so it is the
     * reference case; instrumenting only the broken side made the two
     * impossible to compare. "mode" distinguishes them: 1 = this mod forced
     * splitscreen on an Adventure map, 0 = the engine asked for multiplayer
     * itself, i.e. Kong Battle. */
    if (cc_number_of_players >= 2 && D_global_asm_807FBB70.unk2 != 0) {
        static u8 s_pad_last_type = 0xFF;
        if (D_global_asm_807FBB70.unk14 != s_pad_last_type) {
            s_pad_last_type = D_global_asm_807FBB70.unk14;
            recomp_printf("[pad] mode=%d map=%d occupied: unk2=%d type=%d | p0 state=%d | p1 state=%d\n",
                (int)s_we_forced_multiplayer, (int)current_map,
                (int)D_global_asm_807FBB70.unk2, (int)D_global_asm_807FBB70.unk14,
                (int)(character_change_array[0].playerPointer
                      ? character_change_array[0].playerPointer->control_state : -1),
                (int)((cc_number_of_players > 1 && character_change_array[1].playerPointer)
                      ? character_change_array[1].playerPointer->control_state : -1));
        }
    }

    /* Bananaport warp diagnostic.
     *
     * The warp is a player control state whose waiting cases are advanced by the
     * ACTOR_BANAPORTER sparkle actor. The actor used to pump gPlayerPointer -
     * always player 1 - so anyone else stalled; the fix plants the warping
     * player in the actor's unk11C at spawn and the patched behaviour uses it.
     * Player 2 still cannot warp, so this reports the whole chain while a
     * banaporter exists:
     *   owner=0        -> the plant is not happening (spawnActor path)
     *   owner set, actor_prog stuck at 0 -> the actor itself is never advanced
     *     past its own case 0, which nothing in its behaviour does; something
     *     else must drive it, and that is where to look next
     *   owner set, actor advancing, player_prog stuck -> the increment is
     *     landing on the wrong actor
     * Only logs while a banaporter is alive, so it is quiet otherwise. */
    /* Also ungated, for the same reason: this is the probe that shows what the
     * sparkle actor does in the WORKING case. */
    if (cc_number_of_players >= 2) {
        u16 ai;
        for (ai = 0; ai < D_global_asm_807FBB34; ai++) {
            Actor *a = D_global_asm_807FB930[ai].unk0;
            if (a != NULL && a->unk58 == ACTOR_BANAPORTER) {
                Actor *p0 = character_change_array[0].playerPointer;
                Actor *p1 = (cc_number_of_players > 1)
                    ? character_change_array[1].playerPointer : NULL;
                recomp_printf("[warp] mode=%d map=%d padtype=%d actor_prog=%d owner=%d | p0 state=%d prog=%d | p1 state=%d prog=%d\n",
                    (int)s_we_forced_multiplayer, (int)current_map,
                    (int)D_global_asm_807FBB70.unk14,
                    (int)a->control_state_progress,
                    (int)(a->unk11C == NULL ? 0
                          : (a->unk11C == p0 ? 1 : (a->unk11C == p1 ? 2 : 9))),
                    (int)(p0 ? p0->control_state : -1),
                    (int)(p0 ? p0->control_state_progress : -1),
                    (int)(p1 ? p1->control_state : -1),
                    (int)(p1 ? p1->control_state_progress : -1));
                break;
            }
        }
    }

    /* Snapshot the live Kongs so a map transition can preserve them rather than
     * reassigning from the unlocked list - see splitscreen_decide_player_count.
     * Only sampled while a forced-splitscreen session is actually running, so a
     * shop's single-Kong map cannot overwrite it. Nor on a co-op boss map (2026-12-08):
     * everyone there is the boss Kong, and the snapshot must still hold each player's own
     * Kong when the fight ends, so they come back out as who they went in as. */
    if (s_we_forced_multiplayer && cc_number_of_players >= 2 && !map_is_coop_single_kong(current_map)) {
        u8 i;
        for (i = 0; i < cc_number_of_players && i < MAX_SPLITSCREEN_PLAYERS; i++) {
            u8 c = current_character_index[i];
            /* Krusha (2026-11-27): 0-4 and KONG_KRUSHA (5) are player characters and are recorded.
             * 6/7 are a Rambi/Enguarde transform in progress (code_CC800.c:449-461 maps them back
             * through PaaD->unk1EE): keep what this slot recorded before the transform, or 0xFF if
             * it has no record yet, which splitscreen_snapshot_valid refuses. Previously 6/7 were
             * recorded and would have been restored as a transform on the next map. */
            if (c <= KONG_KRUSHA) {
                s_kong_snapshot[i] = c;
            } else if (i >= s_kong_snapshot_count) {
                s_kong_snapshot[i] = 0xFF;
            }
        }
        s_kong_snapshot_count = (cc_number_of_players > MAX_SPLITSCREEN_PLAYERS)
            ? MAX_SPLITSCREEN_PLAYERS : cc_number_of_players;
    }

    splitscreen_assign_kong_colours();

    /* Keep the host-side controller bindings honest when pads come and go.
     *
     * What CANNOT be done mid-map, and why: cc_number_of_players is written in
     * exactly one place, once per map load (code_CC800.c:82), and
     * character_change_array is malloc'd for precisely that many entries a few
     * calls later (code_CC800.c:135), with the on-screen viewport count derived
     * from it. Lowering or raising the count while a map is live would mean
     * reallocating that array, respawning every player actor and rebuilding the
     * viewports - which is a map load. So the ACTIVE PLAYER COUNT necessarily
     * re-evaluates at the next map load, where splitscreen_decide_player_count()
     * already caps it by recomp_get_effective_player_count().
     *
     * What can be fixed immediately is the binding. If a pad is unplugged, its
     * host slot goes unassigned, and an unassigned slot falls back to input
     * profile 0 - the KEYBOARD profile - so that Kong would suddenly answer to
     * the keyboard instead of going inert.
     *
     * 2026-11-25: this used to re-run recomp_set_splitscreen_player_count(pads
     * left), which made it worse. With one pad left, count 1 switches the host
     * back to single-player merge mode, so the remaining pad drove EVERY Kong
     * until the next map load. With 3-4 players, the fresh assignment hands the
     * surviving pads to slots 0..n-1 in detection order, so a player could
     * suddenly be steering someone else's Kong. recomp_splitscreen_refresh_
     * controllers keeps each surviving pad on its own slot, leaves the dropped
     * player's Kong idle, and puts a reconnected pad back in the idle slot. It
     * is capped at the number of Kongs that currently exist, so we never bind
     * past them. */
    {
        static s32 s_last_controller_count = -1;
        s32 now = recomp_get_effective_player_count();

        if (s_last_controller_count < 0) {
            s_last_controller_count = now;
        }
        else if (now != s_last_controller_count) {
            recomp_printf("[ss] controllers %d -> %d; refreshing bindings in place. Active player count stays %d until the next map load.\n",
                (int)s_last_controller_count, (int)now, (int)cc_number_of_players);
            /* Capped at the Kongs that exist, not at the pads left: the dropped
             * player's slot must stay reserved so their pad comes back to the same
             * Kong. */
            recomp_splitscreen_refresh_controllers((s32)cc_number_of_players);
            s_last_controller_count = now;
        }
    }

    /* Catch the exact frame a Kong swap lands, and report WHICH player slot it
     * landed on together with cc_player_index at that instant.
     *
     * The Tag Barrel only lets one player swap, and the observed pattern was
     * player 2's Kong changing (kongs=0,1 -> 0,3 -> 0,2) while player 1's never
     * did. The obvious suspect was the barrel writing
     * current_character_index[cc_player_index] with a stale index - the render
     * loop leaves cc_player_index at cc_number_of_players-1, which would always
     * be player 2 in a 2-player game. But the one matched writer found so far,
     * func_global_asm_806AA304, stores to current_character_index[0] with no
     * index at all (sb $t9, -0x1884($at), at = 0x80750000 -> 0x8074E77C), which
     * is the opposite of the symptom. The real writer is in unmatched code, so
     * rather than reverse-engineer it, log the swap as it happens: the slot that
     * changes plus cc_player_index at that moment says whether the index is
     * stale, hardcoded, or simply belongs to the wrong player. Firing only on
     * change keeps this quiet - a swap is a once-in-a-while event. */
    {
        static u8 s_prev_kong[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
        u8 ki;
        for (ki = 0; ki < 4; ki++) {
            if (s_prev_kong[ki] != current_character_index[ki]) {
                if (s_prev_kong[ki] != 0xFF) {
                    recomp_printf("[kongswap] slot %d: %d -> %d | cc_player_index=%d players=%d map=%d control_state=%d\n",
                        (int)ki, (int)s_prev_kong[ki], (int)current_character_index[ki],
                        (int)cc_player_index, (int)cc_number_of_players, (int)current_map,
                        (int)(character_change_array != NULL && character_change_array[ki].playerPointer != NULL
                              ? character_change_array[ki].playerPointer->control_state : -1));
                }
                s_prev_kong[ki] = current_character_index[ki];
            }
        }
    }

    /* Accumulate button and newly-pressed state across EVERY frame, per port.
     *
     * Sampling these once every 60 frames is useless for newly_pressed_input:
     * it is an edge, nonzero for exactly one frame per press, so a 1-in-60
     * sample essentially never catches one and always reads 0000. That reads as
     * "player 2's buttons never register" whether or not they do - a trap worth
     * naming, because an earlier round of this investigation drew exactly that
     * wrong conclusion from exactly this log.
     *
     * ORing every frame and reporting the union once a second gives a sound
     * answer. What it settles: camera rotation for player N reads
     * D_global_asm_807FD610[N].unk2C, which comes from
     * character_change_array[N].new_controller_inputs, and that is
     * &newly_pressed_input[N] (code_CC800.c:181). So if np_seen[1] stays 0000
     * while btn_seen[1] shows the camera buttons, the edge detection is not
     * running for port 1 and that is why player 2 cannot turn the camera. If
     * np_seen[1] does show those bits, the break is downstream in the camera
     * code instead. */
    {
        u8 pi;
        for (pi = 0; pi < 4; pi++) {
            s_btn_seen[pi] |= D_global_asm_807ECD10[pi].button;
            s_np_seen[pi] |= newly_pressed_input[pi];
        }
    }

    s_frames++;
    if ((s_frames % 60) != 0) {
        return;
    }

    recomp_printf("[probe] frame_timer=%d cutscene=%d mapstate=%02X spin=%d autowalk=%d | players=%d cc_player_index=%d kongs=%d,%d | pad0 btn=%04X x=%d y=%d np=%04X | pad1 btn=%04X x=%d y=%d np=%04X\n",
        (int)object_timer, (int)is_cutscene_active,
        (unsigned)D_global_asm_8076A0B1, (int)D_global_asm_80744460,
        (int)is_autowalking,
        (int)cc_number_of_players, (int)cc_player_index,
        (int)current_character_index[0], (int)current_character_index[1],
        (unsigned)D_global_asm_807ECD10[0].button,
        (int)D_global_asm_807ECD10[0].stick_x, (int)D_global_asm_807ECD10[0].stick_y,
        (unsigned)newly_pressed_input[0],
        (unsigned)D_global_asm_807ECD10[1].button,
        (int)D_global_asm_807ECD10[1].stick_x, (int)D_global_asm_807ECD10[1].stick_y,
        (unsigned)newly_pressed_input[1]);

    /* Sprite scale and per-viewport draw culling are both computed from
     * character_change_array[cc_player_index].unk21C/220/224 (see
     * patches/patches_matrix.c:284-286 and patches/patches_draw.c). That triple
     * is a copy of the same entry look_at_eye_* made by
     * func_global_asm_806C9D20(CaaD->unkFB), called once per camera from the
     * camera actor update (code_8F4B0.c:676). Each player does get its own
     * ACTOR_CAMERA (code_CC800.c:281, inside the per-player spawn), and the
     * spawn loop initialises unk21C/220/224 to 100.0 (code_CC800.c:151).
     *
     * So this line separates the two candidate explanations for the giant
     * mis-scaled objects and the tag barrel showing as only its sparkle:
     *   eye_* correct per player but cull_* stuck near 100,100,100 for a
     *     viewport -> func_global_asm_806C9D20 is not running for that camera,
     *     i.e. every camera reports the same unkFB, so only one entry updates.
     *   both correct per player -> the copy is fine and the fault is downstream
     *     in how the distance is used.
     * Printed as integers; a value pinned at 100 is the tell. */
    recomp_printf("[probe4] p0 eye=%d,%d,%d cull=%d,%d,%d | p1 eye=%d,%d,%d cull=%d,%d,%d\n",
        (int)character_change_array[0].look_at_eye_x, (int)character_change_array[0].look_at_eye_y,
        (int)character_change_array[0].look_at_eye_z,
        (int)character_change_array[0].unk21C, (int)character_change_array[0].unk220,
        (int)character_change_array[0].unk224,
        (int)character_change_array[1].look_at_eye_x, (int)character_change_array[1].look_at_eye_y,
        (int)character_change_array[1].look_at_eye_z,
        (int)character_change_array[1].unk21C, (int)character_change_array[1].unk220,
        (int)character_change_array[1].unk224);

    /* Second probe line. How to read it:
     *   props & 0x400 set while pending=0  -> the loading-zone lockout is stuck
     *   pending stays 0 with a Kong in a doorway -> the trigger itself never fires
     *   next_map changes but no map load follows -> the commit is being vetoed
     *   p1 counters all zero while p0 has real values -> players 2..N are reading
     *     a blank save record, i.e. the shared-progress bug */
    recomp_printf("[probe2] props=%08X lockout=%d pending=%d next_map=%d next_exit=%d | p0 melons=%d oranges=%d ammo=%d hp=%d | p1 melons=%d oranges=%d ammo=%d hp=%d\n",
        (unsigned)global_properties_bitfield,
        (int)((global_properties_bitfield & SPLITSCREEN_LOADING_ZONE_LOCKOUT_BIT) != 0),
        (int)(D_global_asm_8076A0B1 & 1),
        (int)next_map, (int)next_exit,
        (int)D_global_asm_807FC950[0].melons, (int)D_global_asm_807FC950[0].oranges,
        (int)D_global_asm_807FC950[0].standardAmmo, (int)D_global_asm_807FC950[0].health,
        (int)D_global_asm_807FC950[1].melons, (int)D_global_asm_807FC950[1].oranges,
        (int)D_global_asm_807FC950[1].standardAmmo, (int)D_global_asm_807FC950[1].health);

    /* The union of everything seen since the previous line, then cleared, so
     * each line covers exactly one second of play. C-buttons are the camera:
     * L_CBUTTONS 0x0002, R_CBUTTONS 0x0001, U_CBUTTONS 0x0008,
     * D_CBUTTONS 0x0004. */
    recomp_printf("[probe3] btn_seen=%04X,%04X,%04X,%04X np_seen=%04X,%04X,%04X,%04X\n",
        (unsigned)s_btn_seen[0], (unsigned)s_btn_seen[1],
        (unsigned)s_btn_seen[2], (unsigned)s_btn_seen[3],
        (unsigned)s_np_seen[0], (unsigned)s_np_seen[1],
        (unsigned)s_np_seen[2], (unsigned)s_np_seen[3]);
    {
        u8 pi;
        for (pi = 0; pi < 4; pi++) {
            s_btn_seen[pi] = 0;
            s_np_seen[pi] = 0;
        }
    }
}


/* --------------------------------------------------------------------------
 * THE BIG ONE, ROUND 2 — every permanent flag read as 0 and every write was
 * thrown away, because the game deliberately disconnects the save file
 * whenever cc_number_of_players >= 2.
 *
 * getFlagBlockAddress (saveFile.c:982-1001) is the SINGLE accessor for the
 * permanent-flag byte array, and its permanent-flag case is:
 *
 *     if ((gameIsInDKTVMode()) || (cc_number_of_players >= 2)) {
 *         func_global_asm_80731030();                      // clearTemporaryFlags()
 *         bzero(&D_global_asm_807EDEB0, FILE_SIZE_BYTES);
 *         phi_v1 = &D_global_asm_807EDEB0;                 // scratch buffer
 *     } else {
 *         phi_v1 = &D_global_asm_807ECEA8[getEEPROMSaveSlot(current_file) * FILE_SIZE_BYTES];
 *     }
 *
 * That is deliberate and correct for its intended users: a DKTV demo or a Kong
 * Battle session must not be able to read or scribble on the adventure save. It
 * hands back a scratch buffer that is re-zeroed on EVERY call - not once - so
 * every read returns 0 and every setFlag is annihilated by the bzero at the head
 * of the next access. Our forced Adventure splitscreen trips it purely because
 * it satisfies `cc_number_of_players >= 2`.
 *
 * Both live flag entry points route through here - the running isFlagSet and
 * setFlag are the RECOMP_PATCHes at patches/sound_options_patches.c:1020-1072,
 * which call getFlagBlockAddress at :1037 and :1056 - and nothing patches
 * getFlagBlockAddress itself, so this one function poisons all 200+ isFlagSet
 * call sites at once. It is the single cause of all three remaining symptoms:
 *
 *   1. Tag Barrel full of question marks, with no Kong selectable to exit.
 *      func_global_asm_80682E38 (code_80150.c:1035-1042) picks
 *      ACTOR_TAGBARREL_KONG vs ACTOR_TAGBARREL_LOCKED (model 0xD2, the question
 *      mark) purely on isFlagSet(kong_unlocked_flag_mapping[i],
 *      FLAG_TYPE_PERMANENT) - it never consults any per-player record, which is
 *      why even the Kong you are currently playing as showed a question mark.
 *      func_global_asm_8068408C (code_80150.c:1296-1304, called per frame from
 *      the barrel at :1338) gates the SELECTABLE set on the same flag, so
 *      nothing registers and there is nothing to pick.
 *
 *   2. Cannot enter other levels. B. Locker only starts non-solid if its
 *      cleared flag is set (critter/code_3340.c:100-102); otherwise
 *      code_3340.c:257-262 does `object_properties_bitfield |= 4` and an
 *      already-opened B. Locker comes back SOLID, physically blocking the
 *      entrance. That is exactly what the runtime log showed: map_state bit 0x1
 *      ("map change pending") NEVER got set all session, because the player
 *      could never reach the loading zone to request a transition at all.
 *
 *   3. The bananaport / first-time-talk cutscenes re-firing. A one-shot
 *      cutscene guarded by `if (!isFlagSet(F)) { play; setFlag(F); }` can never
 *      close, because the setFlag is discarded - so it re-triggers on every
 *      approach. code_3340.c:133-137 is the clearest instance.
 *
 * Gating on s_we_forced_multiplayer keeps vanilla behaviour exactly where it
 * belongs: a genuine Kong Battle session and DKTV mode still get the throwaway
 * buffer and still cannot touch the adventure save.
 *
 * This is a full replacement of an 85-instruction function (0x154 in
 * DK64Syms/dump.toml), above anything previously proven here - but the body is
 * a two-case switch with no loops and no struct field access, reproduced from
 * matched decomp C, so there is no hand-copy fidelity risk of the kind that
 * sank the 418-instruction attempt. The macros and externs below are copied
 * from lib/dk64_decomp/src/global_asm/saveFile.c:42-65 and must stay in sync.
 * ------------------------------------------------------------------------ */

extern s16 D_global_asm_807ECEA0;
extern u8 D_global_asm_807ECEA8[];
extern u8 D_global_asm_807EDEB0[];
extern u8 current_file;
extern int gameIsInDKTVMode(void);
extern u8 getEEPROMSaveSlot(s32 fileIndex);
extern void func_global_asm_80731030(void); /* clearTemporaryFlags() */
extern void bzero(void *, int);

/* saveFile.c:62-65 */
#define SS_FILE_SIZE (((D_global_asm_807ECEA0 + 0x6B7 & -64) + 0x27) & -8)
#define SS_FOUR_FILE_SIZE (((SS_FILE_SIZE * 4) + 0x3F) & ~0x3F)
#define SS_FILE_SIZE_BYTES (SS_FILE_SIZE / 8)
#define SS_FOUR_FILE_SIZE_BYTES (SS_FOUR_FILE_SIZE / 8)

/* Is the map we are on one where this mod runs Adventure co-op? Cached on
 * current_map because getFlagBlockAddress is called from every one of the
 * game's 200+ isFlagSet sites - countSetFlags alone loops it - so a linear
 * scan of the ~75-entry whitelist on each call would be a real cost.
 *
 * Keying the cache on current_map rather than setting it from the map-load path
 * keeps it correct with no ordering assumptions: current_map is assigned at
 * code_450.c:1011, before the player-count decision and before the per-player
 * spawn loop, so it already names the destination map by the time anything
 * downstream reads a flag. */
static Maps s_flag_map_cache_key = (Maps)-1;
static u8 s_flag_map_cache_val = 0;

static u8 current_map_is_adventure_splitscreen(void) {
    if (current_map != s_flag_map_cache_key) {
        s_flag_map_cache_key = current_map;
        /* Co-op boss maps too (2026-12-08): with 2+ players a map outside this test gets the
         * throwaway flag block, and the boss's key and defeated flags would be lost. */
        s_flag_map_cache_val = map_is_splitscreen_eligible(current_map)
                            || map_is_coop_single_kong(current_map);
    }
    return s_flag_map_cache_val;
}

RECOMP_PATCH u8 *getFlagBlockAddress(u8 flagType) {
    u8 *phi_v1;
    phi_v1 = NULL;
    switch (flagType) {
        case FLAG_TYPE_PERMANENT:
            /* The only change. DKTV keeps the throwaway buffer unconditionally -
             * it plays real Adventure maps, so it must never be handed the
             * player's save. Only the `cc_number_of_players >= 2` half is
             * relaxed, and only on a map where WE are the reason the count is
             * high, which leaves genuine Kong Battle on vanilla behaviour.
             *
             * The test is on the MAP, not on s_we_forced_multiplayer, and that
             * matters: splitscreen_decide_player_count() clears
             * s_we_forced_multiplayer before it calls get_unlocked_kongs(), and
             * at that instant cc_number_of_players still holds the PREVIOUS
             * map's value. Gating on the flag would therefore take the broken
             * branch during exactly the read that decides the player count -
             * all four Kong-unlock flags would come back 0, unlocked_count
             * would be 1, and splitscreen would silently collapse to one player
             * from the second map load onward. */
            if ((gameIsInDKTVMode()) || (cc_number_of_players >= 2 && !current_map_is_adventure_splitscreen())) {
                func_global_asm_80731030();
                bzero(&D_global_asm_807EDEB0, SS_FILE_SIZE_BYTES);
                phi_v1 = &D_global_asm_807EDEB0[0];
            } else {
                phi_v1 = &D_global_asm_807ECEA8[getEEPROMSaveSlot(current_file) * SS_FILE_SIZE_BYTES];
            }
            break;
        case FLAG_TYPE_GLOBAL:
            phi_v1 = &D_global_asm_807ECEA8[SS_FOUR_FILE_SIZE_BYTES];
            break;
    }
    return phi_v1;
}


/* --------------------------------------------------------------------------
 * Per-controller Kong Battle character select.
 *
 * The problem: the mod calls recomp_set_splitscreen_player_count(1) for any map
 * that isn't on the splitscreen whitelist, and MAP_MAIN_MENU isn't. That puts
 * the host input layer back into single-player MERGE mode, where
 * controller_button_state / controller_axis_state OR every physical controller
 * together and ignore controller_num entirely - so all four N64 ports report
 * byte-identical input every frame.
 *
 * The character-select tick func_menu_8002ADC8 reads each player's cursor from
 * its OWN controller port: D_global_asm_807ECD10[port].stick_x/.stick_y for the
 * cursor and newly_pressed_input[port] & 0x1000 (CONT_START) to join or drop
 * out, each gated on D_global_asm_807ECD09 & (1 << port). Under merge mode that
 * means one stick deflection moves all four cursors, and a single START press
 * registers as newly-pressed on ports 1, 2 and 3 in the same frame - joining
 * three extra players at once, all on the same Kong. Which is exactly the
 * reported behaviour.
 *
 * It nevertheless works once the fight starts, because the commit path writes
 * the joined count to D_global_asm_80750AC0 and warps to a Kong Battle map that
 * DOES carry the 0x4000000 bit - so the clamp leaves the count alone and the
 * branch at the top of splitscreen_decide_player_count() binds the controllers
 * properly.
 *
 * So the fix is scoped exactly to the screen that needs it: leave merge mode
 * while the character-select screen is up, and restore it on the way out in
 * either direction (backing out to the menu, or committing to the arena). Every
 * other menu keeps the any-controller convenience.
 *
 * Detecting the screen. There is no resident global holding the menu screen
 * index - it lives in MenuAdditionalActorData->unk12 on the menu-controller
 * actor (switched at menu/code_3E10.c:2379). What IS resident and unambiguous
 * is the actor the screen-7 init spawns: func_menu_8002C0C8 creates four
 * ACTOR_MAIN_MENU_MULTIPLAYER_KONG with control_state = 0..3
 * (menu/code_3E10.c:1087-1091), while the only other spawner of that actor -
 * the screen-11 results init at code_3E10.c:1169-1173 - sets control_state with
 * bit 0x80 ORed in, and the actor's own tick discriminates on exactly that bit
 * (code_3E10.c:1224). So "an instance exists whose control_state lacks 0x80"
 * means the character-select screen specifically.
 *
 * The whole actor list is scanned rather than calling
 * func_global_asm_8067ADB4(337), because that helper returns only the FIRST
 * match and would report screen 11's actor during the one-or-two-frame overlap
 * while moving from the results screen back to character select.
 * ------------------------------------------------------------------------ */

/* Layout-identical to GlobalASMStruct53 (variables.h). Declared locally because
 * that typedef lives in variables.h, which this file deliberately does not pull
 * in - it would collide with the externs declared above. */
/* Hoisted to the early declaration block above. */

static u8 kb_charselect_active(void) {
    u16 i;

    /* current_map first, so Adventure Mode never pays for the scan. The
     * menu-controller actor is spawned only in the MAP_MAIN_MENU case of
     * func_global_asm_806C8984 (code_CC800.c:337-339), so screen 7 cannot
     * exist anywhere else. */
    if (current_map != MAP_MAIN_MENU) {
        return 0;
    }
    /* Once the commit has run, the count is up and the arena load is on its
     * way - treat that as "no longer selecting". */
    if (D_global_asm_80750AC0 > 1) {
        return 0;
    }
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        Actor *a = D_global_asm_807FB930[i].unk0;
        if (a != NULL && a->unk58 == ACTOR_MAIN_MENU_MULTIPLAYER_KONG
                && !(a->control_state & 0x80)) {
            return 1;
        }
    }
    return 0;
}

static u8 s_charselect_was_active = 0;
static u8 s_saved_present_mask = 0;

/* Called from splitscreen_input_probe below rather than registered as a second
 * dk64recomp_every_frame callback: two functions in one callback section relies
 * on the loader registering every function in it, which is not worth depending
 * on when a direct call is free. It must run BEFORE that function's
 * cc_number_of_players < 2 early-out, since the character select runs with the
 * count still at 1. */
static void splitscreen_charselect_input(void) {
    u8 active = kb_charselect_active();
    s32 n;

    if (active == s_charselect_was_active) {
        return;
    }

    if (active) {
        n = recomp_get_effective_player_count();
        if (n > MAX_SPLITSCREEN_PLAYERS) {
            n = MAX_SPLITSCREEN_PLAYERS;
        }
        /* With fewer than two controllers there is nothing to separate, and
         * narrowing would actively break things: the commit is gated on at
         * least two joined players, and today a solo user can still start a
         * Kong Battle precisely because merge mode lets one pad join every
         * slot. Leave that alone. */
        if (n < 2) {
            s_charselect_was_active = active;
            return;
        }

        /* Narrow the controller-present mask to the ports that actually have a
         * controller. It is written once at boot from func_global_asm_8060A900
         * (code_F600.c:20-24) while the host is still in single-player mode, so
         * get_connected_device_info reports a controller on all four channels
         * and the mask is frozen at 0x0F for the whole session. Left at 0x0F the
         * select loop keeps scanning ports 2 and 3, and those ports do not read
         * nothing - an unassigned host slot falls back to input profile 0, which
         * is the KEYBOARD profile, so a keyboard press would join phantom
         * players. */
        s_saved_present_mask = D_global_asm_807ECD09;
        D_global_asm_807ECD09 = (u8)((1 << n) - 1);

        /* Leave merge mode: one controller per port, so each cursor moves
         * independently and each START is seen on one port only.
         *
         * Deliberately NOT calling func_global_asm_8060AA58 here. On
         * MAP_MAIN_MENU the game is not in adventure mode, so
         * func_global_asm_8060AC7C reads D_global_asm_807ECD09 directly
         * (code_F600.c:219-220) and never consults the compaction table until
         * the commit builds it itself. Calling 8060AA58 would clear the
         * newly-pressed edge history (code_F600.c:72-88) and make any held
         * button look freshly pressed for one frame. */
        recomp_set_splitscreen_player_count(n);
        recomp_printf("[ss] charselect: per-port input ON (%d controllers, present_mask=%02X)\n",
            (int)n, (unsigned)D_global_asm_807ECD09);
    } else {
        if (s_saved_present_mask != 0) {
            D_global_asm_807ECD09 = s_saved_present_mask;
            s_saved_present_mask = 0;
        }
        /* Back to merge mode so the ordinary menus stay navigable by any
         * controller. If we are leaving because the fight was committed, the
         * arena map load re-binds the controllers a moment later via the
         * D_global_asm_80750AC0 > 1 branch of
         * splitscreen_decide_player_count(). */
        recomp_set_splitscreen_player_count(1);
        recomp_printf("[ss] charselect: per-port input OFF (present_mask=%02X)\n",
            (unsigned)D_global_asm_807ECD09);
    }

    s_charselect_was_active = active;
}


/* --------------------------------------------------------------------------
 * Let a co-op session actually save.
 *
 * saveTheGame (func_global_asm_8060DEC8, saveFile.c:922-959) opens with:
 *
 *     if ((cc_number_of_players == 1) && (gameIsInQuitGameMode() || gameIsInAdventureMode())) {
 *
 * so an Adventure splitscreen session never writes a single byte to EEPROM.
 * Combined with the getFlagBlockAddress bug above this was invisible - there was
 * nothing worth saving, because no flag ever stuck - but now that flags persist
 * in RAM correctly, this gate is the only thing standing between a co-op
 * session and keeping its progress.
 *
 * The rest of the function needs no changes at all: every value it writes
 * already comes from D_global_asm_807FC950[0].character_progress and
 * D_global_asm_807FC950[0].melons - player 0's record - which is exactly the
 * single shared save slot this mod's design calls for. Only the player-count
 * test has to be relaxed.
 *
 * Same map-based gate as getFlagBlockAddress, and for the same reason: a real
 * Kong Battle session must never overwrite the adventure file, and on an arena
 * map current_map_is_adventure_splitscreen() is false while
 * cc_number_of_players is >= 2, so the condition stays shut. Quit-game mode
 * keeps working because cc_number_of_players is back to 1 by then.
 *
 * NOTE ON WHAT IS STILL LOST: collectables picked up by players 2..N go into
 * D_global_asm_807FC950[1..3], which this function does not read, so their
 * bananas/coins are not persisted. Flags (Kongs unlocked, moves bought, bosses
 * beaten, B. Lockers opened, warp pads activated) are global rather than
 * per-player and DO persist. Making collectables shared is the separate
 * shared-inventory work.
 *
 * 152 instructions (0x260 in DK64Syms/dump.toml), reproduced verbatim from
 * matched decomp C. Every callee is declared in the decomp's functions.h and
 * every struct field comes from the real CharacterProgress definition, so a
 * mistyped name is a compile error rather than silent corruption.
 * ------------------------------------------------------------------------ */

extern u32 func_global_asm_805FC98C(void);
extern s32 func_global_asm_8060C724(u8 fileIndex);
extern void func_global_asm_8060C648(s32 arg0, u8 arg1, u8 arg2, u8 fileIndex, u32 arg4);
extern void func_global_asm_8060B8F8(s32 arg0);
extern int gameIsInQuitGameMode(void);
extern int gameIsInAdventureMode(void);

RECOMP_PATCH void func_global_asm_8060DEC8(void) {
    s32 kongIndex;
    u32 temp_s1;
    u32 phi_s0;
    s32 byteIndex;
    CharacterProgress *phi_s7;
    s32 levelIndex;

    /* The only change is the added `|| current_map_is_adventure_splitscreen()`. */
    if (((cc_number_of_players == 1) || current_map_is_adventure_splitscreen())
            && (gameIsInQuitGameMode() || gameIsInAdventureMode())) {
        phi_s7 = D_global_asm_807FC950[0].character_progress;
        phi_s0 = func_global_asm_805FC98C();
        temp_s1 = func_global_asm_8060C724(current_file);
        if (phi_s0 >= 0x400000) {
            phi_s0 = -1;
        }
        func_global_asm_8060C648(0xD, 0, 0, current_file, 1);
        func_global_asm_8060C648(0xE, 0, 0, current_file, phi_s0);
        func_global_asm_8060C648(0xC, 0, 0, current_file, D_global_asm_807FC950[0].melons);
        func_global_asm_8060C648(0xF, 0, 0, current_file, current_file);
        func_global_asm_8060C648(0x10, 0, 0, current_file, temp_s1);
        for (kongIndex = 0; kongIndex < 5; kongIndex++) {
            for (byteIndex = 0; byteIndex < 5; byteIndex++) {
                func_global_asm_8060C648(byteIndex + 4, kongIndex, 0, current_file, ((u8*)phi_s7)[byteIndex]);
            }
            func_global_asm_8060C648(9, kongIndex, 0, current_file, phi_s7->coins);
            func_global_asm_8060C648(0xA, kongIndex, 0, current_file, phi_s7->unk5 & 0x7F);
            func_global_asm_8060C648(0xB, kongIndex, 0, current_file, (phi_s7->unk5 >> 7) & 1);
            for (levelIndex = 0; levelIndex < 8; levelIndex++) {
                func_global_asm_8060C648(1, kongIndex, levelIndex, current_file, phi_s7->coloured_bananas[levelIndex]);
                func_global_asm_8060C648(2, kongIndex, levelIndex, current_file, phi_s7->coloured_bananas_fed_to_tns[levelIndex]);
                func_global_asm_8060C648(3, kongIndex, levelIndex, current_file, phi_s7->golden_bananas[levelIndex]);
            }
            phi_s7++;
        }
        func_global_asm_8060B8F8(1);
    }
}


/* ==========================================================================
 * THE gPlayerPointer SWEEP
 *
 * gPlayerPointer is written in exactly ONE place in the whole game:
 *
 *     if (i == 0) { gPlayerPointer = gCurrentPlayer; }   (code_CC800.c:143-145)
 *
 * inside the per-map player spawn loop. So it is permanently PLAYER 0's actor.
 * gCurrentPlayer, by contrast, is reassigned per player by
 * func_global_asm_8067B100 (code_7CA80.c:1353), which func_global_asm_80678BBC
 * calls at the top of every PLAYER actor's tick, gated on `interactable & 1`
 * (code_7CA80.c:489-493).
 *
 * A sweep of every gPlayerPointer use on maps this mod actually enables
 * splitscreen for - excluding bosses, menus, races and bonus minigames, which
 * all live on non-whitelisted maps - found 406 uses across 105 functions,
 * classified by what else the enclosing function touches:
 *
 *    59  player context   (uses gCurrentPlayer / extra_player_info_pointer /
 *                          cc_player_index, never gCurrentActorPointer)
 *   164  actor behaviour  (uses gCurrentActorPointer) - these need to know
 *                          which player OWNS them, which gPlayerPointer cannot
 *                          express; each is separate work
 *    98  both present     - mixed, needs reading case by case
 *    85  unclear
 *
 * This patch is the central lever for the first group and the player-context
 * half of the mixed group - roughly 157 uses - without touching any of them:
 * during a given player's own tick, make gPlayerPointer mean THAT player.
 * Inside player-context code "the player" can only sensibly mean the player
 * being ticked, so this is the semantics every one of those sites already
 * assumes; they were simply written before there was more than one player.
 *
 * It does NOT fix the 164 actor-behaviour uses. An actor asking for "the
 * player" needs its owner, and after the last player's tick gPlayerPointer
 * holds whichever player ticked last rather than player 0. That is no more
 * correct than before, just differently arbitrary - which is why the per-frame
 * callback resets it to player 0 each frame, keeping non-player-context code
 * (actors, HUD, rendering) on exactly the value it sees today.
 *
 * SECOND FIX IN THE SAME FUNCTION - shared inventory.
 * The original computes the live per-Kong progress pointer as
 *
 *     D_global_asm_807FD568 = &D_global_asm_807FC950[cc_player_index].character_progress[character];
 *
 * and D_global_asm_807FC950 is PlayerProgress[4], one record per player
 * (variables.h:45). Records 1..3 are bzero'd by func_global_asm_806C9AE0 and
 * only record 0 is ever filled by loadTheGame (saveFile.c:874), so players
 * 2..N have been reading and writing a blank inventory - no moves, no coins, no
 * bananas. Forcing the OUTER index to 0 while keeping the per-Kong sub-index is
 * exactly the shared-progress model this mod is designed around, and it is what
 * makes collected bananas and purchased moves count for everybody. It also
 * matches saveTheGame, which only ever persists record 0.
 *
 * Reproduced verbatim from code_7CA80.c:1353-1364; 56 instructions (0xE0 in
 * DK64Syms/dump.toml), matched C, and patched by nothing else.
 * ========================================================================== */

extern Actor *gPlayerPointer;
extern Actor *gCurrentPlayer;
extern PlayerAdditionalActorData *extra_player_info_pointer;
extern CharacterProgress *D_global_asm_807FD568;
extern OSContPad *D_global_asm_807ECDEC;
extern u16 D_global_asm_807ECDF0;
extern s16 D_global_asm_807FD584;
extern const Struct8075C410 D_global_asm_8075C410[];

RECOMP_PATCH void func_global_asm_8067B100(Actor *player) {
    u8 character;

    extra_player_info_pointer = player->PaaD;
    cc_player_index = extra_player_info_pointer->unk1A4;
    character = current_character_index[cc_player_index];
    gCurrentPlayer = character_change_array[cc_player_index].playerPointer;

    /* REVERTED: this function used to also do `gPlayerPointer = gCurrentPlayer;`
     * here, to make the ~157 player-context uses of gPlayerPointer mean the
     * player being ticked. It caused real regressions and has been removed.
     *
     * Why it failed. Actors tick AFTER players within the same frame, so once
     * the last player's tick had run, gPlayerPointer stayed pointing at that
     * player for the entire actor pass - which is where the 164
     * actor-behaviour uses live. Resetting it to player 0 from the per-frame
     * callback did not help, because that callback runs at the TOP of the frame
     * (boot_logos_patches.c:308), before the update, not between the player and
     * actor passes. So the change swapped "always player 1" for "always the
     * last player ticked": player 2's bananaport still stalled, and player 1's
     * - which had been working precisely because gPlayerPointer was player 1 -
     * broke, leaving the Kong vanished and the camera stuck on the pad. Player
     * 2 also got stuck in the Tag Barrel.
     *
     * The lesson: gPlayerPointer cannot be made correct globally. It has no way
     * to express "the player who owns this actor", and every value is wrong for
     * somebody. Class B sites must each resolve their own owner - and several
     * already carry one, e.g. the camera actor's CaaD->unkFB. Fixing them one
     * at a time is the only sound route; there is no central lever here. */

    /* Shared inventory. This half stands on its own and is kept: the outer
     * index is forced to 0 so every player reads and writes player 0's record,
     * with the per-Kong sub-index preserved. Records 1..3 of
     * D_global_asm_807FC950 are bzero'd and never filled (only loadTheGame
     * record 0 is, saveFile.c:874), so without this players 2..N have no moves,
     * no coins and no bananas. It also matches saveTheGame, which only ever
     * persists record 0. */
    if (s_we_forced_multiplayer) {
        /* Krusha (2026-11-27) is Chunky's double: his moves, weapon, ammo, coins and bananas are
         * Chunky's, so his live record is Chunky's. character_progress[5] exists (PlayerProgress
         * has [6]) but saveTheGame/loadTheGame only walk kongs 0-4 (saveFile.c:893/943), so
         * anything written there would be lost. D_global_asm_807FD584 below keeps class 5: he
         * still moves and animates as Krusha. */
        D_global_asm_807FD568 = &D_global_asm_807FC950[0].character_progress[(character == KONG_KRUSHA) ? KONG_CHUNKY : character];
    } else {
        D_global_asm_807FD568 = &D_global_asm_807FC950[cc_player_index].character_progress[character];
    }

    D_global_asm_807ECDEC = character_change_array[cc_player_index].unk294;
    D_global_asm_807ECDF0 = character_change_array[cc_player_index].new_controller_inputs->button;
    D_global_asm_807FD584 = D_global_asm_8075C410[character].unk4;
    character_change_array[cc_player_index].unk2C1 = 0;
}


/* The teardown half of the pause-menu redirect above.
 *
 * code_450.c:497-502 resolves which pause menu to delete with the same
 * player-count test, then calls func_global_asm_8067ADB4(ACTOR_PAUSE_MENU_MYSTERY_MENU)
 * to find it. Since the mod spawned an ACTOR_PAUSE_MENU instead, that lookup
 * would return NULL, nothing would be deleted, and the pause menu would never
 * close. Redirecting the lookup keeps the two halves consistent.
 *
 * This is a generic "first actor of this type" helper, so the redirect is
 * deliberately narrow: only ACTOR_PAUSE_MENU_MYSTERY_MENU, only while we forced
 * multiplayer. It is safe to do generically because that actor id is looked up
 * in exactly one place in the entire game - the teardown above - so there is no
 * other consumer to surprise.
 *
 * 22 instructions (0x58 in DK64Syms/dump.toml), matched C, patched by nothing
 * else; body reproduced verbatim from code_7CA80.c:1230-1240. */
RECOMP_PATCH Actor *func_global_asm_8067ADB4(u16 arg0) {
    s32 i;
    Actor *temp;

    /* REVERTED alongside the spawn-side redirect above. */
#if 0
    if (arg0 == ACTOR_PAUSE_MENU_MYSTERY_MENU && s_we_forced_multiplayer) {
        arg0 = ACTOR_PAUSE_MENU;
    }
#endif

    for (i = 0; i < D_global_asm_807FBB34; i++) {
        temp = D_global_asm_807FB930[i].unk0;
        if (temp->unk58 == arg0) {
            return temp;
        }
    }
    return NULL;
}


/* --------------------------------------------------------------------------
 * Shops show the Kong who actually walked in.
 *
 * MAP_FUNKYS_STORE, MAP_CRANKYS_LAB, MAP_CANDYS_MUSIC_SHOP and MAP_SNIDES_HQ are
 * separate maps, and they are deliberately off the splitscreen whitelist: they
 * are single-Kong menu rooms with their own fullscreen presentation. The
 * side effect was that whoever entered got the game dropped to one player
 * rendered as DK - because current_character_index[0] is DK and nothing changed
 * it - so Diddy walking into Funky's played as DK walking in, and the other
 * players were locked out of huts entirely.
 *
 * Keeping shops single-Kong is right; the shop just has to be the RIGHT Kong.
 *
 * Finding out who entered is the only tricky part, and it has to be captured at
 * REQUEST time: by the time the map has loaded there is no record of which
 * player touched the door. func_global_asm_805FF378 (code_3C10.c:360) is where
 * the request is committed, and it runs in the entering player's own tick, so
 * cc_player_index is that player there. Rather than replace that function - 88
 * instructions, and its body calls func_boss_8002920C, a boss-overlay symbol
 * this mod has no business linking against - the capture hooks the small
 * function it calls in the same breath and with the same context,
 * func_global_asm_805FF5A0(nextMap) (code_3C10.c:425, 34 instructions, matched,
 * patched by nothing else, and comparable in size to the replacement of
 * func_global_asm_806C7C10 that has been working since the start).
 *
 * The captured Kong is then applied in splitscreen_decide_player_count() when
 * the destination turns out to be a shop.
 * ------------------------------------------------------------------------ */

/* --------------------------------------------------------------------------
 * Who set off a loading zone (2026-11-01).
 *
 * Symptom (user, 3P): player 2 walks into Funky's and the shop plays as player
 * 1's Kong. The log for that entry (Japes -> map 1) has no "[ss] shop entry"
 * line at all: the door-record fallback below needs func_global_asm_80600080
 * to find an entry for the destination, it returned -1, and the shop fell back
 * to slot 0 as designed.
 *
 * The real answer was always available one call earlier, and thrown away:
 * func_global_asm_8072EA90 (triggers.c:238-289) is the per-trigger "is a
 * player in the zone" test. It loops over every player and ORs the result into
 * var_t3, so which player satisfied it is lost - ARCHITECTURE.md listed this as
 * the blocker ("retaining the satisfying player index past triggers.c:252").
 * Its sole caller (triggers.c:209) dispatches the zone's actions - including
 * the map change that reaches func_global_asm_805FF5A0 below - on the same
 * frame, so recording the player alongside object_timer lets 805FF5A0 ask
 * "did a zone fire this frame, and for whom".
 *
 * Body verbatim from triggers.c:238-289 (matched; 0x204 bytes, 129
 * instructions, patched by nothing else); registered in ss_verify_patch.py.
 * Only an ENTERING activation records (types 0 and 2: someone is inside); for
 * an exit-type zone (1) nobody is inside, and the fallbacks in 805FF5A0 apply.
 * When several players are inside at once the lowest index wins.
 * ------------------------------------------------------------------------ */
typedef struct TriggerRawItem_sub10 {
    s16 type;
    u16 args[4];
} TriggerRawItem_sub10;

typedef struct TriggerRawItem {
    s16 x;
    s16 y;
    s16 z;
    s16 radius;
    s16 height;
    s16 unkA;
    u8 activation_type;
    u8 default_active_state;
    u8 unkE;
    u8 unkF;
    TriggerRawItem_sub10 data[4];
} TriggerRawItem;

typedef struct TriggerData {
    TriggerRawItem raw;
    u8 not_in_zone;
    u8 active;
} TriggerData;

extern s16 D_global_asm_8076A0AA;
extern s32 func_global_asm_807318AC(s16 arg0, s16 arg1);

static u8 s_trigger_player = 0xFF;
static u32 s_trigger_frame = 0;

/* Co-op Baboon Blast (2026-12-20): on a course, a frozen player - waiting on the spawn for the
 * engine to launch them, or knocked out and back on it - is not inside any zone. A zone fires
 * only when someone ENTERS it (activation type 0, the not_in_zone edge below, ORed over every
 * player), so a Kong parked inside one would keep it from ever firing for the others. This was
 * first written as the cause of the Galleon hang (the second faller sat in the water in flight
 * state for 2000 ticks), but the measurements say otherwise: neither Galleon's nor Castle's fall
 * zone reaches the spawn (they fired with the faller at y ~40 and ~175, spawns at 219 and 215).
 * The real cause was the zone switching itself off when it fires; the engine re-arms it
 * (ss_blast_rearm_falls, patches_lightning.c). This stays as a guard, since it costs nothing
 * and holds for any course whose spawn does sit in a zone. Frozen = SS_PAUSE_FREEZE_BIT, 0x20 in
 * PaaD->unk1F4, which on a course only the engine's waiting and knocked-out players (and a
 * player in their pause menu) carry. */
static u8 map_is_baboon_blast(Maps map) {
    return map_coop_race_kong(map) == KONG_DK;
}

static s32 trigger_skips_player(s32 i) {
    Actor *pl;
    if ((cc_number_of_players < 2) || !map_is_baboon_blast(current_map)) {
        return FALSE;
    }
    pl = character_change_array[i].playerPointer;
    return (pl != NULL) && (pl->PaaD != NULL) && (pl->PaaD->unk1F4 & 0x20);
}

RECOMP_PATCH u8 func_global_asm_8072EA90(TriggerData *arg0) {
    u8 var_t3;
    u8 playerIndex;
    s32 pad;
    u8 var_t4;
    f32 d;
    /* SS-INSTR BEGIN */
    u8 ss_inside = 0xFF;
    /* SS-INSTR END */

    var_t3 = FALSE;
    var_t4 = 0;
    for (playerIndex = 0; playerIndex < cc_number_of_players; playerIndex++) {
        if (character_change_array[playerIndex].does_player_exist != 0) {
            /* SS-INSTR BEGIN */
            if (trigger_skips_player(playerIndex)) {
                continue;
            }
            /* SS-INSTR END */
            if (arg0->raw.height == -1 || (arg0->raw.y <= character_change_array[playerIndex].playerPointer->y_position && character_change_array[playerIndex].playerPointer->y_position < (arg0->raw.y + arg0->raw.height))) {
                d = ((arg0->raw.x - character_change_array[playerIndex].playerPointer->x_position) * (arg0->raw.x - character_change_array[playerIndex].playerPointer->x_position)) + ((arg0->raw.z - character_change_array[playerIndex].playerPointer->z_position) * (arg0->raw.z - character_change_array[playerIndex].playerPointer->z_position));
                if (d < (arg0->raw.radius * arg0->raw.radius)) {
                    var_t3 = TRUE;
                    /* SS-INSTR BEGIN */
                    if (ss_inside == 0xFF) {
                        ss_inside = playerIndex;
                    }
                    /* SS-INSTR END */
                }
            }
        }
    }
    switch (arg0->raw.activation_type) {
        case 0:
            if (var_t3) {
                if (arg0->not_in_zone == 1 && arg0->active != 0) {
                    var_t4 = 1;
                }
            }
            break;
        case 1:
            if (!var_t3) {
                if (arg0->not_in_zone == 0 && arg0->active != 0) {
                    var_t4 = 1;
                }
            }
            break;
        case 2:
            if (var_t3) {
                if (arg0->active != 0) {
                    var_t4 = 1;
                }
            }
            break;
    }
    if (var_t4 != 0) {
        if (func_global_asm_807318AC(D_global_asm_8076A0AA, arg0->raw.unkA) == 0) {
            var_t4 = 0;
        }
    }
    /* SS-INSTR BEGIN */
    if ((var_t4 != 0) && (ss_inside != 0xFF)) {
        s_trigger_player = ss_inside;
        s_trigger_frame = object_timer;
    }
    /* Probe (2026-11-01): every trigger that FIRES, on its edge - entry (not_in_zone was 1) or an
     * exit-type zone - so a held type-2 zone does not log every frame. What it sends is
     * raw.data[k].type, an index into D_global_asm_807557A0 (triggers.c:209-230), which is how
     * a light change (actions 0xE/0x10 to the loading-zone controller) or the hippo's feed
     * message (type 3) is told apart from a map change. inside = the first player in the zone
     * (-1 for an exit). Gated on two or more players; a 1P run is the vanilla reference. */
    if ((var_t4 != 0) && (cc_number_of_players >= 2)
            && ((arg0->not_in_zone == 1) || (arg0->raw.activation_type == 1))) {
        recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=trig xyz=%d,%d,%d r=%d act=%d n=%d types=%d,%d,%d,%d\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players,
            (ss_inside == 0xFF) ? -1 : (int)ss_inside,
            (int)arg0->raw.x, (int)arg0->raw.y, (int)arg0->raw.z, (int)arg0->raw.radius,
            (int)arg0->raw.activation_type, (int)arg0->raw.unkE,
            (int)arg0->raw.data[0].type, (int)arg0->raw.data[1].type,
            (int)arg0->raw.data[2].type, (int)arg0->raw.data[3].type);
    }
    /* Probe (2026-11-01): the Troff 'n' Scoff feed request is a zone trigger's type-3 message
     * (func_global_asm_806BDD90 reads it), and the hippo's queue stayed EMPTY for ~6300 ticks
     * while player 1 stood on the pad (ev=hippo msgs=0) - no zone fired on map 42 at all. Two
     * things to tell apart: (a) zones are not checked on that map at all - ev=trigtick is a
     * heartbeat of checks per map, every 600; (b) the zone is checked but refused - ev=trigmiss,
     * logged on the frame a player is first inside a zone that does NOT fire, with the reasons:
     * activation type, the not_in_zone edge, active, and the map-state condition
     * func_global_asm_807318AC (which the zone test only evaluates once the rest passed). */
    {
        static u32 s_trig_calls = 0;
        s_trig_calls++;
        if ((cc_number_of_players >= 2) && ((s_trig_calls % 600) == 0)) {
            recomp_printf("[SS] t=%d m=%d np=%d p=* ev=trigtick calls=%d\n",
                (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)s_trig_calls);
        }
        if ((var_t4 == 0) && (ss_inside != 0xFF) && (cc_number_of_players >= 2)
                && (arg0->not_in_zone == 1)) {
            recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=trigmiss xyz=%d,%d,%d r=%d act=%d active=%d cond=%d types=%d,%d,%d,%d\n",
                (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)ss_inside,
                (int)arg0->raw.x, (int)arg0->raw.y, (int)arg0->raw.z, (int)arg0->raw.radius,
                (int)arg0->raw.activation_type, (int)arg0->active,
                (int)func_global_asm_807318AC(D_global_asm_8076A0AA, arg0->raw.unkA),
                (int)arg0->raw.data[0].type, (int)arg0->raw.data[1].type,
                (int)arg0->raw.data[2].type, (int)arg0->raw.data[3].type);
        }
    }
    /* SS-INSTR END */
    if (var_t3 != 0) {
        arg0->not_in_zone = 0;
    } else {
        arg0->not_in_zone = 1;
    }
    return var_t4;
}

extern s32 func_global_asm_80600080(Maps map);
extern Struct8076A160 D_global_asm_8076A160[];
extern s16 D_global_asm_8076AEE2;
extern f32 D_global_asm_8076AEE4;
extern f32 D_global_asm_8076AEE8;
extern f32 D_global_asm_8076AEEC;
extern s16 D_global_asm_8076AEF0;


RECOMP_PATCH void func_global_asm_805FF5A0(Maps map) {
    s32 index;

    /* Save everyone's position when leaving a splitscreen map for ANY
     * single-player detour - a shop, a bonus minigame, a battle arena like
     * Beaver Brawl - so coming back out returns each player to where they were
     * rather than stacking them all on the entrance.
     *
     * The rule is "we are on a splitscreen map and the destination is not one"
     * rather than a hand-kept list of detour maps: there are dozens of minigame
     * and arena maps and enumerating them would silently miss some. current_map
     * is still the SOURCE map here - the transition has not committed yet
     * (code_450.c:1011 does that later) - which is exactly what makes this
     * testable. The source map is recorded so the restore only fires when we
     * actually come back to it. */
    /* 2026-11-01: also on the same-map reload that follows a player leaving
     * from their pause menu, so the players who stay are put back where they
     * were (compacted past the leaver in splitscreen_compact_after_leave). */
    if (s_we_forced_multiplayer && map_is_splitscreen_eligible(current_map)
            && (!map_is_splitscreen_eligible(map)
                || ((map == current_map) && recomp_splitscreen_left_pending()))) {

        /* Also remember where everybody was standing, so coming back out of the
         * shop returns them to the hub where they left rather than stacking
         * them all on the shop door. We are still on the outside map here with
         * every player present and positioned, which is the last moment that is
         * true - by the time the shop has loaded there is one player left. */
        {
            u8 i;
            s_shop_return_count = 0;
            s_shop_return_map = current_map;
            for (i = 0; i < cc_number_of_players && i < MAX_SPLITSCREEN_PLAYERS; i++) {
                Actor *a = (character_change_array != NULL)
                    ? character_change_array[i].playerPointer : NULL;
                if (a == NULL) {
                    continue;
                }
                s_shop_return[i].x = a->x_position;
                s_shop_return[i].y = a->y_position;
                s_shop_return[i].z = a->z_position;
                s_shop_return[i].shadow_y = a->unkA0;
                s_shop_return[i].ground = a->unkAC;
                s_shop_return[i].y_rot = a->y_rotation;
                s_shop_return[i].kong = current_character_index[i];
                s_shop_return_count++;
            }
        }
    }

    /* --- original body, verbatim from code_3C10.c:425-437 --- */
    index = func_global_asm_80600080(map);

    if (index != -1) {
        D_global_asm_8076AEE2 = D_global_asm_8076A160[index].unk2;
        D_global_asm_8076AEE4 = D_global_asm_8076A160[index].xPosition;
        D_global_asm_8076AEE8 = D_global_asm_8076A160[index].yPosition;
        D_global_asm_8076AEEC = D_global_asm_8076A160[index].zPosition;
        D_global_asm_8076AEF0 = D_global_asm_8076A160[index].yRotation;
    } else {
        D_global_asm_8076AEE2 = 0;
    }

    /* Work out WHO walked in, now that the original body has resolved the
     * destination's entry record.
     *
     * The first attempt used cc_player_index here on the assumption that this
     * runs inside the entering player's own tick. That was wrong - DK walking
     * into Funky's produced Diddy's cutscene, so the index belonged to another
     * player. The shop transition is requested from the loading-zone controller,
     * which is an ACTOR, so there is no player context to read.
     *
     * What IS available is the record just loaded above:
     * D_global_asm_8076AEE4/E8/EC is the position associated with the
     * destination map's exit, i.e. the spot in THIS map the player is put back
     * on when they come out - the hut's doorway. Whoever is standing nearest it
     * is the player who just walked in. That needs no extra patch and no
     * assumption about calling context. */
    /* Guarded on the record having been FOUND, not on its unk2 field. The first
     * version tested D_global_asm_8076AEE2 != 0, which was an invented guard and
     * silently skipped every shop: the log showed the position-save block above
     * running while this one never did. unk2 is legitimately 0 for these
     * entries. When index is -1 the exit coordinates are stale from a previous
     * lookup, so there is nothing meaningful to measure against and the shop
     * simply falls back to whatever Kong is in slot 0, as it did before. */
    /* 2026-11-01: generalised from shops to EVERY single-player detour (user: "if
     * you go into Beaver Brawl as player 2, the mode starts as player 1"), and
     * the door-distance guess demoted to a last resort - it never ran for the
     * Funky's entry that prompted this (see func_global_asm_8072EA90 above).
     * Resolution, first that answers:
     *   1. trig - a loading zone fired THIS frame; its patch recorded who was in it.
     *   2. self - the request came from a player's own tick (gCurrentActorPointer
     *             is that player's Actor), e.g. a pad dispatched to the player.
     *   3. near - the request came from an object (bonus barrel, battle-crown
     *             pad); whoever stands nearest that object touched it.
     *   4. door - shops only, the old record-based guess, when index was found.
     * Logged on every resolution, so silence on a detour means 805FF5A0 was
     * not on that transition's path at all. */
    if (s_we_forced_multiplayer && map_is_splitscreen_eligible(current_map)
            && !map_is_splitscreen_eligible(map) && character_change_array != NULL) {
        extern Actor *gCurrentActorPointer;
        u8 i;
        u8 best = 0xFF;
        const char *how = "none";
        f32 best_d2 = 0.0f;
        f32 ox = 0.0f, oy = 0.0f, oz = 0.0f;
        u8 have_origin = 0;

        if ((s_trigger_player != 0xFF) && (s_trigger_frame == object_timer)
                && (s_trigger_player < cc_number_of_players)) {
            best = s_trigger_player;
            how = "trig";
        }
        if (best == 0xFF && gCurrentActorPointer != NULL) {
            for (i = 0; i < cc_number_of_players && i < MAX_SPLITSCREEN_PLAYERS; i++) {
                if (character_change_array[i].playerPointer == gCurrentActorPointer) {
                    best = i;
                    how = "self";
                }
            }
        }
        /* Shops are requested by the loading-zone controller actor, whose
         * position means nothing, so the door record outranks "near" there. */
        if (best == 0xFF && map_is_single_kong_shop(map) && index != -1) {
            ox = D_global_asm_8076AEE4;
            oy = D_global_asm_8076AEE8;
            oz = D_global_asm_8076AEEC;
            have_origin = 1;
            how = "door";
        }
        if (best == 0xFF && !have_origin && gCurrentActorPointer != NULL) {
            ox = gCurrentActorPointer->x_position;
            oy = gCurrentActorPointer->y_position;
            oz = gCurrentActorPointer->z_position;
            have_origin = 1;
            how = "near";
        }
        if (best == 0xFF && have_origin) {
            for (i = 0; i < cc_number_of_players && i < MAX_SPLITSCREEN_PLAYERS; i++) {
                Actor *a = character_change_array[i].playerPointer;
                f32 dx, dy, dz, d2;
                if (a == NULL || !character_change_array[i].does_player_exist) {
                    continue;
                }
                dx = a->x_position - ox;
                dy = a->y_position - oy;
                dz = a->z_position - oz;
                d2 = (dx * dx) + (dy * dy) + (dz * dz);
                if (best == 0xFF || d2 < best_d2) {
                    best = i;
                    best_d2 = d2;
                }
            }
        }
        s_trigger_player = 0xFF;
        if (best != 0xFF) {
            s_shop_entry_kong = current_character_index[best];
        }
        /* Co-op boss fight (2026-12-08): the boss's Kong, from the door check's own table. */
        s_boss_kong = 0xFF;
        if (map_is_coop_boss(map)) {
            s32 level = getLevelIndex(D_global_asm_8076A0AB, FALSE);
            if (level >= 8) {
                level = 0;
            }
            s_boss_kong = D_global_asm_807446F0[level];
        } else if (map_coop_race_kong(map) != 0xFF) {
            /* Co-op beetle race (2026-12-19): the race's own Kong, whoever walked in. */
            s_boss_kong = map_coop_race_kong(map);
        }
        recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=detour to=%d how=%s kong=%d req=%X req_type=%d\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players,
            (best == 0xFF) ? -1 : (int)best, (int)map, how,
            (best == 0xFF) ? -1 : (int)s_shop_entry_kong,
            (u32)gCurrentActorPointer,
            (gCurrentActorPointer != NULL) ? (int)gCurrentActorPointer->unk58 : -1);
    }

    /* Co-op race Try Again (2026-12-19): A on the Try Again dialog reloads the race map from itself
     * (806ACCE8 -> 805FF378(current_map, 0)). The block above only captures on leaving a
     * splitscreen map, so without this the retry would come back single player. Everyone stays in,
     * as the race's Kong; the positions saved on the way in are untouched (the restore is held off
     * while on a co-op single-Kong map) and still apply on the way out. */
    if (s_we_forced_multiplayer && cc_number_of_players >= 2 && map == current_map
            && map_coop_race_kong(map) != 0xFF) {
        s_boss_kong = map_coop_race_kong(map);
        recomp_printf("[SS] t=%d m=%d np=%d p=* ev=race_retry kong=%d\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)s_boss_kong);
    }
}

/* Called from splitscreen_decide_player_count() once current_map is the
 * destination. Returns the Kong the shop should show, or 0xFF for "not a shop
 * / nothing captured". */
static u8 splitscreen_take_shop_kong(void) {
    u8 kong;

    /* Any single-player detour now, not only shops (2026-11-01): a bonus barrel,
     * a battle arena or a boss door should play as the Kong who went in. The
     * capture in 805FF5A0 only fires when leaving a splitscreen map for a
     * non-splitscreen one, and this consumes it, so it cannot leak into an
     * unrelated later load. */
    kong = s_shop_entry_kong;
    s_shop_entry_kong = 0xFF;
    return kong;
}


/* --------------------------------------------------------------------------
 * TEMPORARY instrumentation of the pad consumer that ACTUALLY RUNS.
 *
 * func_global_asm_806E56EC is the function that reads the shared pad record and
 * starts a warp. It has exactly two callers. The first attempt instrumented
 * func_global_asm_806E2F3C - and it logged NOTHING across a whole session, so
 * that caller is never reached. By elimination the live path is
 * func_global_asm_806E4D84, which is what this replaces.
 *
 * What is already established from runtime data:
 *   - the sparkle actor and the owner plant both work: the patched behaviour
 *     runs (actor=60 = ACTOR_BANAPORTER), reaches its case 1, pumps the owner,
 *     and walks its own progress 0 -> 4.
 *   - across 139 logged warps, owner was 1 EVERY time and 2 never. Player 2
 *     never initiates a warp at all, so the fault is upstream of the actor.
 *   - Monkey Smash has working pads (confirmed by screenshots) but never spawns
 *     ACTOR_BANAPORTER, so its pads run a different mechanism - which is why
 *     the pad TYPE is worth capturing here for comparison.
 *
 * This logs, at the moment the pad is consulted: which player is asking, what
 * the shared record holds for them, and whether a warp was taken. It fires in
 * Kong Battle too, so the working case can finally be compared line for line.
 *
 * 65 instructions (0x104 in DK64Syms/dump.toml), matched C, patched by nothing
 * else; body reproduced verbatim from code_E4090.c:1573-1585.
 * ------------------------------------------------------------------------ */

extern s32 func_global_asm_806E56EC(void);
extern u8 s_pad_retarget_hits;  /* defined with the emitter fix below */
extern Actor *gCurrentActorPointer;
extern void playAnimation(Actor *, s32);
extern f32 D_global_asm_807531E0[];
extern f32 D_global_asm_807534D4[];
extern f32 D_global_asm_807534B8[];

RECOMP_PATCH void func_global_asm_806E4D84(void) {
    s32 pad_before;
    s32 type_before;
    s32 used;
    /* SS-INSTR BEGIN */
    Actor *ss_saved_p1;
    s32 ss_swap_p1;
    /* SS-INSTR END */

    pad_before = (s32)D_global_asm_807FBB70.unk2;
    type_before = (s32)D_global_asm_807FBB70.unk14;
    /* SS-INSTR BEGIN */
    /* @recomp: Splitscreen - the Gorilla Gone pad and the launch-pad sparkle act on the player
     * who is ON the pad (batch 2, 2026-11-27). 806E56EC runs in that player's own tick, but its
     * case 4 calls 806F1250(gPlayerPointer) (code_E4090.c:1810) and its case 0 calls
     * 80686CF8(gPlayerPointer) (:1831); gPlayerPointer is always player 1. So player 2's Chunky
     * on a Gorilla Gone pad turned PLAYER 1 invisible and set player 1's unk1F0 0x40, while the
     * duration went into player 2's PaaD->unk1FE - player 1's countdown (806CB53C,
     * code_CEAE0.c:740-756) then ran on a stale unk1FE and the GORILLA_GONE music could stick.
     * Swapping only for types 4 and 0 leaves bananaports/warps/exits (9/5/3/10) untouched. */
    ss_saved_p1 = gPlayerPointer;
    ss_swap_p1 = s_we_forced_multiplayer && (cc_number_of_players >= 2) && (pad_before != 0)
              && ((type_before == 4) || (type_before == 0))
              && (gCurrentActorPointer != NULL) && (gCurrentActorPointer != gPlayerPointer);
    if (ss_swap_p1) {
        gPlayerPointer = gCurrentActorPointer;
    }
    /* SS-INSTR END */
    used = func_global_asm_806E56EC();
    /* SS-INSTR BEGIN */
    if (ss_swap_p1) {
        gPlayerPointer = ss_saved_p1;
    }
    /* SS-INSTR END */

    recomp_printf("[padc] mode=%d player=%d retargets=%d pad=%d type=%d used=%d state=%d\n",
        (int)s_we_forced_multiplayer, (int)cc_player_index, (int)s_pad_retarget_hits,
        (int)pad_before, (int)type_before, (int)used,
        (int)gCurrentActorPointer->control_state);

    if (!used) {
        if (extra_player_info_pointer->unkC8 == -1) {
            if (current_character_index[cc_player_index] != 6 || gCurrentActorPointer->unkB8 < D_global_asm_807531E0[D_global_asm_807FD584]) {
                gCurrentActorPointer->control_state = 0x3C;
                gCurrentActorPointer->control_state_progress = 0;
                playAnimation(gCurrentActorPointer, 0xA);
                extra_player_info_pointer->unk48 = D_global_asm_807534D4[D_global_asm_807FD584];
            }
            extra_player_info_pointer->unk30 = D_global_asm_807534B8[D_global_asm_807FD584];
        }
    }
}




/* ==========================================================================
 * THE BANANAPORT FIX — send the pad collision to the player who is on the pad
 *
 * This is the whole bug, and it is one argument. Compare the two emitters:
 *
 *   Adventure bananaport, prop-script opcode 0x49 (code_42630.c:1754):
 *       func_global_asm_8067ABC0(NULL, character_change_array->playerPointer, ...)
 *                                     ^^^^ character_change_array[0] - ALWAYS player 1
 *
 *   Kong Battle arena pad (propScripts.c:2318-2336):
 *       temp_v0 = func_global_asm_8064BCB0(arg1, arg3);   // resolve who is on it
 *       func_global_asm_8067ABC0(0, character_change_array[temp_v0].playerPointer, 9, ...)
 *
 * That is why Monkey Smash works and Adventure does not: the Adventure emitter
 * deposits the pad collision into player 1's actor collision queue no matter who
 * actually stepped on the pad. Kong Battle resolves the player first, using
 * per-player state that already exists on the Actor - `locked_to_pad`, `unk10C`
 * and `unk10E` (structs.h:1468-1471).
 *
 * It also explains every symptom precisely. Player 2 finds the record empty NOT
 * because player 1 consumed it first - the record's whole lifetime is a single
 * actor's slot in the actor loop, reset and refilled from that actor's own queue
 * by func_global_asm_806794EC (code_7CA80.c:508), so the ordering is already
 * correct by construction - but because nothing was ever queued for player 2.
 * And player 1 warps while standing on nothing because the node landed in
 * player 1's queue regardless of where player 1 was.
 *
 * The fix goes in func_global_asm_8067ABC0 (code_7CA80.c:1167, 0x78 = 30
 * instructions, matched, and the SHARED choke point - it has exactly two callers
 * in the entire ROM, one per emitter). Retarget the collision to the player who
 * is actually standing on the pad. arg5/arg6/arg7 are the pad's own live
 * position, and a player standing on it has locked_to_pad == 1, so "the
 * locked-to-pad player nearest that position" identifies them without needing
 * the prop id that the resolver would want.
 *
 * Gated on s_we_forced_multiplayer, so the Kong Battle call - which already
 * passes the right player - is untouched, and on a toggle so this can be ruled
 * out without a rebuild.
 *
 * AN EARLIER ATTEMPT AT THIS WAS WRONG and is worth recording: it patched
 * func_global_asm_8067BA3C / func_global_asm_8067B4C8 believing that to be the
 * writer of the shared record. It is not - it is the ACTOR_BANAPORTER sparkle
 * behaviour, which only exists *during* a warp. The real writer is
 * func_global_asm_806794EC, and the real defect is upstream of it, in which
 * queue the collision is posted to.
 * ========================================================================== */

/* Squared, to avoid a sqrt. Sized from measured data across two sessions.
 *
 * The reference point is D_global_asm_807F621C/6220/6224 - the position of the
 * prop whose script is executing - and the distance from a player genuinely on
 * that pad turns out to vary a lot: 18, 600, 1660, 7900 and 22896 have all been
 * logged (4 to 151 units). A first attempt at 150 units rejected the 22896 case
 * by a hair and the warp silently did nothing.
 *
 * A player who is NOT on the pad logs 500,000 and up - the two populations are
 * three orders of magnitude apart, so 300 units squared separates them with
 * margin on both sides. It still rejects the case where the emitter fires with
 * nobody near it, where retargeting would be wrong and vanilla behaviour is the
 * safer answer.
 *
 * If this ever proves too crude, the precise fix is prop IDENTITY rather than
 * proximity, which is what Kong Battle does: func_global_asm_8064BCB0 compares
 * player->unk10C / unk10E against the prop id. That id is the third parameter
 * of func_global_asm_8063FA48 and is live at the emitter call site
 * (jal 0x8067ABC0 at vram 0x80641584, with the target player loaded into $a1 at
 * 0x8064156C), but that function is unmatched so reaching it needs a us.toml
 * hook rather than a mod patch. */
#define SPLITSCREEN_PAD_RADIUS_SQ (300.0f * 300.0f)

/* SUPERSEDED as of the us.toml identity hook - now defaults OFF.
 *
 * The proximity retarget below was always an approximation: it picked the player
 * nearest the pad and needed an absolute radius to decide "nobody is on it". That
 * radius was mis-sized twice (150 rejected a real hit at 151 units; 300 was a
 * guess made from one session's numbers), and it is the prime suspect for the
 * Troff 'n' Scoff / hippo pad going dead for BOTH Kongs.
 *
 * The replacement is exact rather than approximate. us.toml now hooks
 * func_global_asm_8063FA48 at vram 0x80641578 - after the emitter has loaded
 * $a1 = character_change_array[0].playerPointer (0x8064156C, hardcoded index 0,
 * the actual bug) and before the jal - and re-runs the prop-script CONDITION's
 * own identity test: match player->unk10C against the prop id that the prologue
 * saved at 0xD0($sp). No distance, no threshold. See the long comment in us.toml.
 *
 * Left in place, off, so the proximity path can be restored in one line if the
 * identity hook turns out to miss a pad type. */
static u8 s_pad_retarget_enabled = 0;
/* Counted so the [padc] probe can show the fix is firing at all. */
u8 s_pad_retarget_hits = 0;

/* The queued collision payload. Declared locally because the decomp defines it
 * inside code_7CA80.c (lines 1043-1049) rather than in a header; copied verbatim
 * from there, and its layout is confirmed by the offsets the real writer
 * func_global_asm_806794EC reads back (+0x0/+0x4/+0x8 floats, +0xC/+0xE s16). */
typedef struct {
    f32 unk0;
    f32 unk4;
    f32 unk8;
    s16 unkC;
    s16 unkE;
} SsPadPayload;

extern void func_global_asm_80679200(Actor *, Actor *, s32, u8, s32, void *);
/* The ROM symbol is _malloc (DK64Syms/dump.toml:1278); patches/patches_draw.c:348
 * declares it the same way. */
extern void *_malloc(s32 size);

/* Squared distance from player `i` to a point, or -1 if that player has no
 * actor. Only used by the diagnostic below. */
static s32 ss_pad_d2(u8 i, f32 x, f32 y, f32 z) {
    Actor *p;
    f32 dx, dy, dz;

    if (i >= cc_number_of_players || character_change_array == NULL) {
        return -1;
    }
    p = character_change_array[i].playerPointer;
    if (p == NULL) {
        return -1;
    }
    dx = p->x_position - x;
    dy = p->y_position - y;
    dz = p->z_position - z;
    return (s32)((dx * dx) + (dy * dy) + (dz * dz));
}

RECOMP_PATCH void func_global_asm_8067ABC0(Actor *arg0, Actor *arg1, u8 arg2, s16 arg3, s16 arg4, f32 arg5, f32 arg6, f32 arg7) {
    SsPadPayload *temp_v0;

    if (s_pad_retarget_enabled && s_we_forced_multiplayer && character_change_array != NULL) {
        u8 i;
        u8 best = 0xFF;
        f32 best_d2 = 0.0f;

        for (i = 0; i < cc_number_of_players && i < MAX_SPLITSCREEN_PLAYERS; i++) {
            Actor *p = character_change_array[i].playerPointer;
            f32 dx, dy, dz, d2;

            if (p == NULL || !character_change_array[i].does_player_exist) {
                continue;
            }
            /* NO locked_to_pad FILTER - it was tried and is wrong, refuted by
             * the decision log:
             *
             *   chosen=-1 | p0 lock=1 d2=1024181 | p1 lock=0 d2=600
             *   chosen=-1 | p0 lock=0 d2=600     | p1 lock=1 d2=525276
             *
             * The player standing ON the pad (d2=600, about 24 units) reads
             * lock=0, while a player a thousand units away reads lock=1 because
             * they are locked to some OTHER pad. The flag means "locked to a
             * pad", not "locked to THIS pad" - that is what unk10C is for - so
             * filtering on it rejected the right player and would have accepted
             * the wrong one. Distance to this pad is the reliable signal, and it
             * is unambiguous: on-pad measures d2 in the hundreds, off-pad in the
             * hundreds of thousands. */
            dx = p->x_position - arg5;
            dy = p->y_position - arg6;
            dz = p->z_position - arg7;
            d2 = (dx * dx) + (dy * dy) + (dz * dz);
            if (best == 0xFF || d2 < best_d2) {
                best = i;
                best_d2 = d2;
            }
        }

        /* Report the DECISION, not just a count. The count saturated at its cap
         * and told me nothing about why player 2's warp is intermittent. This
         * shows, for each emitter firing: the pad type, who was chosen, and
         * every player's locked_to_pad and squared distance to the pad - which
         * is exactly what decides the outcome. Throttled to changes so standing
         * on a pad does not flood the log. */
        {
            static u8 s_last_logged = 0xFE;
            u8 chosen = (best != 0xFF && best_d2 <= SPLITSCREEN_PAD_RADIUS_SQ) ? best : 0xFF;
            if (chosen != s_last_logged) {
                s_last_logged = chosen;
                recomp_printf("[retgt] type=%d chosen=%d | p0 lock=%d d2=%d | p1 lock=%d d2=%d\n",
                    (int)arg2, (int)(s8)chosen,
                    (int)((character_change_array[0].playerPointer)
                          ? character_change_array[0].playerPointer->locked_to_pad : -1),
                    (int)ss_pad_d2(0, arg5, arg6, arg7),
                    (int)((cc_number_of_players > 1 && character_change_array[1].playerPointer)
                          ? character_change_array[1].playerPointer->locked_to_pad : -1),
                    (int)ss_pad_d2(1, arg5, arg6, arg7));
            }
        }

        if (best != 0xFF && best_d2 <= SPLITSCREEN_PAD_RADIUS_SQ
                && character_change_array[best].playerPointer != arg1) {
            arg1 = character_change_array[best].playerPointer;
            if (s_pad_retarget_hits < 250) {
                s_pad_retarget_hits++;
            }
        }
    }

    /* --- original body, verbatim from code_7CA80.c:1167-1177 --- */
    temp_v0 = _malloc(sizeof(SsPadPayload));
    temp_v0->unk0 = arg5;
    temp_v0->unk4 = arg6;
    temp_v0->unk8 = arg7;
    temp_v0->unkC = arg3;
    temp_v0->unkE = arg4;
    func_global_asm_80679200(arg1, arg0, 0x800000, arg2, 1, temp_v0);
}
