#include "common_structs.h"
#include "options.h"

void func_global_asm_805FF9AC(Maps, s32, s32, s16);
void func_global_asm_80608DA8(s32, u8, s32, s32, s32);
void func_global_asm_80659F7C(f32, f32, f32, f32, s32);
void func_global_asm_80711BD0(f32, s16, s16, u8);
void func_global_asm_80659620(f32 *arg0, f32 *arg1, f32 *arg2, s16 arg3);
void func_global_asm_80704AFC(f32 arg0, f32 arg1, f32 arg2);
void setIntroStoryPlaying(u8 arg0);
void func_global_asm_805FF158(u8 arg0);
s32 func_global_asm_8068ABE0(s16 arg0);
void func_global_asm_805FF378(Maps nextMap, s32 nextExit);
void func_global_asm_805FF4D8(Maps map, s32 exit);
void func_global_asm_805FF628(Maps map, s32 exit);
void func_global_asm_806F3BEC(Actor *arg0, s16 arg1, s16 arg2, u8 arg3);
void func_global_asm_806C92C4(s32 arg0);
void func_global_asm_805FF660(u8 arg0);
void func_global_asm_805FF898(void);
void func_global_asm_805FF8F8(void);
u8 getLevelIndex(u8 map, u8 arg1);
void func_global_asm_806F397C(Actor *arg0, Actor *arg1, s16 arg2, s16 arg3);
void playSoundAtActorPosition(Actor *arg0, s16 arg1, u8 arg2, s16 arg3, u8 arg4);
void playSong(MUSIC_E arg0, f32 arg1);
void func_global_asm_80602B60(s32 arg0, u8 arg1);
void func_global_asm_80721560(s16 arg0, s16 arg1, s16 arg2, u8 arg3, u8 arg4, u8 arg5);
void func_global_asm_807215AC(s8 arg0, s8 arg1, s8 arg2);
void func_global_asm_80600044(s32 arg0);
void func_global_asm_80653F68(s16 index);
void func_global_asm_80659DB0(f32 arg0, f32 arg1, f32 arg2, s16 arg3);
void func_global_asm_80711950(f32, s16, s16);
void func_global_asm_80711F90(f32 arg0, s16 arg1, f32 arg2, s16 arg3, f32 arg4);
void func_global_asm_80659670(f32 arg0, f32 arg1, f32 arg2, s16 arg3);
void func_global_asm_80711410(f32 arg0, s16 arg1, f32 arg2, s16 arg3, f32 arg4);
s32 func_global_asm_807122B4(void);
void func_global_asm_8066466C(void);
void func_global_asm_80664D20(void);
extern u16 D_global_asm_8076A0A6;
extern s16 D_global_asm_807FDCB8;
extern s16 D_global_asm_807FDCBC;
extern u16 D_global_asm_80744700[];
extern u8 D_global_asm_80750190;
extern u8 D_global_asm_807FBDC4;
extern Actor *gCurrentActorPointer;
extern Actor *gPlayerPointer;
extern Actor *gCurrentPlayer;
extern GlobalASMStruct35 D_global_asm_807FBB70;
extern Maps current_map;
extern s32 current_exit;
extern PlayerAdditionalActorData *extra_player_info_pointer;
extern u32 global_properties_bitfield;
extern u8 D_global_asm_807FC620;
extern u8 D_global_asm_807FC621;
extern u8 D_global_asm_807FC622;
extern u16 newly_pressed_input[];

typedef struct LZControllerAAD {
    u8 unk0;
    u8 pad1[0x4 - 0x01];
    f32 unk4;
    s16 unk8;
    u8 padA[2];
    f32 unkC;
    f32 unk10;
    f32 unk14;
    u8 unk18;
    u8 unk19;
    s16 unk1A;
    s16 unk1C;
    s16 unk1E;
    u8 unk20;
    u8 unk21;
} LZControllerAAD;

extern f32 *D_global_asm_8076A0C0;
extern f32 *D_global_asm_8076A0C4;
extern f32 *D_global_asm_8076A0C8;
extern f32 *D_global_asm_8076A0B4;
extern f32 *D_global_asm_8076A0B8;
extern f32 *D_global_asm_8076A0BC;
extern s32 D_global_asm_807F6C28;
f32 getLightningValue(f32 *original, f32 value, s16 chunk) {
    f32 original_v;
    f32 delta;
    f32 intensity;

    intensity = recomp_get_lightning_intensity();
    original_v = original[chunk];
    delta = value - original_v;
    delta *= intensity;
    return original_v + delta;
}

void lightningSetter(f32 arg0, f32 arg1, f32 arg2, s16 arg3) {
    // Copy of func_global_asm_80659DB0
    u8 phi_v1;
    u8 iChunk;

    if (D_global_asm_807F6C28 <= 0) {
        phi_v1 = 1;
    } else {
        phi_v1 = D_global_asm_807F6C28;
    }
    if (arg3 != -1) {
        D_global_asm_8076A0C0[arg3] = getLightningValue(D_global_asm_8076A0C0, MIN(arg0, 1.0f), arg3);
        D_global_asm_8076A0C4[arg3] = getLightningValue(D_global_asm_8076A0C4, MIN(arg1, 1.0f), arg3);
        D_global_asm_8076A0C8[arg3] = getLightningValue(D_global_asm_8076A0C8, MIN(arg2, 1.0f), arg3);
    } else {
        for (iChunk = 0; iChunk < phi_v1; iChunk++) {
            D_global_asm_8076A0C0[iChunk] = getLightningValue(D_global_asm_8076A0C0, MIN(arg0, 1.0f), iChunk);
            D_global_asm_8076A0C4[iChunk] = getLightningValue(D_global_asm_8076A0C4, MIN(arg1, 1.0f), iChunk);
            D_global_asm_8076A0C8[iChunk] = getLightningValue(D_global_asm_8076A0C8, MIN(arg2, 1.0f), iChunk);
        }
    }
}

