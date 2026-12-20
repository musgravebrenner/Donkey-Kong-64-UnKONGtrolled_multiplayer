/* Splitscreen telemetry sampler. See ss_telemetry.h for the record format, the
 * invariant table, and the reasoning behind all of it. */

#include "recomp_macros.h"
#include "ss_telemetry.h"
#include "PR/ultratypes.h"
#include "enums.h"
/* Must follow enums.h - structs.h names the Actors enum. */
#include "structs.h"

extern CharacterChange *character_change_array;
extern Actor *gPlayerPointer;
extern u8 cc_player_index;
extern u8 cc_number_of_players;
extern u8 current_character_index[];
extern PlayerProgress D_global_asm_807FC950[4];
extern Maps current_map;
extern u8 is_cutscene_active;
extern u8 is_autowalking;
extern u8 game_mode_copy;               /* 0x80755314: the game mode in effect (enum GameModes) */
extern u32 global_properties_bitfield;

RECOMP_IMPORT("*", s32 recomp_get_effective_player_count(void));

#define SS_MAX_PLAYERS 4
/* PAD_SHARED: two players locked to one pad count only when further apart than this on x or z.
 * Two Kongs stacked on a bananaport measured 0 apart (coop_bananaport_stacked, 2026-12-18); the
 * autotest accepts an arrival within 60 of the pad centre, so 120 covers two such Kongs. */
#define SS_PAD_SHARE_DIST 120

/* The sampled state vector, one per player.
 *
 * Positions are kept twice: the truncated world coordinate is what gets logged,
 * and a quantised copy drives change detection so that merely walking does not
 * emit a record every frame. */
typedef struct {
    u8  valid;          /* does_player_exist and playerPointer both good */
    u8  control_state;
    u8  control_state_progress;
    u8  locked_to_pad;
    s16 pad_id;         /* Actor.unk10C - the prop id of the pad in use */
    s16 health;
    u8  melons;
    u8  kong;
    u32 actor;          /* Actor address: identity, for the aliasing checks */
    s32 x, y, z;
    s32 qx, qy, qz;     /* quantised, for change detection only */
} SsPlayerState;

static SsPlayerState s_cur[SS_MAX_PLAYERS];

/* TWO baselines, deliberately separate - conflating them makes both wrong.
 *
 *   s_emit  is the last state actually logged, so `state` records stay
 *           change-triggered and are updated every frame.
 *   s_sweep is the state at the previous invariant sweep, so stillness is
 *           measured over SS_INV_PERIOD frames rather than over one frame
 *           (where a walking Kong looks still on most frames). */
static SsPlayerState s_emit[SS_MAX_PLAYERS];
static SsPlayerState s_sweep[SS_MAX_PLAYERS];

static u32 s_frame = 0;
static u8  s_booted = 0;
static u8  s_last_np = 0xFF;
static s32 s_last_map = -1;
/* Display-list load (2026-12-19). Two 4P-only crashes (Frantic Factory on arrival, Japes
 * cutscene 8 in fullscreen) are write faults deep inside the draw (805FD088 -> 8062BF24 ->
 * 8062C29C -> ...), and 1P passes both. D_8076A088 is the length, in Gfx, of the frame's display
 * list as 805FE71C closes it, and D_8076A058 is the buffer capacity that 805FE544 sized at map load
 * (patches_main.c: n * 12000, or a flat 24000 when D_807FBB64 & 1). The peak is per map; ev=dl
 * fires the first time it crosses 50/75/90% so a crash right after still has the evidence. */
extern s32 D_global_asm_8076A058;
extern s32 D_global_asm_8076A088;
static s32 s_dl_peak = 0;
static u8  s_dl_band = 0;
/* Heap headroom (2026-12-19). The Factory crash above turned out to be _malloc returning NULL
 * (heap exhausted), not the display list. Arena 0's free list starts at D_807F0990 (its tail
 * field; heap.c 806111F8 best-fits along it): block +4 = free size, +8 = next. Sampled every
 * SS_HEAP_PERIOD frames; the per-map minimum is the headroom figure, and in KB. */
