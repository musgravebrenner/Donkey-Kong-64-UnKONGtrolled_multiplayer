/* =========================================================================
 * Per-player pad payload - instrumentation, with the fix pre-staged
 * =========================================================================
 *
 * WHY THIS IS INSTRUMENTED RATHER THAN SIMPLY FIXED
 *
 * The plan for this was "the pad record is one shared global and whoever's
 * consumer asks first spends it, so snapshot it per player". Three findings
 * contradicted that premise before a line was written, and shipping the fix
 * blind would have made it the fourth wrong fix aimed at this one bug:
 *
 *   1. The record is filled PER ACTOR. func_global_asm_80678BBC calls
 *      func_global_asm_806794EC(arg0) for EVERY actor in the world, and that
 *      callee resets the record (via func_global_asm_8067AC38) before filling
 *      it. So the record is not "filled once and then raced for" - it is
 *      rewritten hundreds of times a frame.
 *   2. The fill happens AFTER the behaviour. The order inside
 *      func_global_asm_80678BBC is: behaviour (80675EE0) -> fill (806794EC) ->
 *      action dispatch (806EB194). So whatever a player's behaviour reads out
 *      of the record was left there by some EARLIER actor's fill, never by its
 *      own. That is true in single player too, which the premise did not
 *      account for.
 *   3. There are TWO live callers of the consumer func_global_asm_806E56EC:
 *      func_global_asm_806E4D84, and func_global_asm_806E2F3C (which only calls
 *      it when cc_number_of_players >= 2). The old [padc] probe covered only
 *      806E4D84 - which is exactly why it reported `pad=0 used=0` on all 119
 *      samples even for the player who warps perfectly well. That measurement
 *      did not mean what it was taken to mean, so the premise rests on nothing.
 *
 * Hence: measure first, at the one place where the ordering is explicit and
 * controllable, and keep the candidate fix one flag away.
 *
 * WHAT THIS MEASURES
 *
 * func_global_asm_80678BBC is 0x10C = 67 instructions and matched, so it sits
 * inside the proven RECOMP_PATCH range (65 instructions has already shipped),
 * and it is the only place that sees both sides of the ordering. For each
 * PLAYER actor it reports two facts, change-gated per slot so the 64KB ring
 * buffer survives being called for every actor every frame:
 *
 *   ev=padsee    the record's pad fields as this player's BEHAVIOUR sees them
 *   ev=padfill   the record's pad fields as this player's OWN FILL leaves them
 *   ev=warpgo    a player actually entered the warp state (control_state 0x52)
 *
 * Those three answer the question outright:
 *
 *   - padfill never shows occ!=0 for slot 1  ->  the FILL never detects a pad
 *     for player 2. The bug is in pad/collision detection, not in sharing, and
 *     no amount of snapshotting will help.
 *   - padfill shows occ!=0 for slot 1 but padsee never does  ->  the payload IS
 *     produced and then lost before that player's behaviour runs. The snapshot
 *     and restore below is then exactly right: set s_pad_percplayer_enabled = 1.
 *   - padsee for slot 0 shows a type only slot 1's padfill produced  ->  the
 *     payload is genuinely leaking between players.
 *   - padfill shows a pad for slot 1 and warpgo never names slot 1  ->  the loss
 *     is downstream, between the fill and the action dispatch.
 *
 * THE PRE-STAGED FIX
 *
 * s_pad_percplayer_enabled (default 0 = observe only) restores each player's own
 * last-filled pad payload immediately before its behaviour runs, so player N's
 * behaviour sees player N's pad state rather than whatever actor ticked last.
 * Only the seven fields func_global_asm_806E56EC actually reads are copied -
 * unk2, unk4, unk8, unkC, unk10, unk12, unk14 - and deliberately NOT the whole
 * struct, which runs to unk278 and carries collision lists, tied-actor arrays
 * and boss state that must not be rewound.
 * ------------------------------------------------------------------------- */

#include "recomp_macros.h"
#include "ss_telemetry.h"
#include "PR/ultratypes.h"
#include "enums.h"
/* Must follow enums.h - structs.h names the Actors enum. */
#include "structs.h"

#define SS_PAD_MAX_PLAYERS 4

extern CharacterChange *character_change_array;
extern GlobalASMStruct35 D_global_asm_807FBB70;
extern Actor *gCurrentPlayer;
extern u8 cc_number_of_players;
extern u8 cc_player_index;
extern u8 D_global_asm_807F94B4;

extern void func_global_asm_806663F8(void);
extern void func_global_asm_8067B100(Actor *arg0);
extern void func_global_asm_80678F64(Actor *arg0);
extern void func_global_asm_80675EE0(Actor *arg0);
extern void func_global_asm_806761EC(Actor *arg0);
extern void func_global_asm_806794EC(Actor *arg0);
extern void func_global_asm_806EB194(void);
extern void func_global_asm_80672B1C(Actor *arg0);
extern void func_global_asm_80669A6C(Actor *arg0);
extern void func_global_asm_806CF398(Actor *arg0);
extern void func_global_asm_806CFF9C(Actor *arg0);
extern void playAnimation(Actor *arg0, s32 arg2);

