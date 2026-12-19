#ifndef KONG_UNLOCKS_H
#define KONG_UNLOCKS_H

#include "PR/ultratypes.h"
#include "enums.h"

#define KONG_DK     0
#define KONG_DIDDY  1
#define KONG_LANKY  2
#define KONG_TINY   3
#define KONG_CHUNKY 4
#define KONG_COUNT  5

/* Krusha co-op (2026-11-27). current_character_index 5 is Krusha: D_global_asm_8075C410[5] =
 * {ACTOR_KRUSHA (7), class 5, model 0xDB}, and func_global_asm_806C8E58(7) yields 5 natively. He
 * is CHUNKY'S DOUBLE - he plays on Chunky's progress record and is never in play at the same
 * time as Chunky - and exists only in Adventure splitscreen. He is NOT counted by KONG_COUNT:
 * unlocked_mask / unlocked_kongs stay the five real Kongs. 6/7 are the Rambi/Enguarde
 * transforms and are never a valid player character here. */
#define KONG_KRUSHA 5

/* Vanilla sets this GLOBAL flag (code_135D30.c:299, via func_global_asm_807311C4) once 15 of
 * the 20 fairy permflags are set; it unlocks Krusha in the Kong Battle Mystery menu. It is
 * cartridge-wide, not per save file. */
#define FLAG_KRUSHA_AVAILABLE GLOBALFLAG_KRUSHA_MENU

/* Real permanent-flag ids for "has this Kong been unlocked", verified
 * against lib/dk64_decomp/include/enums.h's PERMFLAG_KONG_* constants
 * (PERMFLAG_KONG_DIDDY = 0x6, PERMFLAG_KONG_TINY = 0x42,
 * PERMFLAG_KONG_LANKY = 0x46, PERMFLAG_KONG_CHUNKY = 0x75). DK has no
 * unlock flag - he's always playable. */
#define FLAG_KONG_DIDDY  PERMFLAG_KONG_DIDDY
#define FLAG_KONG_LANKY  PERMFLAG_KONG_LANKY
#define FLAG_KONG_TINY   PERMFLAG_KONG_TINY
#define FLAG_KONG_CHUNKY PERMFLAG_KONG_CHUNKY

#define KONG_BIT_DK     (1 << KONG_DK)
#define KONG_BIT_DIDDY  (1 << KONG_DIDDY)
#define KONG_BIT_LANKY  (1 << KONG_LANKY)
#define KONG_BIT_TINY   (1 << KONG_TINY)
#define KONG_BIT_CHUNKY (1 << KONG_CHUNKY)

typedef struct {
    u8 unlocked_mask;         /* Bitfield of unlocked Kongs (1 << kong_id) */
    u8 unlocked_count;        /* Total number of unlocked Kongs (1..5) */
    u8 unlocked_kongs[KONG_COUNT]; /* List of unlocked Kong IDs in order */
    u8 krusha_available;      /* FLAG_KRUSHA_AVAILABLE (global) is set */
    /* Characters that each give a player: unlocked_kongs in order, then KONG_KRUSHA when Krusha
     * is available and Chunky is NOT unlocked (once Chunky is unlocked Krusha is only his Tag
     * Barrel alternative). At most 4 Kongs + Krusha = 5 entries. The player count and the fresh
     * Kong assignment use this, not unlocked_count. */
    u8 roster_count;
    u8 roster[KONG_COUNT];
} UnlockedKongsInfo;

/* Function to check which Kongs are currently unlocked in the active save */
UnlockedKongsInfo get_unlocked_kongs(void);

/* Helper to check if a specific Kong is unlocked */
u8 is_kong_unlocked(u8 kong_id);

/* May a player be this character in Adventure co-op? 0-4: that Kong is unlocked. KONG_KRUSHA:
 * Krusha is available. Anything else (6/7 transforms, 0xFF "no record"): no. Does NOT check the
 * Chunky/Krusha exclusivity - that is a property of the whole set of players. */
u8 kong_character_allowed(const UnlockedKongsInfo *info, u8 character);

#endif /* KONG_UNLOCKS_H */