#define SS_HEAP_PERIOD 30
extern u8 *D_global_asm_807F0990;
static s32 s_heap_free_kb = -1;
static s32 s_heap_big_kb = -1;
static s32 s_heap_min_kb = -1;
static void ss_heap_sample(void) {
    u8 *b = D_global_asm_807F0990;
    u32 total = 0, big = 0;
    s32 n = 0;
    while (b != NULL && n < 4096) {
        u32 sz = *(u32 *)(b + 4);
        total += sz;
        if (sz > big) {
            big = sz;
        }
        b = *(u8 **)(b + 8);
        n++;
    }
    s_heap_free_kb = (s32)(total >> 10);
    s_heap_big_kb = (s32)(big >> 10);
    if (s_heap_min_kb < 0 || s_heap_free_kb < s_heap_min_kb) {
        s_heap_min_kb = s_heap_free_kb;
    }
}
/* Set by the mod each frame. Some invariants only hold once we have forced
 * Adventure splitscreen - in Kong Battle and on the character-select screen two
 * players sharing a Kong is legal, so checking it there is a false positive. */
static u8  s_adventure = 0;

/* Frames each player's quantised position has been unchanged, for SS_INV_STUCK. */
static u16 s_still_frames[SS_MAX_PLAYERS];
/* Frames each player's control_state_progress has been unchanged while sitting
 * in a non-zero control_state, for SS_INV_CS_STALL. */
static u16 s_csp_frames[SS_MAX_PLAYERS];

/* Control states a Kong legitimately sits in with frozen progress, for
 * SS_INV_CS_STALL: 0x0C standing, 0x0D walking/running, 0x57/0x58 swimming
 * (identified from the 2026-12-18 human session's state records). */
static u8 ss_cs_is_resting(u8 cs) {
    return cs == 0x0C || cs == 0x0D || cs == 0x57 || cs == 0x58;
}

typedef struct {
    u16 button;
    s8 stick_x;
    s8 stick_y;
    u8 errno_val;
} SsTelPad;
extern SsTelPad D_global_asm_807ECD10[];

/* Is player i's stick outside the dead zone? The pad is the one the game binds to
 * that player (CharacterChange.unk294, what 8067B100 hands the player code), or
 * the poll's own array D_807ECD10[i] when that pointer is not set. 16 is the
 * dead zone the input recorder uses too (recomp_api.cpp ss_record_inputs). The
 * poll zeroes the stick during a cutscene, where STUCK is suppressed anyway. */
static u8 ss_stick_deflected(u32 i) {
    SsTelPad *pad = NULL;
    s32 x, y;
    if (character_change_array != NULL) {
        u32 ptr = (u32)character_change_array[i].unk294;
        if (ptr - 0x80000000u < 0x00800000u) {
            pad = (SsTelPad *)ptr;
        }
    }
    if (pad == NULL) {
        pad = &D_global_asm_807ECD10[i];
    }
    x = pad->stick_x;
    y = pad->stick_y;
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    return (x >= 16 || y >= 16);
}

/* Latches: bit (1 << player) set while invariant `id` is currently violated for
 * that player; slot 0 carries the session-wide invariants. Logging only on the
 * 0->1 and 1->0 transitions is what stops a permanently-wedged state from
 * flooding the 64KB ring buffer. */
static u8 s_inv_latch[SS_INV__COUNT];

u32 ss_telemetry_frame_counter(void) {
    return s_frame;
}

void ss_telemetry_set_adventure(u8 adventure) {
    s_adventure = adventure;
}

u8 ss_telemetry_is_adventure(void) {
    return s_adventure;
}

static s32 ss_trunc(f32 v) {
    return (s32)v;
}

/* Floor-style divide, so quantisation does not fold negative and positive
 * coordinates onto one bucket either side of the origin. */
static s32 ss_quant(s32 v) {
    if (v < 0) {
        return -(((-v) + SS_POS_QUANT - 1) / SS_POS_QUANT);
    }
    return v / SS_POS_QUANT;
}

/* Every record goes through here, so the prefix - and therefore the parser
 * contract in tools/ss_logcheck.py - is defined in exactly one place. */