/* 0 = instrument only (default). 1 = also restore each player's own payload. */
static u8 s_pad_percplayer_enabled = 0;

/* The subset of GlobalASMStruct35 that the warp consumer actually reads. */
typedef struct {
    u8  valid;
    u8  unk2;
    u8  unk14;
    f32 unk4;
    f32 unk8;
    f32 unkC;
    s16 unk10;
    s16 unk12;
} SsPadSnap;

static SsPadSnap s_pad_snap[SS_PAD_MAX_PLAYERS];
/* Change gates, so a player parked on a pad does not emit 60 lines a second.
 *
 * Keyed on (occupied, type), NOT type alone. The first version gated on unk14 only, and the
 * Sep 26 capture shows what that costs: p1 logged one `padfill occ=0 type=5` when the type went
 * 0 -> 5 and then nothing more, because type stays 5 while occ flips - so any later pad p1's
 * fill DID produce was invisible, and ss_logcheck reported "fill NEVER produced a pad" for p1
 * off a probe that could not have shown it. Silence from a gate is not data (CLAUDE.md rule 4). */
#define SS_PAD_KEY(occ, type) ((u16)((((occ) != 0) << 8) | (u8)(type)))
static u16 s_pad_see_last[SS_PAD_MAX_PLAYERS];
static u16 s_pad_fill_last[SS_PAD_MAX_PLAYERS];

/* Which player slot owns this actor, or 0xFF if it is not a player. */
static u8 ss_pad_slot_of(Actor *actor) {
    u8 i;

    if (character_change_array == NULL) {
        return 0xFF;
    }
    for (i = 0; i < cc_number_of_players && i < SS_PAD_MAX_PLAYERS; i++) {
        if (character_change_array[i].does_player_exist &&
            character_change_array[i].playerPointer == actor) {
            return i;
        }
    }
    return 0xFF;
}

RECOMP_PATCH void func_global_asm_80678BBC(Actor *arg0) {
    /* SS-INSTR BEGIN */
    u8 ss_slot = 0xFF;
    /* SS-INSTR END */

    /* Deliberately NOT gated on forced-Adventure.
     *
     * Kong Battle / Monkey Smash is the WORKING case, and a comparison needs
     * both sides. Gating instrumentation to the broken case is the single most
     * repeated mistake on this bug - three earlier probes did it, and the first
     * version of this very file did it too. Observing everywhere is what makes
     * Monkey Smash usable as a baseline: its pads run the type-9 path and warp
     * correctly for both players, so `padfill`/`padsee` there show what a
     * healthy chain looks like.
     *
     * Single player still short-circuits (cc_number_of_players >= 2), and the
     * behaviour-altering half below stays Adventure-only, so genuine Kong
     * Battle executes the vanilla body bit-for-bit. */
    /* SS-INSTR BEGIN */
    if (cc_number_of_players >= 2) {
        ss_slot = ss_pad_slot_of(arg0);
    }
    /* SS-INSTR END */

    /* --- vanilla body, verbatim from code_7CA80.c:489-521 --- */
    func_global_asm_806663F8();
    if (arg0->interactable & 1) {
        func_global_asm_8067B100(arg0);
    }
    arg0->unk88 = arg0->x_position;
    arg0->unk8C = arg0->y_position;
    arg0->unk90 = arg0->z_position;
    arg0->unkBC = arg0->unkB8;
    D_global_asm_807F94B4 = 0;
    if (arg0->ledge_info_pointer) {
        arg0->ledge_info_pointer->unk68 = 0;
    }
    func_global_asm_80678F64(arg0);

    /* SS-INSTR BEGIN */
    if (ss_slot != 0xFF) {
        /* Pre-staged fix: hand this player its own last-filled payload.
         * Adventure-only on purpose - Monkey Smash already works, and must stay
         * a clean baseline rather than become a second thing under test. */
        if (s_pad_percplayer_enabled && ss_telemetry_is_adventure() &&
                s_pad_snap[ss_slot].valid) {
            D_global_asm_807FBB70.unk2  = s_pad_snap[ss_slot].unk2;
            D_global_asm_807FBB70.unk4  = s_pad_snap[ss_slot].unk4;
            D_global_asm_807FBB70.unk8  = s_pad_snap[ss_slot].unk8;
            D_global_asm_807FBB70.unkC  = s_pad_snap[ss_slot].unkC;
            D_global_asm_807FBB70.unk10 = s_pad_snap[ss_slot].unk10;
            D_global_asm_807FBB70.unk12 = s_pad_snap[ss_slot].unk12;
            D_global_asm_807FBB70.unk14 = s_pad_snap[ss_slot].unk14;
        }
        /* What this player's behaviour is about to read. */
        if (SS_PAD_KEY(D_global_asm_807FBB70.unk2, D_global_asm_807FBB70.unk14) !=
                s_pad_see_last[ss_slot]) {
            s_pad_see_last[ss_slot] =
                SS_PAD_KEY(D_global_asm_807FBB70.unk2, D_global_asm_807FBB70.unk14);
            ss_telemetry_event(ss_slot, "padsee",
                               "occ", (s32)D_global_asm_807FBB70.unk2,
                               "type", (s32)D_global_asm_807FBB70.unk14);
        }
    }

    /* SS-INSTR END */
    if (arg0 == gCurrentPlayer) {
        func_global_asm_80675EE0(arg0);
    } else {
        func_global_asm_806761EC(arg0);
    }
    func_global_asm_806794EC(arg0);

    /* SS-INSTR BEGIN */
    if (ss_slot != 0xFF) {
        /* What this player's OWN fill produced. Saved unconditionally,
         * including "empty", because empty is the correct answer for a player
         * standing on nothing and is what keeps a stale pad from persisting. */
        s_pad_snap[ss_slot].valid = 1;
        s_pad_snap[ss_slot].unk2  = D_global_asm_807FBB70.unk2;
        s_pad_snap[ss_slot].unk4  = D_global_asm_807FBB70.unk4;
        s_pad_snap[ss_slot].unk8  = D_global_asm_807FBB70.unk8;
        s_pad_snap[ss_slot].unkC  = D_global_asm_807FBB70.unkC;
        s_pad_snap[ss_slot].unk10 = D_global_asm_807FBB70.unk10;
        s_pad_snap[ss_slot].unk12 = D_global_asm_807FBB70.unk12;
        s_pad_snap[ss_slot].unk14 = D_global_asm_807FBB70.unk14;

        if (SS_PAD_KEY(D_global_asm_807FBB70.unk2, D_global_asm_807FBB70.unk14) !=
                s_pad_fill_last[ss_slot]) {
            s_pad_fill_last[ss_slot] =
                SS_PAD_KEY(D_global_asm_807FBB70.unk2, D_global_asm_807FBB70.unk14);
            ss_telemetry_event(ss_slot, "padfill",
                               "occ", (s32)D_global_asm_807FBB70.unk2,
                               "type", (s32)D_global_asm_807FBB70.unk14);
        }
    }

    /* SS-INSTR END */
    if (arg0 == gCurrentPlayer) {
        func_global_asm_806EB194();
    }
    if (arg0->noclip_byte & 4) {
        func_global_asm_80672B1C(arg0);
    } else {
        if (arg0->ledge_info_pointer) {
            arg0->ledge_info_pointer->unk6C = 0;
        }
    }
    if (arg0->locked_to_pad) {
        func_global_asm_80669A6C(arg0);
    }
}

