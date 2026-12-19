#ifndef PLAYER_ALLOC_H
#define PLAYER_ALLOC_H

#include "PR/ultratypes.h"
#include "kong_unlocks.h"

#define MAX_SPLITSCREEN_PLAYERS 4

typedef enum {
    MODE_AUTO_MAX = 0, /* Auto: scale player count to unlocked Kongs up to max */
    MODE_2_PLAYER = 2,
    MODE_3_PLAYER = 3,
    MODE_4_PLAYER = 4
} SplitscreenModePreference;

/* Resets mod-local state. Call once on startup (recomp_on_init). */
void splitscreen_init_player_alloc(void);

/* Given how many characters can be played (UnlockedKongsInfo.roster_count: the unlocked Kongs
 * plus Krusha while Chunky is locked), how many splitscreen players should be active right now
 * (respecting g_user_player_pref, capped at 4). Map-load time only. */
u8 calculate_active_player_count(u8 unlocked_count);

/* Writes the first active_count unlocked Kongs into current_character_index[]
 * (and the mod's own shadow copy). Must run before the per-map player/actor
 * spawn loop (func_global_asm_806C7D40) - i.e. from the map-load hook, never
 * mid-map. */
void assign_active_player_kongs(UnlockedKongsInfo *info, u8 active_count);

u8 get_player_character(u8 player_index);
u8 is_kong_active_player(u8 kong_id);

extern u8 g_user_player_pref; /* Config preference for player count */

#endif /* PLAYER_ALLOC_H */
