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
} UnlockedKongsInfo;

/* Function to check which Kongs are currently unlocked in the active save */
UnlockedKongsInfo get_unlocked_kongs(void);

/* Helper to check if a specific Kong is unlocked */
u8 is_kong_unlocked(u8 kong_id);

#endif /* KONG_UNLOCKS_H */