void lightningSetter0(f32 arg0, f32 arg1, f32 arg2, f32 arg3, s16 arg4) {
    // Copy of func_global_asm_80659F7C
    s32 i;
    u8 var_v1;
    f32 a0, a1, a2;

    var_v1 = MAX(1, D_global_asm_807F6C28);
    if (arg4 != -1) {
        if (arg4 < var_v1) {
            a0 = getLightningValue(D_global_asm_8076A0C0, MIN(arg0, 1.0f), arg4);
            a1 = getLightningValue(D_global_asm_8076A0C4, MIN(arg1, 1.0f), arg4);
            a2 = getLightningValue(D_global_asm_8076A0C8, MIN(arg2, 1.0f), arg4);
            D_global_asm_8076A0B4[arg4] = ((D_global_asm_8076A0C0[arg4] - a0) * arg3) + a0;
            D_global_asm_8076A0B8[arg4] = ((D_global_asm_8076A0C4[arg4] - a1) * arg3) + a1;
            D_global_asm_8076A0BC[arg4] = ((D_global_asm_8076A0C8[arg4] - a2) * arg3) + a2;
        }
    } else {
        for (i = 0; i < var_v1; i++) {
            a0 = getLightningValue(D_global_asm_8076A0C0, MIN(arg0, 1.0f), i);
            a1 = getLightningValue(D_global_asm_8076A0C4, MIN(arg1, 1.0f), i);
            a2 = getLightningValue(D_global_asm_8076A0C8, MIN(arg2, 1.0f), i);
            D_global_asm_8076A0B4[i] = ((D_global_asm_8076A0C0[i] - a0) * arg3) + a0;
            D_global_asm_8076A0B8[i] = ((D_global_asm_8076A0C4[i] - a1) * arg3) + a1;
            D_global_asm_8076A0BC[i] = ((D_global_asm_8076A0C8[i] - a2) * arg3) + a2;
        }
    }
}

/* @recomp: Splitscreen - a respawn void respawns the player who fell (batch 2, 2026-11-27).
 *
 * Trigger action type 15 (D_global_asm_807557A0[15] = {0, 0x000C, 0, 0, 0x06, 0, NULL},
 * done/triggers.c) sends message 6 to this controller: "respawn at exit args[0]". Case 6 below
 * runs `extra_player_info_pointer->unk100 = 1; func_global_asm_806C92C4(exit)`, and 806C92C4 ->
 * 806C9434 -> 806C90C4 all act on gCurrentPlayer (code_CC800.c:523-622). In single player that
 * is the only Kong. Here it is the loading-zone controller's ACTOR tick, where gCurrentPlayer,
 * extra_player_info_pointer and cc_player_index still hold the LAST player ticked, so in co-op
 * the last player was warped (loop sounds 0/1 stopped, camera reset) and the one who fell kept
 * falling. 806CFF9C, at the end of 806C9434, also reads current_character_index[cc_player_index]
 * (code_CEAE0.c:2146), so cc_player_index has to follow the player too.
 *
 * The message carries no player: 8067AB20 copies only the 8 argument bytes (code_7CA80.c:1155),
 * and not_in_zone is ORed over all players. The mod's func_global_asm_8072EA90 patch records the
 * first player inside a firing zone, but that is mod-side static state this file cannot reach,
 * it keeps only the lowest index, and it is only valid if this controller ticks in the same
 * frame as the dispatcher. So the zone test is re-run here instead, which is independent of
 * that timing: every trigger holding a type-15 action for this exit, every player inside its
 * cylinder (the same test as func_global_asm_8072EA90, done/triggers.c:238-289). Players who fell
 * in together are all respawned. If nobody is inside any more (message handled a frame late and
 * the Kong already fell through the bottom of a finite-height zone, or an exit-type zone), the
 * player nearest the last fired zone's origin, D_global_asm_807FDCB8/BA/BC (written by the
 * dispatcher, done/triggers.c:226-228), is taken. Each respawn runs the vanilla pair with that
 * player's context, then the context is put back exactly. The 2+ player consumable wipe inside
 * 806C9434 (func_multiplayer_800268DC) is skipped by the us.toml hook at 0x806C9520.
 * Log: ev=void src=zone how=zone|near (p = the player respawned). */
int ss_adventure_splitscreen(void); /* patches_ui.c - Adventure splitscreen, Kong Battle excluded */
extern s16 D_global_asm_807FDCBA;
extern u8 cc_player_index;      /* this file does not include variables.h / patches_ui.h */
extern u8 cc_number_of_players;
extern u32 object_timer;

typedef struct SsTrigAction {
    s16 type;
    u16 args[4];
} SsTrigAction;