/* The bananaport's destination: the action-initiation handler that puts a Kong
 * into control_state 0x52. Telemetry proved player 2 never reaches it, so
 * logging WHO arrives closes the loop - a slot that shows a pad in padfill but
 * never appears here is losing the warp between the fill and the dispatch.
 *
 * 0x50 = 20 instructions, matched (code_EFDC0.c:967). Body verbatim. */
RECOMP_PATCH void func_global_asm_806EE660(void) {
    func_global_asm_806CF398(gCurrentPlayer);
    playAnimation(gCurrentPlayer, 0x32);
    gCurrentPlayer->control_state = 0x52;
    gCurrentPlayer->control_state_progress = 0;

    /* SS-INSTR BEGIN */
    if (cc_number_of_players >= 2) {
        ss_telemetry_event(ss_pad_slot_of(gCurrentPlayer), "warpgo",
                           "ccidx", (s32)cc_player_index, "action", 0x1C);
    }
    /* SS-INSTR END */
}

/* The Monkey Smash half of the comparison. The original warpgo above only covers action 0x1C
 * (Adventure type-5 bananaport -> control_state 0x52). Kong Battle's type-9 pads dispatch
 * setAction(0x1E) instead (func_global_asm_806E56EC, code_E4090.c:1766), and entry 0x1E of
 * action_initiation_function_list is THIS function - read out of the ROM at vram 0x80752C70
 * (+0x1E*4 = 806EE700; entries 0x09/0x24 = 806EB2B8/806EB364 anchor the table). So until now
 * the "working baseline" could never log a warp: `compare` printed `warped 0` for Kong Battle
 * on every capture, which looks like a broken baseline but was a probe that could not fire.
 *
 * 0x4C = 19 instructions, matched (code_EFDC0.c:981). Body verbatim. */
RECOMP_PATCH void func_global_asm_806EE700(void) {
    func_global_asm_806CF398(gCurrentPlayer);
    func_global_asm_806CFF9C(gCurrentPlayer);
    gCurrentPlayer->control_state = 0x54;
    gCurrentPlayer->control_state_progress = 0;

    /* SS-INSTR BEGIN */
    if (cc_number_of_players >= 2) {
        ss_telemetry_event(ss_pad_slot_of(gCurrentPlayer), "warpgo",
                           "ccidx", (s32)cc_player_index, "action", 0x1E);
    }
    /* SS-INSTR END */
}