static void ss_prefix(u8 player, const char *ev) {
    if (player == 0xFF) {
        recomp_printf("[SS] t=%d m=%d np=%d p=* ev=%s",
                      (int)s_frame, (int)current_map,
                      (int)cc_number_of_players, ev);
    } else {
        recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=%s",
                      (int)s_frame, (int)current_map,
                      (int)cc_number_of_players, (int)player, ev);
    }
}

void ss_telemetry_event(u8 player, const char *ev, const char *k1, s32 v1,
                        const char *k2, s32 v2) {
#if SS_LOG_LEVEL <= 0
    (void)player; (void)ev; (void)k1; (void)v1; (void)k2; (void)v2;
#else
    ss_prefix(player, ev);
    if (k1 != NULL) {
        recomp_printf(" %s=%d", k1, (int)v1);
    }
    if (k2 != NULL) {
        recomp_printf(" %s=%d", k2, (int)v2);
    }
    recomp_printf("\n");
#endif
}

/* Report an invariant, but only on the transition into or out of violation.
 * `player` is 0xFF for session-wide invariants. `a` and `b` are context values
 * whose meaning depends on the id; DEBUGGING_PLAYBOOK.md documents each pair. */
static void ss_inv(u8 id, u8 player, u8 violated, s32 a, s32 b) {
    u8 slot = (player == 0xFF) ? 0 : player;
    u8 mask = (u8)(1 << slot);
    u8 was = (u8)(s_inv_latch[id] & mask);

    if (violated && !was) {
        s_inv_latch[id] = (u8)(s_inv_latch[id] | mask);
        ss_prefix(player, "INV");
        recomp_printf(" id=%d a=%d b=%d\n", (int)id, (int)a, (int)b);
    } else if (!violated && was) {
        s_inv_latch[id] = (u8)(s_inv_latch[id] & ~mask);
        ss_prefix(player, "INVOK");
        recomp_printf(" id=%d\n", (int)id);
    }
}

/* Read one player's state. Pure reads - telemetry must never change behaviour. */
static void ss_sample(u8 i, SsPlayerState *st) {
    Actor *p;

    st->valid = 0;
    st->actor = 0;
    st->control_state = 0;
    st->control_state_progress = 0;
    st->locked_to_pad = 0;
    st->pad_id = -1;
    st->health = -1;
    st->melons = 0;
    st->kong = 0xFF;
    st->x = st->y = st->z = 0;
    st->qx = st->qy = st->qz = 0;

    if (character_change_array == NULL) {
        return;
    }
    if (!character_change_array[i].does_player_exist) {
        return;
    }
    p = character_change_array[i].playerPointer;
    if (p == NULL) {
        return;
    }

    st->valid = 1;
    st->actor = (u32)p;
    st->control_state = p->control_state;
    st->control_state_progress = p->control_state_progress;
    st->locked_to_pad = p->locked_to_pad;
    st->pad_id = p->unk10C;
    st->x = ss_trunc(p->x_position);
    st->y = ss_trunc(p->y_position);
    st->z = ss_trunc(p->z_position);
    st->qx = ss_quant(st->x);
    st->qy = ss_quant(st->y);
    st->qz = ss_quant(st->z);
    st->kong = current_character_index[i];

    /* Inventory lives in the per-file PlayerProgress records. The mod forces
     * every player onto record 0 for shared inventory, so these SHOULD read
     * identically for everyone - which is why the parity check below is worth
     * having rather than assumed. */
    if (i < 4) {
        st->health = D_global_asm_807FC950[i].health;
        st->melons = D_global_asm_807FC950[i].melons;
    }
}

static void ss_emit_state(u8 i, const SsPlayerState *st) {
    ss_prefix(i, "state");
    recomp_printf(" valid=%d cs=%d csp=%d lock=%d padid=%d",
                  (int)st->valid,
                  (int)st->control_state, (int)st->control_state_progress,
                  (int)st->locked_to_pad, (int)st->pad_id);
    recomp_printf(" x=%d y=%d z=%d hp=%d mel=%d kong=%d actor=%x\n",
                  (int)st->x, (int)st->y, (int)st->z,
                  (int)st->health, (int)st->melons,
                  (int)st->kong, (unsigned int)st->actor);
}

