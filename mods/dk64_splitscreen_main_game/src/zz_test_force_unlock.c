/* TEMPORARY, testing-only: force-unlocks Diddy/Lanky/Tiny on file start so
 * splitscreen behavior can be exercised without a real playthrough, and
 * force-unlocks the native Multiplayer/Kong-Battle mode + all its Kongs so
 * that mode can be used as a baseline test of whether splitscreen with
 * multiple controllers works at all in this build, independent of this
 * mod. Not part of the shipped mod - delete this file before release.
 *
 * The multiplayer global flags are re-applied every frame, not just once on
 * file start - matching the pattern used by a known-working "unlock extras"
 * mod (github.com/fewffwa/recomp-unlock-extras-menu, which sets every
 * global flag 0x00-0x2A every frame). A one-time set on file start wasn't
 * enough to actually open Kong Battle, suggesting something re-checks or
 * resets this state more often than that. */
#include "recomp_macros.h"
#include "kong_unlocks.h"
#include "PR/ultratypes.h"

extern void setFlag(s16 flagIndex, u8 newValue, u8 flagType);

RECOMP_CALLBACK("*", "recomp_on_file_start") void zz_test_force_unlock_kongs(void) {
    recomp_printf("[splitscreen] recomp_on_file_start fired, forcing kong unlocks\n");
    setFlag(FLAG_KONG_DIDDY, 1, FLAG_TYPE_PERMANENT);
    setFlag(FLAG_KONG_LANKY, 1, FLAG_TYPE_PERMANENT);
    setFlag(FLAG_KONG_TINY, 1, FLAG_TYPE_PERMANENT);
}

RECOMP_CALLBACK("*", "dk64recomp_every_frame") void zz_test_force_unlock_multiplayer(void) {
    /* Requires the "Enable Multiplayer" technical setting to also be On -
     * isFlagSet special-cases GLOBALFLAG_MULTIPLAYER_MENU to additionally
     * check that setting (patches/sound_options_patches.c:1020-1029). */
    setFlag(GLOBALFLAG_MULTIPLAYER_MENU, 1, FLAG_TYPE_GLOBAL);
    setFlag(GLOBALFLAG_MULTIPLAYER_DIDDY, 1, FLAG_TYPE_GLOBAL);
    setFlag(GLOBALFLAG_MULTIPLAYER_LANKY, 1, FLAG_TYPE_GLOBAL);
    setFlag(GLOBALFLAG_MULTIPLAYER_TINY, 1, FLAG_TYPE_GLOBAL);
    setFlag(GLOBALFLAG_MULTIPLAYER_CHUNKY, 1, FLAG_TYPE_GLOBAL);
}
