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

    /* Krusha (2026-11-27). A GLOBAL flag: the fork's isFlagSet patch special-cases only 0x1C
     * (patches/sound_options_patches.c:1124) and getFlagBlockAddress(FLAG_TYPE_GLOBAL) is never
     * redirected to the throwaway buffer, so this reads the real value at map load. */
    info.krusha_available = isFlagSet(FLAG_KRUSHA_AVAILABLE, FLAG_TYPE_GLOBAL) ? 1 : 0;

    /* The player roster: every unlocked Kong, plus Krusha as an EXTRA player only while Chunky is
     * locked (DK + Krusha = 2 players with only DK unlocked). With Chunky locked there are at
     * most 4 Kongs, so this never exceeds KONG_COUNT entries. */
    info.roster_count = 0;
    for (u8 i = 0; i < info.unlocked_count; i++) {
        info.roster[info.roster_count++] = info.unlocked_kongs[i];
    }
    if (info.krusha_available && !(info.unlocked_mask & KONG_BIT_CHUNKY)) {
        info.roster[info.roster_count++] = KONG_KRUSHA;
    }

    return info;
}

u8 kong_character_allowed(const UnlockedKongsInfo *info, u8 character) {
    if (character < KONG_COUNT) {
        return (info->unlocked_mask & (1 << character)) != 0;
    }
    if (character == KONG_KRUSHA) {
        return info->krusha_available;
    }
    return 0;
}

u8 is_kong_unlocked(u8 kong_id) {
    if (kong_id >= KONG_COUNT) {
        return 0;
    }
    UnlockedKongsInfo info = get_unlocked_kongs();
    return (info.unlocked_mask & (1 << kong_id)) != 0;
}