static u8 ss_state_changed(const SsPlayerState *a, const SsPlayerState *b) {
    if (a->valid != b->valid) return 1;
    if (a->control_state != b->control_state) return 1;
    if (a->control_state_progress != b->control_state_progress) return 1;
    if (a->locked_to_pad != b->locked_to_pad) return 1;
    if (a->pad_id != b->pad_id) return 1;
    if (a->health != b->health) return 1;
    if (a->melons != b->melons) return 1;
    if (a->kong != b->kong) return 1;
    if (a->actor != b->actor) return 1;
    /* Position compared on the quantised grid only. */
    if (a->qx != b->qx || a->qy != b->qy || a->qz != b->qz) return 1;
    return 0;
}

/* The explicit "player 1 versus players 2-4" comparison.
 *
 * Fields fall into two policies, and the distinction is the whole point:
 *
 *   MUST MATCH  - shared by design, so a difference is a bug and is reported as
 *                 DIVERGE. Inventory is shared (all players forced onto
 *                 PlayerProgress record 0), so melons and health must agree.
 *   MAY DIFFER  - legitimately per-player: position, Kong, control state. These
 *                 appear in the periodic `cmp` record as equality flags so the
 *                 analyser can see the shape of a run, but a difference is
 *                 never itself an error. The useful signal here is the
 *                 INVERSE: dpos staying 0 while both players are being driven
 *                 means the Kongs are moving together, the signature of merged
 *                 input.
 */
static void ss_compare_to_p0(void) {
    u8 i;
    const SsPlayerState *p0 = &s_cur[0];

    for (i = 1; i < cc_number_of_players && i < SS_MAX_PLAYERS; i++) {
        const SsPlayerState *pn = &s_cur[i];

        if (!p0->valid || !pn->valid) {
            continue;
        }

        if (pn->melons != p0->melons) {
            ss_prefix(i, "DIVERGE");
            recomp_printf(" field=melons p0=%d pn=%d\n",
                          (int)p0->melons, (int)pn->melons);
        }
        if (pn->health != p0->health) {
            ss_prefix(i, "DIVERGE");
            recomp_printf(" field=health p0=%d pn=%d\n",
                          (int)p0->health, (int)pn->health);
        }

#if SS_LOG_LEVEL >= 2
        ss_prefix(i, "cmp");
        recomp_printf(" dcs=%d dcsp=%d dpos=%d dkong=%d dlock=%d dpad=%d\n",
                      (int)(pn->control_state != p0->control_state),
                      (int)(pn->control_state_progress != p0->control_state_progress),
                      (int)(pn->qx != p0->qx || pn->qy != p0->qy || pn->qz != p0->qz),
                      (int)(pn->kong != p0->kong),
                      (int)(pn->locked_to_pad != p0->locked_to_pad),
                      (int)(pn->pad_id != p0->pad_id));
#endif
    }
}