/* TriggerData (done/triggers.c), with its TriggerRawItem flattened in: 0x3A bytes. */
typedef struct SsTrigItem {
    s16 x;
    s16 y;
    s16 z;
    s16 radius;
    s16 height;
    s16 unkA;
    u8 activation_type;
    u8 default_active_state;
    u8 unkE; /* action count */
    u8 unkF;
    SsTrigAction data[4];
    u8 not_in_zone;
    u8 active;
} SsTrigItem;

/* TriggersRDRAM, which D_global_asm_80755A14 points at (0x807FDCB0). */
typedef struct SsTrigTable {
    s16 count;
    SsTrigItem *data;
} SsTrigTable;

extern SsTrigTable *D_global_asm_80755A14;

#define SS_VOID_TRIGGER_ACTION 15

static u8 ss_void_inside(SsTrigItem *t, Actor *pl) {
    f32 d;

    if ((t->height == -1) || ((t->y <= pl->y_position) && (pl->y_position < (t->y + t->height)))) {
        d = ((t->x - pl->x_position) * (t->x - pl->x_position)) + ((t->z - pl->z_position) * (t->z - pl->z_position));
        if (d < (t->radius * t->radius)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Bit i set for each player inside a trigger zone that holds an action of `type` whose first
 * argument is arg0 - the same cylinder test as ss_void_respawn's. */
static u8 ss_zone_mask(s16 type, s16 arg0) {
    u8 mask = 0;
    s32 i;
    s32 j;
    s32 k;

    if ((D_global_asm_80755A14 == NULL) || (D_global_asm_80755A14->data == NULL)) {
        return 0;
    }
    for (j = 0; j < D_global_asm_80755A14->count; j++) {
        SsTrigItem *t = &D_global_asm_80755A14->data[j];
        for (k = 0; (k < t->unkE) && (k < 4); k++) {
            if ((t->data[k].type == type) && ((s16)t->data[k].args[0] == arg0)) {
                for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
                    Actor *pl = character_change_array[i].playerPointer;
                    if (character_change_array[i].does_player_exist && (pl != NULL) && ss_void_inside(t, pl)) {
                        mask |= (u8)(1 << i);
                    }
                }
                break;
            }
        }
    }
    return mask;
}

/* Trigger action type 12 is message 4 to the loading-zone controller (D_global_asm_807557A0[12] =
 * {0xC, msg 4}, done/triggers.c:62): the Baboon Blast fall zone. See ss_blast_fall (patches_ui.c). */
#define SS_FALL_TRIGGER_ACTION 12
s32 ss_blast_fall(u8 mask);

/* Turn Baboon Blast fall zones back on after a knock-out. On Galleon and Castle the zone carries a
 * second action, type 6 = {0xA, msg 2}: message 2 to the trigger handler, whose 8072E868 answers
 * it with 8072EC94(id, 0) - the zone switches itself off when it fires (done/triggers.c:197-204).
 * Single player never notices, because the fall leaves the course. In co-op the first fall is a
 * knock-out, so the second faller entered a dead zone and hung in flight at the water's surface
 * (blast_lose_galleon 2P, 2026-12-20: ev=trigmiss ... active=0 types=12,6, player 2 at
 * (2084,-39,1067) in cs 0x44 for 2000 ticks). Japes, Aztec, Factory and Fungi have type 12 alone.
 * Only a zone that started active is re-armed, so this restores the course's opening state and
 * never switches on a zone the course meant to keep off. Called every frame on a course in co-op
 * while somebody is still in (ss_blast_frame) - message 2 is handled a frame or so after the
 * fall, so the re-arm has to follow it rather than run inside the fall itself. */
void ss_blast_rearm_falls(void) {
    s32 j;
    s32 k;

    if ((D_global_asm_80755A14 == NULL) || (D_global_asm_80755A14->data == NULL)) {
        return;
    }
    for (j = 0; j < D_global_asm_80755A14->count; j++) {
        SsTrigItem *t = &D_global_asm_80755A14->data[j];
        if (t->active || !t->default_active_state) {
            continue;
        }
        for (k = 0; (k < t->unkE) && (k < 4); k++) {
            if (t->data[k].type == SS_FALL_TRIGGER_ACTION) {
                t->active = 1;
                recomp_printf("[SS] t=0 m=%d np=%d p=* ev=blast what=rearm xyz=%d,%d,%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)t->x, (int)t->y, (int)t->z);
                break;
            }
        }
    }
}

/* The last exit a void respawn served and when (object_timer), for the duplicate-message guard. */
static s16 ss_void_last_exit = -1;
static u32 ss_void_last_frame = 0;

static void ss_void_respawn(s16 exit) {
    Actor *saved_player = gCurrentPlayer;
    PlayerAdditionalActorData *saved_paad = extra_player_info_pointer;
    u8 saved_index = cc_player_index;
    const char *how = "zone";
    u8 mask = 0;
    s32 i;
    s32 j;
    s32 k;

    if ((D_global_asm_80755A14 != NULL) && (D_global_asm_80755A14->data != NULL)) {
        for (j = 0; j < D_global_asm_80755A14->count; j++) {
            SsTrigItem *t = &D_global_asm_80755A14->data[j];
            for (k = 0; (k < t->unkE) && (k < 4); k++) {
                if ((t->data[k].type == SS_VOID_TRIGGER_ACTION) && ((s16)t->data[k].args[0] == exit)) {
                    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
                        Actor *pl = character_change_array[i].playerPointer;
                        if (character_change_array[i].does_player_exist && (pl != NULL) && ss_void_inside(t, pl)) {
                            mask |= (u8)(1 << i);
                        }
                    }
                    break;
                }
            }
        }
    }
    if (mask == 0) {
        s32 best = -1;
        f32 best_d = 0.0f;

        /* Nobody is inside a matching void zone any more. Review fix (code-1, 2026-11-27): the
         * first version then respawned whoever was nearest the last fired zone, unconditionally.
         * But a second message 6 for the same exit (two void zones sharing an exit, or an
         * activation-type-2 zone firing again before this controller ran) finds the cylinders
         * already empty, because the first call respawned everyone inside, and would warp an
         * innocent player standing nearby. So: (1) an exit served in the last 2 frames is a
         * duplicate, and nobody is respawned; (2) otherwise only a player who is plausibly the one
         * who fell is a candidate - within 1.5x a matching zone's radius horizontally and not above
         * its top (they may have dropped through the bottom of a finite-height zone already). */
        how = "none";
        if ((exit == ss_void_last_exit) && ((u32)(object_timer - ss_void_last_frame) <= 2)) {
            /* duplicate: everyone inside was respawned by the first message */
        } else if ((D_global_asm_80755A14 != NULL) && (D_global_asm_80755A14->data != NULL)) {
            for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
                Actor *pl = character_change_array[i].playerPointer;
                s32 candidate = FALSE;
                f32 dx;
                f32 dy;
                f32 dz;
                f32 d;

                if (!character_change_array[i].does_player_exist || (pl == NULL)) {
                    continue;
                }
                for (j = 0; (j < D_global_asm_80755A14->count) && !candidate; j++) {
                    SsTrigItem *t = &D_global_asm_80755A14->data[j];
                    for (k = 0; (k < t->unkE) && (k < 4); k++) {
                        if ((t->data[k].type == SS_VOID_TRIGGER_ACTION) && ((s16)t->data[k].args[0] == exit)) {
                            f32 hx = t->x - pl->x_position;
                            f32 hz = t->z - pl->z_position;
                            f32 r = t->radius * 1.5f;
                            if ((((hx * hx) + (hz * hz)) < (r * r)) &&
                                ((t->height == -1) || (pl->y_position < (t->y + t->height)))) {
                                candidate = TRUE;
                            }
                            break;
                        }
                    }
                }
                if (!candidate) {
                    continue;
                }
                dx = pl->x_position - D_global_asm_807FDCB8;
                dy = pl->y_position - D_global_asm_807FDCBA;
                dz = pl->z_position - D_global_asm_807FDCBC;
                d = (dx * dx) + (dy * dy) + (dz * dz);
                if ((best < 0) || (d < best_d)) {
                    best = i;
                    best_d = d;
                }
            }
            if (best >= 0) {
                mask = (u8)(1 << best);
                how = "near";
            }
        }
        if (mask == 0) {
            recomp_printf("[SS] t=%d m=%d np=%d p=* ev=void src=zone how=none exit=%d\n",
                (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)exit);
        }
    }
    if (mask != 0) {
        ss_void_last_exit = exit;
        ss_void_last_frame = object_timer;
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl;

        if (!(mask & (1 << i))) {
            continue;
        }
        pl = character_change_array[i].playerPointer;
        gCurrentPlayer = pl;
        extra_player_info_pointer = pl->PaaD;
        cc_player_index = i;
        /* The vanilla case-6 pair, now acting on player i. */
        extra_player_info_pointer->unk100 = 1;
        func_global_asm_806C92C4(exit);
        recomp_printf("[SS] t=%d m=%d np=%d p=%d ev=void src=zone how=%s exit=%d x=%d y=%d z=%d\n",
            (int)object_timer, (int)current_map, (int)cc_number_of_players, (int)i, how, (int)exit,
            (int)pl->x_position, (int)pl->y_position, (int)pl->z_position);
    }
    gCurrentPlayer = saved_player;
    extra_player_info_pointer = saved_paad;
    cc_player_index = saved_index;
}

RECOMP_PATCH void func_global_asm_8068AD7C(void) {
    Struct807FBB70_unk278 *temp_s0;
    s32 i; // 60
    s32 var_s0;
    s32 var_v0;
    LZControllerAAD *TaaD;
    f32 temp;
    f32 intensity;

    TaaD = gCurrentActorPointer->AAD_as_array[0];
    if (ACTOR_UNINITIALIZED(gCurrentActorPointer)) {
        TaaD->unk0 = 0U;
        TaaD->unk1A = -1;
        TaaD->unk21 = 0U;
        func_global_asm_80659620(&TaaD->unkC, &TaaD->unk10, &TaaD->unk14, 0);
    }
    for (i = 0; i < D_global_asm_807FBDC4; i++) {
        // if (i);
        temp_s0 = D_global_asm_807FBB70.unk278[i];
        switch (D_global_asm_807FBB70.unk258[i]) {
        case 0xFF:
            TaaD->unk1E = 0;
            TaaD->unk0 = 0xFF;
            break;
        case 0xF:
            func_global_asm_80704AFC(
                temp_s0->unk0 / 255.0,
                temp_s0->unk2 / 255.0,
                temp_s0->unk4 / 255.0
            );
            break;
        case 0xE:
            TaaD->unkC = temp_s0->unk0 / 255.0;
            TaaD->unk10 = temp_s0->unk2 / 255.0;
            TaaD->unk14 = temp_s0->unk4 / 255.0;
            TaaD->unk1A = temp_s0->unk6;
            break;
        case 0x10:
            TaaD->unk1C = temp_s0->unk6;
            TaaD->unk1E = TaaD->unk1C;
            break;
        case 0x1:
            if ((current_map != MAP_FUNGI) || !(extra_player_info_pointer->unk1F0 & 0x200000)) {
                TaaD->unk0 = temp_s0->unk0;
                TaaD->unk1A = temp_s0->unk2;
                TaaD->unk4 = (f32)(temp_s0->unk4) / 100.0;
                TaaD->unk8 = temp_s0->unk6;
                break;
            }
            break;
        case 0x2:
            if ((current_map != MAP_FUNGI) || !(extra_player_info_pointer->unk1F0 & 0x200000)) {
                TaaD->unk0 = 0xFF;
                break;
            }
            break;
        case 0x3:
            if (!(global_properties_bitfield & 0x400)) {
                if (temp_s0->unk4) {
                    setIntroStoryPlaying(2U);
                    func_global_asm_805FF158(0U);
                }
                if (temp_s0->unk0 == MAP_HELM) {
                    if (func_global_asm_8068ABE0(temp_s0->unk0) == 0) {
                        func_global_asm_805FF378(temp_s0->unk0, temp_s0->unk2);
                    }
                } else {
                    func_global_asm_805FF378(temp_s0->unk0, temp_s0->unk2);
                }
                func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
                break;
            }
            break;
        case 0x15:
            if (!(global_properties_bitfield & 0x400)) {
                func_global_asm_805FF4D8(temp_s0->unk0, temp_s0->unk2);
                break;
            }
            break;
        case 0x4:
            if (!(global_properties_bitfield & 0x400)) {
                /* SS-INSTR BEGIN */
                /* Adventure splitscreen on a Baboon Blast course: a fall knocks that player out
                 * while anyone else is still in, instead of sending everybody back to the level.
                 * ss_blast_fall says FALSE (run this exit) everywhere else, for a win, and for the
                 * last player still in. */
                if (ss_adventure_splitscreen() &&
                    ss_blast_fall(ss_zone_mask(SS_FALL_TRIGGER_ACTION, (s16)temp_s0->unk0))) {
                    break;
                }
                /* SS-INSTR END */
                switch (temp_s0->unk4) {
                    case 1:
                        setIntroStoryPlaying(2U);
                    default:
                        func_global_asm_805FF158(0U);
                        break;
                    case 0:
                        break;
                }
                func_global_asm_805FF9AC(temp_s0->unk0, temp_s0->unk2, 0, 0);
                func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
                break;
            }
            break;
        case 0x5:
            if (!(global_properties_bitfield & 0x400)) {
                func_global_asm_805FF628(temp_s0->unk0, temp_s0->unk2);
                func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
                break;
            }
            break;
        case 0x6:
            /* SS-INSTR BEGIN */
            /* Adventure splitscreen: respawn the player(s) actually in the void - see
             * ss_void_respawn above. Kong Battle and single player run the vanilla pair. */
            if (ss_adventure_splitscreen()) {
                ss_void_respawn(temp_s0->unk0);
                break;
            }
            /* SS-INSTR END */
            extra_player_info_pointer->unk100 = 1;
            func_global_asm_806C92C4(temp_s0->unk0);
            break;
        case 0x7:
            if (!(global_properties_bitfield & 0x400)) {
                func_global_asm_805FF9AC(temp_s0->unk0, temp_s0->unk2, temp_s0->unk4, 2);
                func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
                break;
            }
            break;
        case 0x8:
            if (!(global_properties_bitfield & 0x400)) {
                func_global_asm_805FF898();
                func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
                break;
            }
            break;
        case 0x19:
            func_global_asm_805FF8F8();
            break;
        case 0x9:
            func_global_asm_805FF660(temp_s0->unk0);
            break;
        case 0xA:
            character_change_array->playerPointer->PaaD->unk1F0 |= 0x40000800;
            break;
        case 0xB:
            func_global_asm_805FF378(D_global_asm_80744700[getLevelIndex(current_map, 0U)], current_exit);
            func_global_asm_806F3BEC(gPlayerPointer, D_global_asm_807FDCB8, D_global_asm_807FDCBC, 0x46U);
            break;
        case 0xC:
            var_v0 = temp_s0->unk2 ? 0 : 0x8000;
            func_global_asm_806F397C(gPlayerPointer, NULL, temp_s0->unk0 + var_v0, 0);
            break;
        case 0xD:
            if (gPlayerPointer->unkB8 > 250.0f) {
                playSoundAtActorPosition(gPlayerPointer, temp_s0->unk0, 0xFFU, 0x7F, 0x1EU);
                break;
            }
            break;
        case 0x16:
            playSong(temp_s0->unk0, 1.0f);
            break;
        case 0x17:
            func_global_asm_80602B60(temp_s0->unk0, 0U);
            break;
        case 0x11:
            gCurrentPlayer->y_acceleration = temp_s0->unk0 / 10.0;
            break;
        case 0x12:
            gCurrentPlayer->unk6A |= 0x200;
            break;
        case 0x13:
            gCurrentPlayer->unk6A &= ~0x200;
            break;
        case 0x14:
            D_global_asm_807FC621 = temp_s0->unk0;
            D_global_asm_807FC622 = temp_s0->unk2;
            if (D_global_asm_807FC622) {
                func_global_asm_807215AC(0x35, 0x18, 0x28);
                func_global_asm_80721560(0x320, 0x82, 0, 0x64, 0x64, 0x64);
                break;
            }
            break;
        case 0x18:
            func_global_asm_80600044(getLevelIndex(current_map, 0U));
            break;
        case 0x1C:
            D_global_asm_8076A0A6 = *newly_pressed_input;
            /* SS-INSTR BEGIN */
            /* @recomp: Splitscreen - K. Lumsy's button code (cutscene command 0x1C) read only player
             * 1's presses, newly_pressed_input[0]. In Adventure splitscreen any player who is in play
             * can enter it: not knocked out and not in their personal pause menu, both of which set
             * SS_PAUSE_FREEZE_BIT 0x20 in PaaD->unk1F4 (batch 2, 2026-11-27). The batch-2 spec put this
             * in a us.toml hook on the original body, which never runs because this function is
             * RECOMP_PATCHed here (review finding B1). newly_pressed_input[i] is zeroed by the poll
             * for every port alike during a 0x11 cutscene, so whenever player 1's [0] works here, the
             * other players' entries do too. */
            if (ss_adventure_splitscreen() && (character_change_array != NULL)) {
                s32 ss_i;
                for (ss_i = 1; (ss_i < cc_number_of_players) && (ss_i < 4); ss_i++) {
                    Actor *ss_pl = character_change_array[ss_i].playerPointer;
                    if (character_change_array[ss_i].does_player_exist && (ss_pl != NULL) &&
                        (ss_pl->PaaD != NULL) && !(ss_pl->PaaD->unk1F4 & 0x20)) {
                        D_global_asm_8076A0A6 |= newly_pressed_input[ss_i];
                    }
                }
            }
            /* SS-INSTR END */
            break;
        case 0x1A:
            character_change_array->playerPointer->PaaD->unk1F0 |= 0x80000000;
            break;
        case 0x1B:
            func_global_asm_80653F68(temp_s0->unk2);
            break;
        }
    }
    if (TaaD->unk1E) {
        TaaD->unk1E--;
        temp = (f32) TaaD->unk1E / (f32) TaaD->unk1C;
        lightningSetter0(TaaD->unkC, TaaD->unk10, TaaD->unk14, temp, TaaD->unk1A);
        if (TaaD->unk1E == 0) {
            lightningSetter(TaaD->unkC, TaaD->unk10, TaaD->unk14, TaaD->unk1A);
        }
    }
    switch (TaaD->unk0) {
    case 0x6:
        func_global_asm_80711BD0(TaaD->unk4, TaaD->unk8, TaaD->unk1A, 4);
        break;
    case 0x7:
        func_global_asm_80711BD0(TaaD->unk4, TaaD->unk8, TaaD->unk1A, 5);
        break;
    case 0x5:
        func_global_asm_80711BD0(TaaD->unk4, TaaD->unk8, TaaD->unk1A, 3);
        break;
    case 0x1:
        func_global_asm_80711950(TaaD->unk4, TaaD->unk8, TaaD->unk1A);
        break;
    case 0x4:
        func_global_asm_80711F90(TaaD->unk4, TaaD->unk8, 1.0f, TaaD->unk1A, 4.0f);
        break;
    case 0x3:
        if (RandClamp(50) == 0xF) {
            D_global_asm_807FC620 = 1;
        }
    case 0x2:
        if (TaaD->unk21) {
            TaaD->unk21--;
        }
        if (D_global_asm_807FC620) {
            TaaD->unk18 = 0x28U;
            D_global_asm_807FC620 = 0;
        }
        if (TaaD->unk18) {
            if ((TaaD->unk18 == 0x28) || (RandClamp(10) == 5)) {
                intensity = recomp_get_lightning_intensity();
                if (intensity > 0) {
                    func_global_asm_80659670(intensity, intensity, intensity, TaaD->unk1A);
                    if ((D_global_asm_80750190 == 0) && (TaaD->unk21 == 0)) {
                        var_s0 = 70;
                        if (current_map == MAP_CASTLE) {
                            var_s0 = 45;
                        }
                        func_global_asm_80608DA8(0x9C, var_s0, 0x7F, 0x1E, (RANDNUM() >> 0xF) % 3);
                        if (current_map == MAP_GALLEON_PUFFTOSS) {
                            TaaD->unk21 = 80;
                        } else {
                            TaaD->unk21 = 50;
                        }
                    }
                }
                TaaD->unk1E = MAX(TaaD->unk1E, 4);
                TaaD->unk1C = TaaD->unk1E;
            }
            TaaD->unk18--;
        }
        func_global_asm_80711410(TaaD->unk4, TaaD->unk8, 1.0f, TaaD->unk1A, 1.0f);
        break;
    case 0xFF:
        if (func_global_asm_807122B4()) {
            TaaD->unk0 = 0U;
        }
        break;
    }
    func_global_asm_8066466C();
    func_global_asm_80664D20();
    D_global_asm_807FC621 |= 0x80;
}

s16 playSound(s16 arg0, s32 arg1, f32 arg2, f32 arg3, u8 arg4, u8 arg5);
void func_global_asm_80608DA8(s32, u8, s32, s32, s32);
extern void *_malloc(s32);
extern f32 D_global_asm_80770DCC;
extern f32 D_global_asm_80770DD0;
extern f32 D_global_asm_80770DD4;
extern f32 D_global_asm_807480DC;
extern s8 D_global_asm_8077058C;
extern u8 D_global_asm_80770DC9;
extern f32 D_global_asm_807F621C;
extern f32 D_global_asm_807F6220;
extern f32 D_global_asm_807F6224;
extern u8 is_cutscene_active;

typedef struct InstanceData806443E4 {
    s32 unk0;
    f32 unk4;
    f32 unk8;
    f32 unkC;
} InstanceData806443E4;

// @recomp: Japes stormy area lightning
RECOMP_PATCH void func_global_asm_806443E4(Prop_ScriptData *arg0, s16 arg1, s16 arg2, s16 arg3) {
    InstanceData806443E4 *var_v1;
    f32 var_f16;
    f32 var_f14;
    f32 dx, dy, dz;
    f32 intensity;

    // fake match
    if (gPlayerPointer->PaaD) {
    }

    if (gPlayerPointer->PaaD->unk1F0 & 0x20000000) {
        return;
    }
    if (arg0->unk0 == NULL) {
        var_v1 = _malloc(0x10);
        arg0->unk0 = var_v1;
        var_v1->unk0 = 0;
        var_v1->unk4 = 0.0f;
        var_v1->unk8 = 0.0f;
        var_v1->unkC = 0.0f;
    }
    var_v1 = arg0->unk0;
    dz = character_change_array->look_at_eye_z - D_global_asm_807F6224;
    dx = character_change_array->look_at_eye_x - D_global_asm_807F621C;
    dy = character_change_array->look_at_eye_y - D_global_asm_807F6220;
    var_f16 = _sqrtf(SQ(dz) + (SQ(dx) + SQ(dy)));
    if ((character_change_array->chunk == 0xE) && (is_cutscene_active != 1)) {
        var_f14 = 1.0f;
    } else if (character_change_array->chunk == 7) {
        var_f14 = 0.0f;
    } else {
        var_f16 -= _sqrtf(SQ(D_global_asm_807F621C - 1714.0f) + SQ(D_global_asm_807F6220 - 226.0f) + SQ(D_global_asm_807F6224 - 3410.0f));
        if (var_f16 < 0.0) {
            var_f16 = 0.0f;
        }
        if (var_f16 > 600.0f) {
            var_f14 = 0.0f;
        } else {
            var_f14 = 1.0 - (var_f16 / 600.0f);
        }
    }
    if ((character_change_array->chunk == 0xE) || ((character_change_array->chunk == 0xB) && (var_f16 < D_global_asm_807480DC))) {
        func_global_asm_80711410(2.9f, -0x1E, var_f14, 0xE, MAX(0.05, var_f14));
    } else {
        D_global_asm_8077058C = 0;
    }
    if (RandClamp(50) == 0xF) {
        var_v1->unk0 = 0x28;
    }
    if (var_v1->unk0) {
        var_v1->unk0--;
        if (RandClamp(10) == 5) {
            if (var_f16 < 2200.0f) {
                if (D_global_asm_80770DC9 != 0) {
                    if (D_global_asm_80770DD4 < 600.0f) {
                        playSound(0x9C,
                            (s32) ((((var_f14 * 32767.0f * 60.0f) / 255.0f) * (600.0 - D_global_asm_80770DD4)) / 1000.0),
                                  D_global_asm_80770DCC,
                                  0.8f,
                                  0x1E,
                                  (u32) D_global_asm_80770DD0);
                    }
                } else {
                    func_global_asm_80608DA8(0x9C, var_f14 * 60.0f, 0x7F, 0x1E, (RANDNUM() >> 0xF) % 3);
                }
            }
            var_v1->unk4 = 1.0f;
            var_v1->unk8 = 1.0f;
            var_v1->unkC = 1.0f;
        }
    }
    var_v1->unk4 = ((0.4 - var_v1->unk4) * 0.2) + var_v1->unk4;
    var_v1->unk8 = ((0.3 - var_v1->unk8) * 0.2) + var_v1->unk8;
    var_v1->unkC = ((0.3 - var_v1->unkC) * 0.2) + var_v1->unkC;
    intensity = recomp_get_lightning_intensity();
    if (intensity > 0) {
        func_global_asm_80659670(var_v1->unk4 * intensity, var_v1->unk8 * intensity, var_v1->unkC * intensity, 0xE);
    }
}

/* ==========================================================================
 * @recomp: Splitscreen - the bananaport sparkle must drive the player who is
 * actually warping.
 *
 * func_global_asm_8069B3FC is the ACTOR_BANAPORTER behaviour. The warp itself
 * is a player control state, func_global_asm_806DB670 (code_D78D0.c:2920),
 * whose cases 2, 4, 5, 9 and 10 do NOT advance themselves - they sit waiting
 * for this actor to increment control_state_progress for them. The actor did
 * that on gPlayerPointer, which is written exactly once in the whole game
 * (code_CC800.c:144, inside `if (i == 0)`) and is therefore always player 1.
 *
 * So in splitscreen a warp by anyone other than player 1 pumped player 1's
 * state machine while the warping player's own machine stalled forever - the
 * Kong vanished and the camera stayed on the pad.
 *
 * The actor has no owner reference of its own (its additional_actor_data is a
 * single s16), so one is planted at spawn time. The two spawn sites are both
 * inside the warping player's own control state (code_D78D0.c:2925 and :2979),
 * where gCurrentPlayer is that player, and the splitscreen mod's spawnActor
 * replacement stores it into the actor's unk11C - the Actor parent pointer,
 * which nothing in code_9DD70.c ever touches for this actor.
 *
 * unk11C is a safe slot to key on because every actor allocation is zeroed:
 * func_global_asm_80678050 mallocs the actor and immediately calls
 * func_global_asm_80611690 (heap.c:346-355), which zeroes the whole block. So
 * unk11C is NULL unless something set it, and the NULL fallback below keeps
 * single player and Kong Battle bit-identical to vanilla.
 *
 * Body reproduced verbatim from code_9DD70.c:416-492; the only change is
 * resolving `owner` once at the top and using it in place of gPlayerPointer.
 * ========================================================================== */

typedef struct {
    s16 unk0; // y rotation
} AAD_8069B3FC_ss;

extern void playActorAnimation(Actor *, s32);
extern void getBonePosition(Actor *, s32, f32 *, f32 *, f32 *);
extern void deleteActor(Actor *);
extern void renderActor(Actor *, s32);
extern void func_global_asm_8071498C(void (*)(void));
extern void func_global_asm_80717D4C(void);
extern void func_global_asm_807149B8(s32);
extern void func_global_asm_80714950(s32);
extern void func_global_asm_80714C08(void *, f32, Actor *, s32, s32);
extern void func_global_asm_80602B60(s32 arg0, u8 arg1);
extern u8 D_global_asm_8071FC58;
extern u8 D_global_asm_8071FC8C;
extern u8 D_global_asm_8071FCC0;

RECOMP_PATCH void func_global_asm_8069B3FC(void) {
    AAD_8069B3FC_ss *aaD;
    s32 j, i;
    f32 x, y, z;
    PlayerAdditionalActorData *PaaD;
    void *sprite;
    Actor *owner;

    aaD = gCurrentActorPointer->additional_actor_data;

    /* The only change from vanilla: prefer the owner planted at spawn. */
    owner = gCurrentActorPointer->unk11C;
    if (owner == NULL) {
        owner = gPlayerPointer;
    }

    PaaD = owner->PaaD;
    if (ACTOR_UNINITIALIZED(gCurrentActorPointer)) {
        gCurrentActorPointer->noclip_byte = 1;
        gCurrentActorPointer->object_properties_bitfield |= 0x400;
        playActorAnimation(gCurrentActorPointer, 0x298);
        aaD->unk0 = 0;
        playSong(MUSIC_59_GENERIC_TWINKLY_SOUNDS, 1.0f);
        /* @recomp: TEMPORARY - proves this replacement is what the actor
         * behaviour table actually dispatches for ACTOR_BANAPORTER. */
        recomp_printf("[bp] init: owner=%d actor=%d\n",
            (int)(gCurrentActorPointer->unk11C != 0), (int)gCurrentActorPointer->unk58);
    } else {
        getBonePosition(gCurrentActorPointer, 1, &x, &y, &z);
        PaaD->unk210 = x;
        PaaD->unk214 = y;
        PaaD->unk218 = z;
        if (gCurrentActorPointer->control_state_progress < 4) {
            for (i = 2; i < 3; i++) {
                for (j = 0; j < 2; j++) {
                    func_global_asm_8071498C(func_global_asm_80717D4C);
                    func_global_asm_807149B8(1);
                    func_global_asm_80714950((RandClamp(10000) % 120) + 0x50);
                    switch (RandClamp(10000) % 3) {
                        case 0:
                            sprite = &D_global_asm_8071FC58;
                            break;
                        case 1:
                            sprite = &D_global_asm_8071FC8C;
                            break;
                        case 2:
                            sprite = &D_global_asm_8071FCC0;
                            break;
                    }
                    func_global_asm_80714C08(sprite, 0.6f, gCurrentActorPointer, i, 0);
                }
            }
        }
        switch (gCurrentActorPointer->control_state_progress) {
            case 0:
                aaD->unk0 += 0x1E;
                break;
            case 1:
                /* @recomp: TEMPORARY - the case that hands the warp back to the
                 * player. actor_prog was observed stuck at 0, so reaching this
                 * at all is the open question. */
                recomp_printf("[bp] case1: pumping owner, owner_prog=%d\n",
                    (int)owner->control_state_progress);
                owner->control_state_progress++;
                gCurrentActorPointer->control_state_progress++;
                break;
            case 2:
                aaD->unk0 -= 0x2A;
                if (aaD->unk0 < 0) {
                    aaD->unk0 = 0;
                }
                break;
            case 3:
                aaD->unk0 -= 0x2A;
                if (aaD->unk0 < 0) {
                    aaD->unk0 = 0;
                }
                owner->control_state_progress++;
                gCurrentActorPointer->object_properties_bitfield &= 0xFFFF7FFF;
                gCurrentActorPointer->shadow_opacity = 0xFF;
                gCurrentActorPointer->control_state_progress++;
                break;
            case 4:
                aaD->unk0 -= 0x2A;
                if (aaD->unk0 < 0) {
                    aaD->unk0 = 0;
                }
                gCurrentActorPointer->shadow_opacity -= 0x28;
                if (gCurrentActorPointer->shadow_opacity < 0x28) {
                    owner->control_state_progress++;
                    func_global_asm_80602B60(0x3B, 0);
                    deleteActor(gCurrentActorPointer);
                }
                break;
        }
    }
    gCurrentActorPointer->y_rotation += aaD->unk0;
    renderActor(gCurrentActorPointer, 0);
}
