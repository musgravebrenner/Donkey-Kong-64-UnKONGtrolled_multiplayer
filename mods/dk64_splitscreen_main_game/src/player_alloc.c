#include "player_alloc.h"
#include "kong_unlocks.h"

/* Per-player currently-controlled Kong (vram 0x8074E77C). Indexing this
 * BEFORE the per-map player/actor spawn loop runs is what actually assigns
 * each splitscreen slot its Kong - character_change_array is a struct array
 * (camera/viewport/controller state), not a kong-id array, and must not be
 * written here. */
extern u8 current_character_index[];

u8 g_user_player_pref = MODE_AUTO_MAX;
static u8 s_active_player_kongs[MAX_SPLITSCREEN_PLAYERS] = { KONG_DK, KONG_DIDDY, KONG_LANKY, KONG_TINY };

void splitscreen_init_player_alloc(void) {
    g_user_player_pref = MODE_AUTO_MAX;
}

u8 calculate_active_player_count(u8 unlocked_count) {
    u8 capped_unlocked = (unlocked_count > MAX_SPLITSCREEN_PLAYERS) ? MAX_SPLITSCREEN_PLAYERS : unlocked_count;

    if (capped_unlocked <= 1) {
        return 1;
    }

    if (g_user_player_pref == MODE_AUTO_MAX) {
        /* Default to playing with as many players as unlocked Kongs (capped at 4) */
        return capped_unlocked;
    }

    /* Clamp user preference to total unlocked Kong count */
    if (g_user_player_pref > capped_unlocked) {
        return capped_unlocked;
    }

    return g_user_player_pref;
}

void assign_active_player_kongs(UnlockedKongsInfo *info, u8 active_count) {
    u8 i;
    /* Krusha (2026-11-27): the roster is the unlocked Kongs then, only while Chunky is locked,
     * KONG_KRUSHA (5) - so player i gets the i-th of [DK, Diddy, Lanky, Tiny, Chunky or Krusha]
     * and Chunky and Krusha are never both handed out. */
    for (i = 0; i < active_count; i++) {
        if (i < info->roster_count) {
            s_active_player_kongs[i] = info->roster[i];
            current_character_index[i] = info->roster[i];
        }
    }
}

u8 get_player_character(u8 player_index) {
    if (player_index < MAX_SPLITSCREEN_PLAYERS) {
        return s_active_player_kongs[player_index];
    }
    return KONG_DK;
}

u8 is_kong_active_player(u8 kong_id) {
    extern u8 cc_number_of_players;
    u8 i;
    for (i = 0; i < cc_number_of_players; i++) {
        if (s_active_player_kongs[i] == kong_id) {
            return 1;
        }
    }
    return 0;
}