static void ss_check_invariants(void) {
    u8 i, j;
    u8 np = cc_number_of_players;
    s32 host_np;

    if (np > SS_MAX_PLAYERS) {
        np = SS_MAX_PLAYERS;
    }

    /* Session-wide: the game's committed count against what the host believes
     * is connected. The lesson from the player-count work was to measure the
     * COMMITTED value and never the source global, so this compares the two
     * ends of that pipeline directly. */
    host_np = recomp_get_effective_player_count();
    /* Only while Adventure mode is IN EFFECT (2026-12-13). The logo, the DK Rap, the attract demo
     * and the main menu are single player by design, so with 2+ controllers this fired at boot
     * on every run (t=8 on map 40, t=696 on map 80 in the first automated runs) and "recovered"
     * on arrival, so every co-op log reported a COUNT_HOST failure. Gating on game_mode was not
     * enough: game_mode is the REQUESTED mode, and confirming a save file (807144B8) sets it to 6
     * while the main menu (np=0) is still loaded, so it fired at t=728 on map 80 instead.
     * game_mode_copy is the mode in effect; the map load copies it (code_114270.c:565). Kong
     * Battle also runs in Adventure mode (code_117880.c:684-688), so it stays covered. */
    ss_inv(SS_INV_COUNT_HOST, 0xFF,
           (u8)(game_mode_copy == GAME_MODE_ADVENTURE && host_np > 0 &&
                host_np != (s32)cc_number_of_players),
           (s32)cc_number_of_players, host_np);

    /* gPlayerPointer is written in exactly one place, under `if (i == 0)`, so it
     * is permanently player 1, and a large amount of actor-behaviour code reads
     * it meaning exactly that. If it ever stops equalling player 0's Actor then
     * every one of those call sites silently changed meaning - which is the
     * regression that made a central fix unshippable. */
    if (s_cur[0].valid) {
        ss_inv(SS_INV_GPLAYER_P0, 0xFF,
               (u8)((u32)gPlayerPointer != s_cur[0].actor),
               (s32)(u32)gPlayerPointer, (s32)s_cur[0].actor);
    }

    for (i = 0; i < np; i++) {
        /* A slot below the player count that does not exist means player
         * allocation did not complete. */
        ss_inv(SS_INV_EXIST_GAP, i,
               (u8)(character_change_array != NULL &&
                    !character_change_array[i].does_player_exist),
               (s32)i, (s32)np);

        ss_inv(SS_INV_PTR_NULL, i,
               (u8)(character_change_array != NULL &&
                    character_change_array[i].does_player_exist &&
                    character_change_array[i].playerPointer == NULL),
               (s32)i, 0);

        if (!s_cur[i].valid) {
            continue;
        }

        /* Two players sharing one Actor: the merged-input failure mode. */
        {
            u8 alias = 0;
            s32 other = -1;
            for (j = 0; j < np; j++) {
                if (j != i && s_cur[j].valid && s_cur[j].actor == s_cur[i].actor) {
                    alias = 1;
                    other = (s32)j;
                    break;
                }
            }
            ss_inv(SS_INV_PTR_ALIAS, i, alias, other, (s32)s_cur[i].actor);
        }

        /* Two players as the same Kong. Only a bug once we have forced
         * Adventure splitscreen: Kong Battle and character-select legitimately
         * allow it. */
        {
            u8 alias = 0;
            s32 other = -1;
            if (s_adventure) {
                for (j = 0; j < np; j++) {
                    /* Krusha (5) is Chunky's (4) double and never in play alongside him (2026-11-27). */
                    if (j != i && s_cur[j].valid && (s_cur[j].kong == s_cur[i].kong
                        || (s_cur[j].kong == 4 && s_cur[i].kong == 5)
                        || (s_cur[j].kong == 5 && s_cur[i].kong == 4))) {
                        alias = 1;
                        other = (s32)j;
                        break;
                    }
                }
            }
            ss_inv(SS_INV_KONG_ALIAS, i, alias, other, (s32)s_cur[i].kong);
        }

        /* Two players engaged with the same pad id: the shared-pad class of
         * bug, where one player's occupancy is consumed by another.
         *
         * Only when they are apart (> SS_PAD_SHARE_DIST on x or z): two Kongs
         * standing on one pad are both legitimately locked to it. Since the
         * 2026-12-18 bananaport fix that is supported play - coop_bananaport_stacked
         * lands player 2 on the pad player 1 waits on, and the unrestricted check
         * failed that run (t=1200 m=34 a=1 b=19) with both Kongs at the pad's
         * centre. A pad is a few dozen units across; a leaked lock puts one
         * player wherever they really are. */
        {
            u8 shared = 0;
            s32 other = -1;
            if (s_cur[i].locked_to_pad != 0 && s_cur[i].pad_id >= 0) {
                for (j = 0; j < np; j++) {
                    s32 dx = s_cur[j].x - s_cur[i].x;
                    s32 dz = s_cur[j].z - s_cur[i].z;
                    if (dx < 0) dx = -dx;
                    if (dz < 0) dz = -dz;
                    if (j != i && s_cur[j].valid &&
                        s_cur[j].locked_to_pad != 0 &&
                        s_cur[j].pad_id == s_cur[i].pad_id &&
                        (dx > SS_PAD_SHARE_DIST || dz > SS_PAD_SHARE_DIST)) {
                        shared = 1;
                        other = (s32)j;
                        break;
                    }
                }
            }
            ss_inv(SS_INV_PAD_SHARED, i, shared, other, (s32)s_cur[i].pad_id);
        }

        /* Inventory parity - the check that would have caught player 2 spawning
         * with one melon of capacity instead of three. */
        ss_inv(SS_INV_MELON_PARITY, i,
               (u8)(i > 0 && s_cur[0].valid && s_cur[i].melons != s_cur[0].melons),
               (s32)s_cur[0].melons, (s32)s_cur[i].melons);

        /* Wedged player, measured across sweeps and suppressed during
         * cutscenes, where standing still is correct. Only a Kong whose stick
         * asks it to move counts (2026-12-18): before, a Kong left standing on
         * purpose tripped it - player 2 idling while coop_smoke drove player 1,
         * and the user's own pause before the Army Dillo fight (656 still frames,
         * no cutscene flag) - so STUCK meant "nobody touched the pad". */
        if (ss_stick_deflected(i) &&
            s_cur[i].qx == s_sweep[i].qx && s_cur[i].qy == s_sweep[i].qy &&
            s_cur[i].qz == s_sweep[i].qz) {
            if (s_still_frames[i] < 0xFFF0) {
                s_still_frames[i] = (u16)(s_still_frames[i] + SS_INV_PERIOD);
            }
        } else {
            s_still_frames[i] = 0;
        }
        ss_inv(SS_INV_STUCK, i,
               (u8)(s_still_frames[i] >= SS_STUCK_FRAMES && !is_cutscene_active),
               (s32)s_still_frames[i], (s32)s_cur[i].control_state);

        /* Frozen control-state progress. control_state_progress is how the game
         * advances a multi-step action (entering a barrel, a warp, a shop), so a
         * player parked in a non-zero control_state whose progress never
         * advances is stuck mid-action - the Tag Barrel symptom. The states a
         * Kong rests in are left out (2026-12-18): they keep their progress for as
         * long as the Kong stands, runs or swims, so they fired on every idle or
         * steadily running Kong (an autotest's idle player 2 at cs 12, the user's
         * run through Japes at cs 13 csp 1, t=7192). Read from a 1P session's
         * state records: 0x0C standing, 0x0D walking/running, 0x57/0x58
         * swimming. Barrels (0x42), warps (0x52) and the rest still count. */
        if (s_cur[i].control_state != 0 && !ss_cs_is_resting(s_cur[i].control_state) &&
            s_cur[i].control_state == s_sweep[i].control_state &&
            s_cur[i].control_state_progress == s_sweep[i].control_state_progress) {
            if (s_csp_frames[i] < 0xFFF0) {
                s_csp_frames[i] = (u16)(s_csp_frames[i] + SS_INV_PERIOD);
            }
        } else {
            s_csp_frames[i] = 0;
        }
        ss_inv(SS_INV_CS_STALL, i,
               (u8)(s_csp_frames[i] >= SS_STUCK_FRAMES && !is_cutscene_active),
               (s32)s_cur[i].control_state, (s32)s_cur[i].control_state_progress);
    }

    for (i = 0; i < SS_MAX_PLAYERS; i++) {
        s_sweep[i] = s_cur[i];
    }
}

