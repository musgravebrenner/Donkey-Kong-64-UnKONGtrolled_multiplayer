#ifndef TAG_BARREL_HOOK_H
#define TAG_BARREL_HOOK_H

#include "PR/ultratypes.h"
#include "kong_unlocks.h"
#include "player_alloc.h"

/* Function to evaluate whether Tag Barrel swapping is allowed for current player */
u8 can_player_use_tag_barrel(u8 player_index);

/* Filter valid swap target Kongs for Tag Barrel selection */
u8 get_valid_tag_barrel_kongs(u8 player_index, u8 *out_valid_kongs);

/* Hook for Tag Barrel interaction check */
u8 check_tag_barrel_entry_allowed(u8 player_index);

#endif /* TAG_BARREL_HOOK_H */
