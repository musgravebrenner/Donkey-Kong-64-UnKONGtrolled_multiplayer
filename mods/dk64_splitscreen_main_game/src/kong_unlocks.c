#include "kong_unlocks.h"

extern u8 isFlagSet(s16 flagIndex, u8 flagType);

UnlockedKongsInfo get_unlocked_kongs(void) {
    UnlockedKongsInfo info;
    info.unlocked_mask = KONG_BIT_DK; /* DK is always unlocked */
    info.unlocked_count = 0;

    /* Check Diddy unlock flag */
    if (isFlagSet(FLAG_KONG_DIDDY, FLAG_TYPE_PERMANENT)) {
        info.unlocked_mask |= KONG_BIT_DIDDY;
    }

    /* Check Lanky unlock flag */
    if (isFlagSet(FLAG_KONG_LANKY, FLAG_TYPE_PERMANENT)) {
        info.unlocked_mask |= KONG_BIT_LANKY;
    }

    /* Check Tiny unlock flag */
    if (isFlagSet(FLAG_KONG_TINY, FLAG_TYPE_PERMANENT)) {
        info.unlocked_mask |= KONG_BIT_TINY;
    }

    /* Check Chunky unlock flag */
    if (isFlagSet(FLAG_KONG_CHUNKY, FLAG_TYPE_PERMANENT)) {
        info.unlocked_mask |= KONG_BIT_CHUNKY;
    }

    /* Build ordered list of unlocked Kongs */
    for (u8 i = 0; i < KONG_COUNT; i++) {
        if (info.unlocked_mask & (1 << i)) {
            info.unlocked_kongs[info.unlocked_count++] = i;
        }
    }

    return info;
}

u8 is_kong_unlocked(u8 kong_id) {
    if (kong_id >= KONG_COUNT) {
        return 0;
    }
    UnlockedKongsInfo info = get_unlocked_kongs();
    return (info.unlocked_mask & (1 << kong_id)) != 0;
}