void ss_telemetry_map_load(void) {
#if SS_LOG_LEVEL >= 1
    u8 i;

    ss_prefix(0xFF, "map");
    recomp_printf(" prev=%d cut=%d autowalk=%d props=%x\n",
                  (int)s_last_map, (int)is_cutscene_active,
                  (int)is_autowalking, (unsigned int)global_properties_bitfield);
    s_last_map = (s32)current_map;
    s_dl_peak = 0;
    s_dl_band = 0;
    s_heap_min_kb = -1;

    /* Force the next sample to emit every player's full state, so the log
     * always carries a complete snapshot right after a transition instead of
     * only whichever fields happened to change later. 0xFF is an impossible
     * `valid` value, so ss_state_changed is guaranteed to fire. */
    for (i = 0; i < SS_MAX_PLAYERS; i++) {
        s_emit[i].valid = 0xFF;
    }
#endif
}

void ss_telemetry_frame(void) {
#if SS_LOG_LEVEL > 0
    u8 i;
    u8 np;

    s_frame++;

    if (!s_booted) {
        s_booted = 1;
        s_last_map = (s32)current_map;
        ss_prefix(0xFF, "boot");
        recomp_printf(" lvl=%d hb=%d cmp=%d inv=%d stuck=%d quant=%d\n",
                      (int)SS_LOG_LEVEL, (int)SS_HB_PERIOD, (int)SS_CMP_PERIOD,
                      (int)SS_INV_PERIOD, (int)SS_STUCK_FRAMES,
                      (int)SS_POS_QUANT);
    }

    /* Player-count transitions get their own line: several bugs came from the
     * count changing underneath code that had already branched on it. */
    if (cc_number_of_players != s_last_np) {
        ss_prefix(0xFF, "np");
        recomp_printf(" from=%d to=%d\n", (int)s_last_np,
                      (int)cc_number_of_players);
        s_last_np = cc_number_of_players;
    }

    if ((s_frame % SS_HEAP_PERIOD) == 0) {
        ss_heap_sample();
    }

    if (D_global_asm_8076A088 > s_dl_peak) {
        s32 cap = D_global_asm_8076A058;
        u8 band = 0;
        s_dl_peak = D_global_asm_8076A088;
        if (cap > 0) {
            if (s_dl_peak * 10 >= cap * 9) {
                band = 3;
            } else if (s_dl_peak * 4 >= cap * 3) {
                band = 2;
            } else if (s_dl_peak * 2 >= cap) {
                band = 1;
            }
        }
        if (band > s_dl_band) {
            s_dl_band = band;
            ss_prefix(0xFF, "dl");
            recomp_printf(" used=%d cap=%d pct=%d np=%d\n", (int)s_dl_peak, (int)cap,
                          (int)(cap > 0 ? (s_dl_peak * 100) / cap : 0),
                          (int)cc_number_of_players);
        }
    }

    np = cc_number_of_players;
    if (np > SS_MAX_PLAYERS) {
        np = SS_MAX_PLAYERS;
    }

    for (i = 0; i < np; i++) {
        ss_sample(i, &s_cur[i]);
    }

#if SS_LOG_LEVEL >= 2
    for (i = 0; i < np; i++) {
        if (SS_LOG_LEVEL >= 3 || ss_state_changed(&s_cur[i], &s_emit[i])) {
            ss_emit_state(i, &s_cur[i]);
            s_emit[i] = s_cur[i];
        }
    }
#endif

    if ((s_frame % SS_INV_PERIOD) == 0) {
        ss_check_invariants();
    }

    if (cc_number_of_players >= 2 && (s_frame % SS_CMP_PERIOD) == 0) {
        ss_compare_to_p0();
    }

#if SS_LOG_LEVEL >= 2
    if ((s_frame % SS_HB_PERIOD) == 0) {
        u8 alive = 0;
        for (i = 0; i < np; i++) {
            if (s_cur[i].valid) {
                alive++;
            }
        }
        ss_prefix(0xFF, "hb");
        recomp_printf(" alive=%d cut=%d autowalk=%d ccidx=%d adv=%d dl=%d dlpk=%d dlcap=%d hfree=%d hbig=%d hmin=%d\n",
                      (int)alive, (int)is_cutscene_active,
                      (int)is_autowalking, (int)cc_player_index,
                      (int)s_adventure, (int)D_global_asm_8076A088, (int)s_dl_peak,
                      (int)D_global_asm_8076A058, (int)s_heap_free_kb, (int)s_heap_big_kb,
                      (int)s_heap_min_kb);
    }
#endif
#endif /* SS_LOG_LEVEL > 0 */
}
