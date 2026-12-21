#include "common_structs.h"
#include "ui.h"
#include "patches_ui.h"

/* @recomp: Splitscreen - used by the sprite probe in func_global_asm_80715E94, which sits above
 * this file's original declaration. */
extern u8 cc_number_of_players;


void setSpriteAlignment(u8 alignment) {
    D_global_asm_807FDB1D = alignment;
}

Gfx *alignHUDTopBottom(Gfx * dl, u8 alignment, s32 top, s32 bottom) {
    s32 margin_reduction = 0;
    if (alignment == 1) {
        return dl;
    }
    gEXPushScissor(dl++);
    gEXPushViewport(dl++);
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, top, 0, bottom);
    if (alignment & ALIGN_POSITION_RIGHT) {
        // Right align
        gEXSetRectAlign(dl++, G_EX_ORIGIN_RIGHT, G_EX_ORIGIN_RIGHT,
            -(D_global_asm_80744490 - margin_reduction) * 4, 0,
            -(D_global_asm_80744490 - margin_reduction) * 4, 0);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_RIGHT, -(D_global_asm_80744490 - margin_reduction) * 4, 0);
    } else if (alignment & ALIGN_POSITION_LEFT) {
        gEXSetRectAlign(dl++, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_LEFT, 0, -margin_reduction * 4, 0, -margin_reduction * 4);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_LEFT, 0, 0);
    }
    return dl;
}

Gfx *alignHUD(Gfx * dl, u8 alignment) {
    return alignHUDTopBottom(dl, alignment, 0, D_global_asm_80744494);
}

Gfx *alignHUDGameplay(Gfx *dl, u8 alignment) {
    if (alignment == 1) {
        return dl;
    }
    s32 margin_reduction = recomp_get_ui_pillar();
    gEXPushScissor(dl++);
    gEXPushViewport(dl++);
    gDPSetScissor(dl++, G_SC_NON_INTERLACE, 0, 0, D_global_asm_80744490, D_global_asm_80744494);
    if (alignment & ALIGN_POSITION_RIGHT) {
        // Right align
        gEXSetRectAlign(dl++, G_EX_ORIGIN_RIGHT, G_EX_ORIGIN_RIGHT,
            -(D_global_asm_80744490 - margin_reduction) * 4, 0,
            -(D_global_asm_80744490 - margin_reduction) * 4, 0);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_RIGHT, -(D_global_asm_80744490 - margin_reduction) * 4, 0);
    } else if (alignment & ALIGN_POSITION_LEFT) {
        gEXSetRectAlign(dl++, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_LEFT, -margin_reduction * 4, 0, -margin_reduction * 4, 0);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_LEFT, -margin_reduction * 4, 0);
    }
    return dl;
}

Gfx *popHUD(Gfx *dl, u8 alignment) {
    if (alignment == 1) {
        return dl;
    }
    gEXPopScissor(dl++);
    gEXPopViewport(dl++);
    // Clear gEX
    gEXSetRectAlign(dl++, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
    gEXSetViewportAlign(dl++, G_EX_ORIGIN_NONE, 0, 0);
    return dl;
}

extern Mtx identity_fixed_mtx;
extern s32 cur_drawn_model_transform_id;
extern s32 cur_model_transform_id_offset;
extern u8 disable_sprite_interpolation;
extern u8 cur_drawn_model_skip_interpolation;
Gfx *set_model_matrix_group(Gfx * dl, void *geo_list, u8 skip_rotation, u8 *pushed);
Gfx *pop_model_matrix_group(Gfx *dl);

//@recomp: Drawing sprite gfx function
int ss_adventure_splitscreen(void);              /* defined further down this file */
void tick_actor_interpolation_lockdowns(void);   /* patches_matrix.c */
RECOMP_PATCH Gfx * func_global_asm_80715E94(Struct80717D84* sprite, Gfx *dl, s16 arg2) {
    s32 i;
    u8 sp15B;
    u8 sp15A;
    u8 sp159;
    f32 sp154;
    f32 sp150;
    f32 sp14C;
    Gfx* temp_s0;
    u8 pushed_matrix_group;
    u8 raw_alignment;
    
    sp154 = 1.0f;
    sp150 = 1.0f;
    sp14C = 1.0f;
    if (sprite->unk38C & 0x50) {
        return dl;
    }
    /* @recomp: Splitscreen - hide world sprites for THIS viewport's player, not player 1
     * (2026-11-28). This is a per-viewport draw, and the test read gPlayerPointer (always player 1):
     * while player 1 was in control state 0x67 or 0x83 (code_EFDC0.c:1393/1401), sprites and
     * particles vanished from players 2-4's screens too, and players 2-4 in those states hid
     * nothing on their own (vis-shared-sprite-hide-gplayerpointer). cc_player_index is the
     * viewport index during the loop. WORLD sprites only (unk36F == 0): a screen-space sprite
     * (unk36F != 0) is drawn once after the loop, where cc_player_index is the LAST viewport, so it
     * keeps gPlayerPointer as before (2026-11-28 fix review, overlays-sprite-hide-postloop-last-player).
     * Single player and Kong Battle read gPlayerPointer as before. */
    Actor *ss_vp = (ss_adventure_splitscreen() && (sprite->unk36F == 0) && (character_change_array != NULL) &&
                    (character_change_array[cc_player_index].playerPointer != NULL))
                       ? character_change_array[cc_player_index].playerPointer : gPlayerPointer;
    if ((((ss_vp->control_state == 0x83) || (ss_vp->control_state == 0x67)) && !(sprite->unk38C & 0x20)) || (((global_properties_bitfield & 0x100002) == 0x100002) && !(sprite->unk38C & 0x100))) {
        return dl;
    }
    raw_alignment = sprite->unk36F;
    if (sprite->unk36F & ALIGN_HIDING_IN_OVERSCAN) {
        if (((sprite->unk340 * 0.25) < 11) || ((sprite->unk340 * 0.25) > 309)) {
            return dl;
        }
    }
    /* @recomp: Splitscreen probe (2026-10-26). The user's screenshots show a translucent light
     * streak and the butterflies at IDENTICAL viewport-relative positions in both viewports -
     * i.e. drawn from player 1's camera into player 2's viewport. The distant-screen quads
     * (8066308C) were measured and never ran; the solar flare (807007B8) is single-player only.
     * Catalogue every sprite type actually drawn, once per (update callback, viewport): the
     * callback (+0x328) names the code that positions it, unk36F != 0 means screen-space. */
    if (cc_number_of_players >= 2) {
        static void *ss_sp_seen_cb[48];
        static u8 ss_sp_seen_p[48];
        static s32 ss_sp_seen_n = 0;
        static s32 ss_sp_seen_map = -1;
        s32 k;
        if (ss_sp_seen_map != (s32)current_map) {
            ss_sp_seen_map = current_map;
            ss_sp_seen_n = 0;
        }
        for (k = 0; k < ss_sp_seen_n; k++) {
            if (ss_sp_seen_cb[k] == sprite->unk328 && ss_sp_seen_p[k] == cc_player_index) {
                break;
            }
        }
        if (k == ss_sp_seen_n && ss_sp_seen_n < 48) {
            ss_sp_seen_cb[ss_sp_seen_n] = sprite->unk328;
            ss_sp_seen_p[ss_sp_seen_n] = cc_player_index;
            ss_sp_seen_n++;
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=sprite cb=%08X def=%08X align=%d mode=%d x=%d y=%d z=%d chunk=%d\n",
                (int)current_map, (int)cc_number_of_players, (int)cc_player_index,
                (u32)sprite->unk328, (u32)sprite->unk330, (int)sprite->unk36F, (int)sprite->unk32C,
                (int)sprite->unk340, (int)sprite->unk344, (int)sprite->unk348, (int)sprite->unk388);
        }
    }
    if (arg2 == -1) {
        arg2 = sprite->unk38A;
    }
    if (sprite->unk388 != -1) {
        if (raw_alignment != 0) {
            // @recomp: disable sprite culling
            if (!func_global_asm_806522CC(sprite->unk340 * 0.25, sprite->unk344 * 0.25, sprite->unk388)) {
                return dl;
            }
        } else {
            if (arg2 != sprite->unk388) {
                return dl;
            }
        }
    }
    if (raw_alignment) {
        dl = alignHUD(dl, raw_alignment);
    }
    temp_s0 = sprite->unk0[sprite->unk21++].unk0[D_global_asm_807444FC];
    // Mtx tag
    cur_drawn_model_transform_id = sprite->sprite_index;
    cur_model_transform_id_offset = 0;
    gSPMatrix(dl++, &identity_fixed_mtx, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    cur_drawn_model_skip_interpolation = disable_sprite_interpolation;
    if (sprite->unk36F & ALIGN_NO_INTERP) {
        cur_drawn_model_skip_interpolation = TRUE;
    }
    dl = set_model_matrix_group(dl, NULL, FALSE, &pushed_matrix_group);
    cur_drawn_model_skip_interpolation = FALSE;
    //
    gSPDisplayList(dl++, osVirtualToPhysical(temp_s0));
    gDPPipeSync(temp_s0++);
    // Mtx untag
    gSPPopMatrix(dl++, G_MTX_MODELVIEW);
    if (pushed_matrix_group) {
        dl = pop_model_matrix_group(dl);
    }
    //
    gDPSetCycleType(temp_s0++, G_CYC_1CYCLE);
    gSPLoadGeometryMode(temp_s0++, 0);
    gDPSetColorDither(temp_s0++, G_CD_DISABLE);
    if (sprite->unk36E != 0) {
        gSPSetGeometryMode(temp_s0++, G_ZBUFFER | G_SHADE | G_SHADING_SMOOTH);
        gDPSetRenderMode(temp_s0++, G_RM_ZB_CLD_SURF, G_RM_ZB_CLD_SURF2);
    } else {
        gSPSetGeometryMode(temp_s0++, G_SHADE | G_SHADING_SMOOTH);
        gDPSetRenderMode(temp_s0++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    }
    gSPTexture(temp_s0++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCombineMode(temp_s0++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    if ((sprite->unk330->unk14 == 0) && (func_global_asm_80651B64(arg2) != 0)) {
        func_global_asm_8065C334(sprite->unk340, sprite->unk344, sprite->unk348, 0, &sp15B, &sp15A, &sp159, arg2);
        sp154 = (sp15B / 255.0);
        sp150 = (sp15A / 255.0);
        sp14C = (sp159 / 255.0);
    }
    gDPSetPrimColor(temp_s0++, 0, 0, sprite->unk36A * sp154, sprite->unk36B * sp150, sprite->unk36C * sp14C, sprite->unk36D);
    if (raw_alignment != 0) {
        gSPMatrix(temp_s0++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
        gSPMatrix(temp_s0++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        temp_s0 = func_global_asm_805FD030(temp_s0);
        if (raw_alignment == 1) {
            if (sprite->unk388 == -1) {
                gDPSetScissor(temp_s0++, G_SC_NON_INTERLACE,
                    sprite->unk38E,
                    sprite->unk390,
                    sprite->unk392,
                    sprite->unk394
                );
            }
        }
    }
    gSPMatrix(temp_s0++, osVirtualToPhysical(sprite->unk128[cc_player_index][D_global_asm_807444FC]), G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    for (i = 0; i < sprite->unk380; i++) {
        if ((D_global_asm_807F6009 != 5) || (D_global_asm_807F600C != sprite->unk370[i])) {
            gDPPipeSync(temp_s0++);
            switch (sprite->unk330->unkB) {
                case 0:
                    gDPLoadTextureBlock_4b(temp_s0++, sprite->unk370[i],
                        sprite->unk330->unkA,
                        sprite->unk330->unkC, sprite->unk330->unkE,
    		            0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD    
                    );
                    break;
                case 1:
                    gDPLoadTextureBlock(temp_s0++, sprite->unk370[i],
                        sprite->unk330->unkA, G_IM_SIZ_8b,
                        sprite->unk330->unkC, sprite->unk330->unkE,
    		            0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD
                    );
                    break;
                case 2:
                    gDPLoadTextureBlock(temp_s0++, sprite->unk370[i],
                        sprite->unk330->unkA, G_IM_SIZ_16b,
                        sprite->unk330->unkC, sprite->unk330->unkE,
    		            0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD
                    );
                    break;
                case 3:
                    gDPLoadTextureBlock(temp_s0++, sprite->unk370[i],
                        sprite->unk330->unkA, G_IM_SIZ_32b,
                        sprite->unk330->unkC, sprite->unk330->unkE,
    		            0,
                        G_TX_NOMIRROR | G_TX_CLAMP, G_TX_NOMIRROR | G_TX_CLAMP,
                        G_TX_NOMASK, G_TX_NOMASK,
                        G_TX_NOLOD, G_TX_NOLOD
                    );
                    break;
            }
            D_global_asm_807F600C = sprite->unk370[i];
        }
        gSPVertex(temp_s0++, osVirtualToPhysical(sprite->unk28 + (i << 2)), 4, 0);
        gSP2Triangles(temp_s0++, 0, 1, 3, 0, 0, 2, 3, 0);
    }
    gSPPopMatrix(temp_s0++, G_MTX_MODELVIEW);
    gDPPipeSync(temp_s0++);
    gDPSetColorDither(temp_s0++, G_CD_MAGICSQ);
    if (raw_alignment != 0) {
        gSPMatrix(temp_s0++, &D_2000000, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
        gSPMatrix(temp_s0++, &D_2000200, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
        if (raw_alignment == 1) {
            if (sprite->unk388 == -1) {
                gDPSetScissor(temp_s0++, G_SC_NON_INTERLACE,
                    0,
                    0,
                    D_global_asm_80744490,
                    D_global_asm_80744494
                );
            }
        }
    }
    gDPPipeSync(temp_s0++);
    gSPEndDisplayList(temp_s0++);
    if (raw_alignment > 1) {
        dl = popHUD(dl, raw_alignment);
    }
    D_global_asm_807F6009 = 5;
    return dl;
}

//@recomp: Draw HUD Numbers
RECOMP_PATCH Gfx *func_global_asm_806F9D8C(s32 arg0, Struct806FA504_arg1 *arg1, Gfx *dl) {
    Struct806F9D8C_arg14 *sp74;
    Struct80750948 *temp_v0_3;
    u8 sp6C[4];
    u8 sp6B;
    f32 temp_f0;
    s32 var_a2;
    s32 sp5C;
    u8 alignment;

    sp74 = arg1->unk14;
    temp_f0 = func_global_asm_80612794(arg1->unk10);
    sp6B = temp_f0 * 255.0;
    sp5C = 0;
    alignment = 1;
    if (D_global_asm_80754280->hud_item[arg0].screen_x < 80) {
        alignment = ALIGN_LEFT;
    } else if (D_global_asm_80754280->hud_item[arg0].screen_x > 240) {
        alignment = ALIGN_RIGHT;
    }
    temp_v0_3 = func_global_asm_806C7C94(0U);
    gEXPushScissor(dl++);
    gEXPushViewport(dl++);
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, D_global_asm_80744494);
    if (alignment == ALIGN_RIGHT) {
        // Right align
        gEXSetRectAlign(dl++, G_EX_ORIGIN_RIGHT, G_EX_ORIGIN_RIGHT,
            -D_global_asm_80744490 * 4, 0,
            -D_global_asm_80744490 * 4, 0);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_RIGHT, -D_global_asm_80744490 * 4, 0);
    } else if (alignment == ALIGN_LEFT) {
        gEXSetRectAlign(dl++, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_LEFT, 0, 0, 0, 0);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_LEFT, 0, 0);
    }
    // dl = alignHUDTopBottom(dl, alignment, temp_v0_3->unk4, temp_v0_3->unk8);
    gSPMatrix(dl++, &D_2000080, G_MTX_PROJECTION | G_MTX_LOAD | G_MTX_NOPUSH);
    guTranslate(&sp74->unk8[D_global_asm_807444FC], arg1->unk4 * (1.0f - temp_f0), arg1->unk8 * (1.0f - temp_f0), 0.0f);

    switch (D_global_asm_80754280->hud_item[arg0].unk_2c) {
        case 1:
            _sprintf(sp6C, "o");
            break;
        case 2:
            _sprintf(sp6C, "NA");
            break;
        default:
            if (arg0 == 5) {
                var_a2 = func_global_asm_80612E40(D_global_asm_80754280->hud_item[arg0].hud_count * 0.006666667f);
            } else {
                var_a2 = D_global_asm_80754280->hud_item[arg0].hud_count;
            }
            _sprintf(sp6C, "%d", var_a2);
            break;
    }
    gSPMatrix(dl++, &sp74->unk8[D_global_asm_807444FC], G_MTX_MODELVIEW | G_MTX_MUL | G_MTX_PUSH);
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0, 0, 0, sp6B);
    D_global_asm_807FD7E4 = sp6B;
    gSPDisplayList(dl++, &D_1000118);
    gDPSetCombineLERP(dl++, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0);
    if ((D_global_asm_80744490 * 0.5) < D_global_asm_80754280->hud_item[arg0].screen_x) {
        sp5C = getCenterOfString(0x81, sp6C);
    }
    dl = printStyledText(dl, 0x81, (sp74->unk0 - sp5C) * 4, sp74->unk4 * 4, sp6C, 0U);
    dl = popHUD(dl, alignment);
    gSPPopMatrix(dl++, G_MTX_MODELVIEW);
    gDPPipeSync(dl++);
    return dl;
}

//@recomp: Menu Sprite Init
RECOMP_PATCH void func_menu_80030894(MenuAdditionalActorData *arg0, void *sprite, s32 x, s32 y, f32 scale, u8 arg5, s32 arg6) {
    Struct80717D84 *sp3C;
    Struct80717D84_80030894 *temp_v0;
    f32 dX;
    f32 dY;
    f32 d;
    f32 temp_f2;
    u8 alignment;

    func_global_asm_80714998(arg5);
    alignment = 1;
    switch (arg6) {
        case 0:
            // A/B Buttons (Barrel Screen, File Select, File Info, Delete Select,
            //              Delete Confirm, Multi Type, multi join, multi scores,
            //              sound, options, mystery, minigame scores)
            // LR Joystick (Barrel Screen, Delete Select, Delete Confirm)
            // C Up Button (Multi Join)
            // Start Button (Multi Join)
        case 0xB: // A/B Buttons (Multi Join)
        case 0xD: // A/B/CDown Buttons (Multi Join)
        case 0x10:  // A Button (Mystery Menu)
        case 0x11: // Z Button (Mystery Menu)
            if (x > 240) {
                alignment = ALIGN_RIGHT | ALIGN_HIDING_IN_OVERSCAN;
            } else if (x < 80) {
                alignment = ALIGN_LEFT | ALIGN_HIDING_IN_OVERSCAN;
            }
            break;
        case 2: // GB, Orange (file select screen)
        case 3: // GB (Delete Select)
        case 4: // LR Joystick (file select screen, multi type, multi join, sound, options), Orange (Delete Select)
        case 6: // Menu Icons (inside the barrel)
        case 7: // Fairy menu icon (inside the barrel)
        case 8: // Orange (Delete confirm)
        case 9: // GB (File info screen)
        case 12: // Z Button (sound, options)
        case 14: // Fairy (Mystery Menu)
        case 15: // Kong Heads (file info screen), kong placeholders (multi join)
        case 0x12: // Barrel Bottom
        default:
            break;
    }
    setSpriteAlignment(alignment);
    func_global_asm_807149FC(-1);
    func_global_asm_80714950((s32)arg0);
    func_global_asm_8071498C((void*)func_menu_80030C14);
    func_global_asm_80714A28(1);
    sp3C = drawSpriteAtPosition(sprite, scale, x, y, -10.0f);
    temp_v0 = _malloc(sizeof(Struct80717D84_80030894));
    sp3C->unk384 = (void*)temp_v0;
    temp_v0->unk0 = arg6;
    temp_v0->unk4 = arg0->unk15;
    temp_v0->unk8 = sp3C->unk340;
    temp_v0->unkC = sp3C->unk344;
    switch (arg6) {
        case 14:
            sp3C->unk360 = -sp3C->unk360;
            // fallthrough
        case 0:
        case 1:
        case 11:
        case 12:
        case 13:
        case 16:
        case 17:
        case 19:
            dX = 640.0f - temp_v0->unk8;
            dY = 480.0f - temp_v0->unkC;
            d = _sqrtf(SQ(dX) + SQ(dY));
            temp_f2 = 1040.0f - d;
            temp_v0->unk10 = -(dX / d) * temp_f2;
            temp_v0->unk14 = -(dY / d) * temp_f2;
            temp_v0->unk18 = sp3C->unk360;
            break;
        case 2:
        case 3:
        case 10:
            temp_v0->unk8 = x;
            temp_v0->unk10 = scale;
            temp_v0->unk14 = 0.0f;
            break;
        case 15:
            temp_v0->unk8 = x;
            break;
        default:
            temp_v0->unk10 = scale;
            temp_v0->unk14 = 0.0f;
            break;
    }
    if (D_menu_80033F38 == 0) {
        sp3C->unk36A = 0x80;
        sp3C->unk36B = 0x80;
        sp3C->unk36C = 0x80;
    }
    D_menu_80033F38 = 1;
}

// @recomp: Draw HUD Item
RECOMP_PATCH void func_global_asm_806F9744(Struct806F9744_arg0 *arg0, s32 arg1, f32 x, f32 y, s32 arg4) {
    s32 temp[2]; // TODO: Hmm
    s32 sp2C;
    Struct806F9744_arg0_unk14 *temp_s0;
    u8 alignment;

    temp_s0 = arg0->unk14;
    sp2C = 2;
    alignment = 1;
    if (x < 80) {
        alignment = ALIGN_LEFT;
    } else if (x > 240) {
        alignment = ALIGN_RIGHT;
    }
    setSpriteAlignment(alignment);
    func_global_asm_807149FC(-1);
    if (arg1 == 0xE) {
        sp2C = 1;
    }
    func_global_asm_80714998(sp2C);
    func_global_asm_80714944(arg4);
    func_global_asm_80714950((s32)arg0);
    func_global_asm_8071498C(func_global_asm_8071BE04);
    func_global_asm_80714A28(0x21);
    if (arg1 == 3) {
        changeActorColor(0xFF, 0, 0, 0xFF);
    }
    temp_s0->unk8 = drawSpriteAtPosition(func_global_asm_806FACE8(arg1), 1.0f, x, y, -10.0f);
    temp_s0->unk2 = 0;
    if (arg1 == 7) {
        temp_s0->unk4 = 1;
    } else {
        temp_s0->unk4 = 0;
    }
    // TODO: unk8 is otherSpriteControl*?
    func_global_asm_806F94AC(temp_s0->unk8, arg1);
}

Gfx* displayImage_simple(Gfx* dl, s32 x, s32 y, s32 width, s32 height, s16 texture_index, s32 fmt, s32 size, f32 xScale, f32 yScale, u8 xflip, u8 yflip) {
    void *texture = func_global_asm_8068C12C(texture_index);
    gDPPipeSync(dl++);
    switch (size) {
        case 0:
            gDPLoadTextureTile(dl++, texture, fmt, G_IM_SIZ_4b,
                width, height,
                0, 0, width - 1, height - 1,
                0,
                G_TX_CLAMP, G_TX_CLAMP,
                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            break;
        case 1:
            gDPLoadTextureTile(dl++, texture, fmt, G_IM_SIZ_8b,
                width, height,
                0, 0, width - 1, height - 1,
                0,
                G_TX_CLAMP, G_TX_CLAMP,
                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            break;
        case 2:
            gDPLoadTextureTile(dl++, texture, fmt, G_IM_SIZ_16b,
                width, height,
                0, 0, width - 1, height - 1,
                0,
                G_TX_CLAMP, G_TX_CLAMP,
                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            break;
        case 3:
            gDPLoadTextureTile(dl++, texture, fmt, G_IM_SIZ_32b,
                width, height,
                0, 0, width - 1, height - 1,
                0,
                G_TX_CLAMP, G_TX_CLAMP,
                G_TX_NOMASK, G_TX_NOMASK, G_TX_NOLOD, G_TX_NOLOD);
            break;
    }

    s32 dsdx = (s32)((1 << 10) / xScale);
    s32 dtdy = (s32)((1 << 10) / yScale);
    s32 s_start = 0;
    s32 t_start = 0;
    s32 x0, x1, y0, y1;

    if (xflip) {
        s_start = (width - 1) << 5;
        dsdx = -dsdx;
        x1 = x;
        x0 = x1 - (s32)(width * xScale);
    } else {
        x0 = x;
        x1 = x + (s32)(width * xScale);
    }

    if (yflip) {
        t_start = (height - 1) << 5;
        dtdy = -dtdy;
        y1 = y;
        y0 = y1 - (s32)(height * yScale);
    } else {
        y0 = y;
        y1 = y + (s32)(height * yScale);
    }

    gSPTextureRectangle(dl++,
        x0 << 2, y0 << 2,
        x1 << 2, y1 << 2,
        G_TX_RENDERTILE,
        s_start, t_start, dsdx, dtdy);

    gDPPipeSync(dl++);
    return dl;
}

//@recomp: Demo tv corner borders
RECOMP_PATCH Gfx *func_global_asm_806FF144(Gfx *dl) {
    s32 width, height, pillar;
    recomp_get_ui_bounds(&width, &height);
    // pillar = 10 + ((width - 426) / 1.9f);
    pillar = (width - 320) >> 1;

    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gSPMatrix(dl++, &D_2000080, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gDPSetScissor(dl++, G_SC_NON_INTERLACE, 0, 0, D_global_asm_80744490, D_global_asm_80744494);
    dl = displayImage(dl, 0x3A, 3, 1, 0x40, 0x40, 0x3E - pillar, 0x3E, 2.0f, 2.0f, 0, 0.0f);
    dl = displayImage(dl, 0x3A, 3, 1, 0x40, 0x40, D_global_asm_80744490 + pillar - 0x3E, 0x3E, 2.0f, 2.0f, 0x5A, 0.0f);
    dl = displayImage(dl, 0x3A, 3, 1, 0x40, 0x40, D_global_asm_80744490 + pillar- 0x3E, D_global_asm_80744494 - 0x3E, 2.0f, 2.0f, 0xB4, 0.0f);
    dl = displayImage(dl, 0x3A, 3, 1, 0x40, 0x40, 0x3E - pillar, D_global_asm_80744494 - 0x3E, 2.0f, 2.0f, 0x10E, 0.0f);
    return dl;
}

//@recomp: DKTV "DK TV" text
RECOMP_PATCH Gfx *func_global_asm_8071338C(Gfx *dl) {
    u8 *string;
    f32 temp;
    s32 width, height, pillar;
    recomp_get_ui_bounds(&width, &height);
    pillar = 10 + ((width - 320) >> 1);

    string = getTextString(0xC, 0, 1);
    gDPSetCombineMode(dl++, G_CC_DECALRGBA, G_CC_DECALRGBA);
    gSPMatrix(dl++, &D_global_asm_807FDAC0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    temp = 20.0f;
    temp *= 2.0f;
    temp *= 4.0f;
    dl = printStyledText(dl, 1, (35 - pillar) * 8, temp, string, 4);
    return dl;
}

extern void func_global_asm_8061134C(void*);
extern Gfx *func_global_asm_807132DC(Gfx *);
extern Gfx *func_global_asm_807135B4(Gfx *);
extern Gfx *func_global_asm_80713438(Gfx *, s32);
extern Gfx *func_global_asm_80713764(Gfx *, s32, f32);
extern void func_global_asm_8062C99C(void *, s32, s32, s32, s32);
extern u32 D_global_asm_80755320;

// @recomp: DKTV Handler
RECOMP_PATCH Gfx *func_global_asm_807138CC(Gfx *dl) {
    void *temp_v0;
    f32 temp_f0;
    u8 temp_t2;

    temp_v0 = _malloc(0x10);
    func_global_asm_8061134C(temp_v0);
    func_global_asm_8062C99C(temp_v0, 0, 0, 320, 240);
    dl = func_global_asm_807132DC(dl);
    dl = func_global_asm_807135B4(dl);
    dl = func_global_asm_8071338C(dl);
    D_global_asm_80755320++;
    if (D_global_asm_80755320 < 0xD3U) {
        temp_f0 = ((f32) (0xD2 - D_global_asm_80755320)) * 0.033333335f;
        temp_f0 = CLAMP(temp_f0, 0.0f, 1.0f);
        temp_t2 = 255.0f * temp_f0;
        dl = func_global_asm_80713438(dl, temp_t2);
        dl = func_global_asm_80713764(dl, temp_t2, 0);
    }
    gSPViewport(dl++, temp_v0);
    dl = func_global_asm_806FF144(dl);
    return dl;
}

//@recomp: Locked camera icon
RECOMP_PATCH Gfx *func_global_asm_8068D8C8(Gfx *dl, s32 arg1) {
    gSPDisplayList(dl++, &D_1000118);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xA0);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gSPMatrix(dl++, &D_2000080, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    dl = alignHUD(dl, ALIGN_RIGHT);
    dl = displayImage_simple(dl,
        D_global_asm_80744490 - 50, D_global_asm_80744494 - 40,
        32, 32,
        ((((u32)object_timer >> 1) & 0xF) + 0x8F),
        G_IM_FMT_RGBA, 2,
        1.0f, 1.0f,
        0, 0);
    dl = popHUD(dl, ALIGN_RIGHT);
    return dl;
}

// @recomp: Draw GB Acquisition HUD
RECOMP_PATCH void func_global_asm_806F9B64(s32 arg0) {
    GlobalASMStruct71 **counter;
    GlobalASMStruct71 *previousCounter;
    s32 i;

    // Below is equivalent to &D_global_asm_80754280->hud_item[arg0].counter_pointer
    // but need to change the syntax to fix regalloc.
    counter = (GlobalASMStruct71**)&D_global_asm_80754280->hud_item[arg0].counter_pointer;
    func_global_asm_806F966C(counter);
    func_global_asm_806F96CC(*counter, 0);
    (*counter)->unk10 = 0;
    previousCounter = (*counter)->unk14;
    previousCounter->unk0 = D_global_asm_80754280->hud_item[arg0].screen_x + 20;
    previousCounter->unk4 = D_global_asm_80754280->hud_item[arg0].screen_y - 20;
    for (i = 0; i < 5; i++) {
        setSpriteAlignment(ALIGN_LEFT);
        func_global_asm_807149FC(-1);
        func_global_asm_8071498C(func_global_asm_806F9AF0);
        func_global_asm_80714950(i);
        D_global_asm_807FD7A0[i] = -100.0f;
        drawSpriteAtPosition(D_global_asm_80750518[i], 1.0f, -200.0f, 0.0f, -10.0f);
    }
}

//@recomp: Display remaining menus in various minigames
RECOMP_PATCH void func_bonus_8002733C(Struct8002733C *arg0) {
    s16 i;
    s16 x;

    x = 280;
    for (i = 0; i < 5; i++) {
        if (arg0->unk4[i] != NULL) {
            func_global_asm_80715908(arg0->unk4[i]);
        }
        arg0->unk18[i] = 0;
        setSpriteAlignment(ALIGN_RIGHT);
        func_global_asm_807149FC(-1);
        func_global_asm_80714998(2);
        func_global_asm_80714944(i * 3);
        func_global_asm_8071498C(func_global_asm_8071A038);
        func_global_asm_80714950((s32)&arg0->unk18[i]);
        arg0->unk4[i] = drawSpriteAtPosition(&D_global_asm_8071FFD4, 1.0f, x, 210.0f, -10.0f);
        x -= 30;
    }
    playSound(0x3E4, 0x7FFF, 63.0f, 1.0f, 5, 0);
}

// @recomp: some scissor/viewport alignment code. Only trigger this when we want
RECOMP_PATCH Gfx *func_global_asm_8070068C(Gfx *dl) {
    gSPMatrix(dl++, &D_2000100, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPViewport(dl++, osVirtualToPhysical(&character_change_array->unk250[D_global_asm_807444FC]));
    if (D_global_asm_807FDB1D < 2) {
        gDPSetScissor(
            dl++,
            G_SC_NON_INTERLACE,
            character_change_array[0].unk270[0],
            character_change_array[0].unk270[1],
            character_change_array[0].unk270[2],
            character_change_array[0].unk270[3]
        );
    }
    return dl;
}

//@recomp: Display minigame timer
RECOMP_PATCH Gfx *func_global_asm_806A2B90(Gfx *dl, Actor *arg1) {
    AAD_global_asm_806A2A10 *sp5C;
    s32 sp58;
    s32 sp54;
    s32 sp50;
    s32 sp4C;
    s32 var_v0; // 48
    Struct80754AD0 *temp; // 44
    f32 sp40;
    s32 sp3C;
    f32 sp38;
    f32 sp34;
    s32 sp30;
    u8 alignment;

    sp5C = arg1->AAD_as_array[0];
    if (func_global_asm_805FCA64()) {
        gSPDisplayList(dl++, &D_1000118);
        gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, arg1->shadow_opacity);
        gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
        sp30 = arg1->unk15F;
        if (sp30 == 0xB) {
            dl = func_global_asm_8070068C(dl);
            temp = func_global_asm_806FD9B4(sp5C->unk10);
            dl = printStyledText(dl, 0x86, 
                arg1->x_position * 4.0f,
                ((character_change_array->unk270[3] * 4) - 0x3C),
                temp->unk4, 1U);
        } else {
            var_v0 = 8;
            sp40 = 6.2831854820251465 - (2.0 * arg1->unk160);
            if (arg1->unk168 == 3) {
                var_v0 = -7;
            }
            alignment = 1;
            if (arg1->x_position > 200) {
                alignment = ALIGN_RIGHT;
            } else if (arg1->x_position < 120) {
                alignment = ALIGN_LEFT;
            }
            if (alignment != 1) {
                dl = alignHUD(dl, ALIGN_RIGHT);
            }
            setSpriteAlignment(alignment);
            dl = func_global_asm_806FE078(dl, 
                sp5C->unk10, sp30, 
                arg1->x_position + var_v0, 
                arg1->y_position + 5.0f, 0.0f, 1.0f);
            setSpriteAlignment(0);
            if (alignment != 1) {
                dl = popHUD(dl, alignment);
            }
            if (arg1->control_state == 2) {
                dl = func_global_asm_8070068C(dl);
                setSpriteAlignment(alignment);
                sp34 = func_global_asm_80612D1C(sp40);
                sp38 = func_global_asm_80612D10(sp40);
                drawSpriteAtPosition(&D_global_asm_8071FC58, 0.5f,
                    (sp34 * 40.0) + (40.0f + arg1->x_position), 
                    (sp38 * 25.0) + arg1->y_position,
                    0.0f);
            }
        }
    }
    return dl;
}

//@recomp: Displays any counter text, with setting the scissor
RECOMP_PATCH Gfx* func_global_asm_8068DC54(Gfx* dl, s16 arg1, s16 arg2, s16* arg3, s16 arg4, u8* arg5) {
    f32 sp74;
    s16 temp_s0;
    u8 sp70[2];
    s16 temp_v1;
    u8 sp6C[2];
    s16 var_s0;
    u8 sp68[2];
    s16 temp_f6;
    u8 sp64[2];
    s8 sp60[4];
    s16 sp5E;
    s16 var_v1;
    s32 var_v1_2;
    s16 temp_f18;
    u8 temp;

    sp5E = arg4 < *arg3 ? -1 : 1;
    if (arg4 != *arg3) {
        if (*arg5 != 0) {
            temp = *arg5 - 1;
            *arg5 = temp;
            if (!(*arg5 & 0xFF)) {
                *arg3 += sp5E;
                if (arg4 != *arg3) {
                    *arg5 = 0xC;
                }
            }
        } else {
            *arg5 = 0xC;
        }
    }
    dl = func_global_asm_805FD030(dl);
    var_s0 = 0;
    //@recomp: Set scissor x bounds to be the edges of the screen
    gDPSetScissor(dl++, G_SC_NON_INTERLACE,
        character_change_array->unk270[0],
        arg2,
        character_change_array->unk270[2],
        arg2 + 0x1B);
    if (D_global_asm_807FDB1D > 1) {
        dl = alignHUDTopBottom(dl, D_global_asm_807FDB1D, arg2, arg2 + 0x1B);
    }
    for (var_v1 = *arg3; var_v1 >= 0x64; var_v1 -= 0x64) {
        var_s0++;
    }
    if (var_v1 == 0x63) {
        var_s0++;
    }
    sp70[0] = (var_v1 / 10) + 0x30;
    sp70[1] = 0;
    sp6C[0] = (var_v1 % 10) + 0x30;
    sp6C[1] = 0;
    sp68[0] = ((var_v1 + sp5E) / 10) + 0x30;
    sp68[1] = 0;
    sp64[0] = ((var_v1 + sp5E) % 10) + 0x30;
    sp64[1] = 0;
    sp74 = func_global_asm_80612D1C((((*arg5 / 12.0) * MATH_HALF_PI_D) + MATH_HALF_PI_D)) * 96.0;
    if (arg4 == *arg3) {
        dl = printStyledText(dl, 3, arg1 * 4, arg2 * 4, (u8*)&sp70, 1U);
        dl = printStyledText(dl, 3, (s16) ((arg1 * 4) + 0x50), (s16) arg2 * 4, (u8*)&sp6C, 1U);
    } else if (sp70[0] != sp68[0]) {
        temp_f6 = ((arg2 * 4) - 0x60) + sp74;
        temp_f18 = ((arg2 * 4) + 4) + sp74;
        dl = printStyledText(dl, 3, arg1 * 4, temp_f6, (u8*)&sp68, 1U);
        dl = printStyledText(dl, 3, arg1 * 4, temp_f18, (u8*)&sp70, 1U);
        dl = printStyledText(dl, 3, (arg1 * 4) + 0x50, temp_f6, (u8*)&sp64, 1U);
        dl = printStyledText(dl, 3, (arg1 * 4) + 0x50, temp_f18, (u8*)&sp6C, 1U);
    } else {
        dl = printStyledText(dl, 3, arg1 * 4, arg2 * 4, (u8*)&sp70, 1U);
        dl = printStyledText(dl, 3, (arg1 * 4) + 0x50, ((arg2 * 4) - 0x60) + sp74, (u8*)&sp64, 1U);
        dl = printStyledText(dl, 3, (arg1 * 4) + 0x50, ((arg2 * 4) + 4) + sp74, (u8*)&sp6C, 1U);
    }
    if (D_global_asm_807FDB1D > 1) {
        dl = popHUD(dl, D_global_asm_807FDB1D);
    }
    var_v1_2 = arg1 - 0x14;
    if ((*arg3 + sp5E) >= 0x64) {
        if (var_v1_2 < 0) {
            var_v1_2 = 0;
        }
        //@recomp: Set scissor x bounds to be the edges of the screen
        gDPSetScissor(dl++, G_SC_NON_INTERLACE,
            character_change_array->unk270[0],
            arg2,
            character_change_array->unk270[2],
            arg2 + 0x1B
        );
        if (D_global_asm_807FDB1D > 1) {
            dl = alignHUDTopBottom(dl, D_global_asm_807FDB1D, arg2, arg2 + 0x1B);
        }
        _sprintf(sp60, "%d", var_s0);
        if ((*arg3 >= 0x64) && (*arg3 != 0xC7)) {
            dl = printStyledText(dl, 3, ((arg1 * 4) - 0x50), (arg2 * 4), (u8*)&sp60, 1U);
        } else if ((*arg3 == 0x63) || (*arg3 == 0xC7)) {
            temp_s0 = (arg1 * 4) - 0x50;
            dl = printStyledText(dl, 3, temp_s0, ((arg2 * 4) - 0x60) + sp74, (u8*)&sp60, 1U);
            if (*arg3 == 0xC7) {
                dl = printStyledText(dl, 3, temp_s0, ((arg2 * 4) + 4) + sp74, (u8*)"1", 1U);
            }
        }
        if (D_global_asm_807FDB1D > 1) {
            dl = popHUD(dl, D_global_asm_807FDB1D);
        }
    }
    gDPPipeSync(dl++);
    gDPSetScissor(dl++, G_SC_NON_INTERLACE,
        character_change_array->unk270[0],
        character_change_array->unk270[1],
        character_change_array->unk270[2],
        character_change_array->unk270[3]
    );
    return dl;
}

//@recomp: Render the "GET" HUD (various minigames)
RECOMP_PATCH Gfx *func_bonus_80024000(Gfx *dl, Actor *arg1) {
    A178_80024000 *a178;
    a178 = arg1->AAD_as_array[1];
    if (func_global_asm_805FCA64()) {
        gSPDisplayList(dl++, &D_1000118);
        dl = func_global_asm_8070068C(dl);
        gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
        gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        // Header
        dl = alignHUD(dl, ALIGN_LEFT);
        setSpriteAlignment(ALIGN_LEFT);
        dl = func_global_asm_806FE078(dl, a178->unk9, 8, 30.0f, 36.0f, 0.0f, 1.5f);
        setSpriteAlignment(0);
        dl = popHUD(dl, ALIGN_LEFT);
        // Counter
        setSpriteAlignment(ALIGN_LEFT);
        dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &a178->unk2, a178->unk4, &a178->unk8);
        setSpriteAlignment(0);
    }
    return dl;
}

//@recomp: Render the "GET" HUD (Batty BB)
RECOMP_PATCH Gfx *func_bonus_800252A0(Gfx *dl, Actor *arg1) {
    AAD_bonus_800252A0 *aaD;
    aaD = arg1->AAD_as_array[0];
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xC8, 0xC8, 0xC8, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gSPDisplayList(dl++, &D_1000118);
    gSPMatrix(dl++, &D_2000080, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    // Header
    dl = alignHUD(dl, ALIGN_LEFT);
    setSpriteAlignment(ALIGN_LEFT);
    dl = func_global_asm_806FE078(dl, aaD->unk19, 8, 30.0f, 36.0f, 0.0f, 1.5f);
    setSpriteAlignment(0);
    dl = popHUD(dl, ALIGN_LEFT);
    // Counter
    setSpriteAlignment(ALIGN_LEFT);
    dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &aaD->unk14, aaD->unk16, &aaD->unk18);
    setSpriteAlignment(0);
    return dl;
}

//@recomp: Kremling Kosh Counter
RECOMP_PATCH Gfx *func_bonus_80026940(Gfx *dl, Actor *KoshController) {
    s32 pad7C;
    KremlingKoshInit *init;
    s32 pad74;
    s32 pad70;
    s32 pad68;
    s32 pad68_0;
    u8 *text_str;
    s32 pad[0x6];
    s32 x;
    KremlingKoshAAD *aad;
    s8 *sp64;
    s32 style_height_0;
    s32 style_height_1;
    s32 x_0;
    s32 pad30;
    s32 pad2C;
    

    aad = KoshController->AAD_as_array[0];
    init = KoshController->AAD_as_array[1];
    if ((KoshController->control_state == 0) && (aad->unk26 != 0)) {
        dl = func_bonus_80026690(dl, KoshController);
    }
    gSPDisplayList(dl++, &D_1000118);
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xC8, 0xC8, 0xC8, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIDECALA_PRIM, G_CC_MODULATEIDECALA_PRIM);
    gDPSetRenderMode(dl++, G_RM_TEX_EDGE, G_RM_TEX_EDGE2);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    if (KoshController->control_state != 1) {
        // Header
        dl = alignHUD(dl, ALIGN_LEFT);
        setSpriteAlignment(ALIGN_LEFT);
        dl = func_global_asm_806FE078(dl, init->unk25, 8, 30.0f, 36.0f, 0.0f, 1.5f);
        setSpriteAlignment(0);
        dl = popHUD(dl, ALIGN_LEFT);
        // Counter
        setSpriteAlignment(ALIGN_LEFT);
        dl = func_global_asm_8068DC54(
            dl,
            0x26,
            0x32,
            &init->hit_requirement,
            init->hit_requirement_hud,
            &init->unk24);
        setSpriteAlignment(0);
    }
    if (aad->unk25 != 0) {
        x = D_global_asm_80744490 >> 1;
        text_str = getTextString(0x1AU, 6, 1);
        gDPPipeSync(dl++);
        gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
        gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, aad->unk25);
        gDPSetCombineLERP(dl++, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0);
        x -= (getCenterOfString(1, text_str) >> 1);
        style_height_0 = func_global_asm_806FD894(1);
        dl = printStyledText(
            dl, 1,
            x * 4,
            ((D_global_asm_80744494 - style_height_0) * 2),
            text_str,
            1U);
        aad->unk25 -= MIN(aad->unk25, 8);
    }
    if (aad->unk24 != 0) {
        x_0 = D_global_asm_80744490 >> 1;
        text_str = getTextString(0x1AU, 8, 1);
        gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
        gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, aad->unk24);
        gDPSetCombineLERP(dl++, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0, 0, 0, 0, TEXEL0, TEXEL0, 0, PRIMITIVE, 0);
        x_0 -= getCenterOfString(1, text_str) >> 1;
        dl = printStyledText(
            dl,
            1,
            x_0 * 4,
            ((func_global_asm_806FD894(1) + D_global_asm_80744494) * 2),
            text_str,
            1U);
        aad->unk24 -= MIN(aad->unk24, 8);
    }
    return dl;
}

//@recomp: Krazy KK/PPPanic/BBBash counter code
RECOMP_PATCH Gfx* func_bonus_80029B9C(Gfx* dl, Actor* arg1) {
    s32 pad;
    KrazyKKAAD178* aad178_copy;
    KrazyKKAAD178* aad178;
    KrazyKKAAD* aad;

    aad178_copy = arg1->AAD_as_array[1];
    aad178 = arg1->AAD_as_array[1];
    aad = arg1->AAD_as_array[0];
    if ((arg1->unk58 != ACTOR_FLYSWATTER) && (arg1->control_state == 0) && (aad->unk26)) {
        dl = func_bonus_80026690(dl, arg1);
    }
    gSPDisplayList(dl++, &D_1000118);
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xC8, 0xC8, 0xC8, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIDECALA_PRIM, G_CC_MODULATEIDECALA_PRIM);
    gDPSetRenderMode(dl++, G_RM_TEX_EDGE, G_RM_TEX_EDGE2);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    switch (arg1->unk58) {
        case ACTOR_BARRELGUN_KRAZYKONGKLAMOUR:
            if (arg1->control_state != 3) {
                // Header
                dl = alignHUD(dl, ALIGN_LEFT);
                setSpriteAlignment(ALIGN_LEFT);
                dl = func_global_asm_806FE078(dl, aad178_copy->unk11, 8, 30.0f, 36.0f, 0.0f, 1.5f);
                setSpriteAlignment(0);
                dl = popHUD(dl, ALIGN_LEFT);
                // Counter
                setSpriteAlignment(ALIGN_LEFT);
                dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &aad178_copy->unk14, aad178_copy->unk16, &aad178_copy->unk12);
                setSpriteAlignment(0);
            }
            break;
        case ACTOR_BARRELGUN_PERILPATHPANIC:
            if (arg1->control_state != 3) {
                // Header
                dl = alignHUD(dl, ALIGN_LEFT);
                setSpriteAlignment(ALIGN_LEFT);
                dl = func_global_asm_806FE078(dl, aad178->unk3, 8, 30.0f, 36.0f, 0.0f, 1.5f);
                setSpriteAlignment(0);
                dl = popHUD(dl, ALIGN_LEFT);
                // Counter
                setSpriteAlignment(ALIGN_LEFT);
                dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &aad178->unk8, aad178->unkA, &aad178->unk6);
                setSpriteAlignment(0);
                break;
            }
            break;
        case ACTOR_FLYSWATTER:
            switch (arg1->control_state) {
                case 7:
                    break;
                case 0:
                case 1:
                case 2:
                    // Header
                    dl = alignHUD(dl, ALIGN_LEFT);
                    setSpriteAlignment(ALIGN_LEFT);
                    dl = func_global_asm_806FE078(dl, aad->unk25, 8, 30.0f, 36.0f, 0.0f, 1.5f);
                    setSpriteAlignment(0);
                    dl = popHUD(dl, ALIGN_LEFT);
                    // Counter
                    setSpriteAlignment(ALIGN_LEFT);
                    dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &aad->unk28, aad->unk2A, &aad->unk26);
                    setSpriteAlignment(0);
                    break;
            }
        default:
            break;
        }
    return dl;
}

//@recomp: Searchlight Seek counter
RECOMP_PATCH Gfx *func_bonus_8002CC08(Gfx *dl, Actor *arg1) {
    AAD_8002CC08 *aaD;
    f32 sp80;
    f32 sp7C;
    f32 temp_f20;
    s16 temp_f18;
    s16 temp_f16;

    aaD = arg1->AAD_as_array[0];
    func_global_asm_80626F8C(arg1->x_position, arg1->y_position, arg1->z_position, &sp80, &sp7C, 0, 1.0f, cc_player_index);
    temp_f18 = (f32)(sp80 * 4.0);
    temp_f16 = (f32)(sp7C * 4.0);
    gDPPipeSync(dl++);
    gDPSetCombineMode(dl++, G_CC_DECALRGBA, G_CC_DECALRGBA);
    gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gSPDisplayList(dl++, &D_1000118);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    if ((arg1->control_state == 0) || (arg1->control_state == 1)) {
        temp_f20 = D_bonus_8002DEB4;
        dl = displayImage(dl, (((object_timer >> 1) % 12) + 0x83), 0, 2, 0x20, 0x10, (temp_f18 - 0x34), (temp_f16 - 0x34), temp_f20, temp_f20, 0xE1, 0.0f);
        dl = displayImage(dl, (((object_timer >> 1) % 12) + 0x83), 0, 2, 0x20, 0x10, (temp_f18 + 0x34), (temp_f16 - 0x34), temp_f20, temp_f20, 0x13B, 0.0f);
        dl = displayImage(dl, (((object_timer >> 1) % 12) + 0x83), 0, 2, 0x20, 0x10, (temp_f18 + 0x34), (temp_f16 + 0x34), temp_f20, temp_f20, 0x2D, 0.0f);
        dl = displayImage(dl, (((object_timer >> 1) % 12) + 0x83), 0, 2, 0x20, 0x10, (temp_f18 - 0x34), (temp_f16 + 0x34), temp_f20, temp_f20, 0x87, 0.0f);
    }
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    switch (arg1->control_state) {
        case 7:
            break;
        case 0:
        case 1:
            // Header
            dl = alignHUD(dl, ALIGN_LEFT);
            setSpriteAlignment(ALIGN_LEFT);
            dl = func_global_asm_806FE078(dl, aaD->unk23, 8, 30.0f, 36.0f, 0.0f, 1.5f);
            setSpriteAlignment(0);
            dl = popHUD(dl, ALIGN_LEFT);
            // Counter
            setSpriteAlignment(ALIGN_LEFT);
            dl = func_global_asm_8068DC54(dl, 0x26, 0x32, &aaD->unk26, aaD->unk28, &aaD->unk24);
            setSpriteAlignment(0);
            break;
    }
    return dl;
}

//@recomp: Rambi/Enguarde Arena counter
RECOMP_PATCH Gfx *func_bonus_8002D010(Gfx *dl, Actor *arg1) {
    s16 pad;
    s16 i;
    s16 y;
    AAD_8002D010 *aaD;
    u8 sp70[17];

    aaD = arg1->AAD_as_array[0];

    gSPDisplayList(dl++, &D_1000118);
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xC8, 0xC8, 0xC8, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIDECALA_PRIM, G_CC_MODULATEIDECALA_PRIM);
    gDPSetRenderMode(dl++, G_RM_TEX_EDGE, G_RM_TEX_EDGE2);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);

    // Header
    dl = alignHUD(dl, ALIGN_LEFT);
    setSpriteAlignment(ALIGN_LEFT);
    dl = func_global_asm_806FE078(dl, aaD->unk3, 8, 30.0f, 36.0f, 0.0f, 1.0f);
    setSpriteAlignment(0);
    dl = popHUD(dl, ALIGN_LEFT);
    // Counter
    setSpriteAlignment(ALIGN_LEFT);
    dl = func_global_asm_8068DC54(dl, 0x26, 0x2D, &aaD->unk8, aaD->unkA, &aaD->unk6);
    setSpriteAlignment(0);

    if (aaD->unk6 > 0) {
        aaD->unk6 -= 2;
    }
    if (current_map != MAP_ENGUARDE_ARENA) {
        if ((current_map == MAP_RAMBI_ARENA) && (arg1->control_state == 2)) {
            y = 480 - (u16)(D_bonus_8002D92C * 48);
            for (i = -1; i < D_bonus_8002D92C; i++) {
                if (i >= 0) {
                    _sprintf(sp70, "HIT %d", D_bonus_8002DEF0[i]);
                } else if (D_bonus_8002D92C >= 2) {
                    _sprintf(sp70, "COMBO x2");
                } else {
                    sp70[0] = '\0';
                }
                dl = printStyledText(dl, 6, 640 - (getCenterOfString(6, sp70) * 2), y, sp70, 1);
                y += 48;
            }
        }
    } else {
        if (aaD->unkC != 0) {
            aaD->unkC--;
            if ((aaD->unkC & 0x1F) < 0x14) {
                dl = func_global_asm_806FE078(dl, aaD->unkD, 8, 100.0f, 100.0f, 0.0f, 1.0f);
            }
        }
    }
    return dl;
}

// @recomp: Display K Rool Round
RECOMP_PATCH Gfx *func_boss_800286B8(Gfx *dl, Actor *arg1) {
    u8 sp3C[13];

    gSPDisplayList(dl++, &D_1000118);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
    _sprintf(sp3C, "ROUND %d", D_global_asm_80750AD4);
    dl = alignHUD(dl, ALIGN_LEFT);
    dl = printText(dl, 50 * 4, (character_change_array->unk270[3] - 15) * 4, 0.6f, sp3C);
    dl = popHUD(dl, ALIGN_LEFT);
    return dl;
}

extern u8 cc_number_of_players;
extern Gfx *func_global_asm_806FEDB0(Gfx *dl, u8 arg1);
extern u16 func_global_asm_806F8AD4(u8 arg0, u8 playerIndex);
extern s32 func_global_asm_80690F30(u16, s32*, Actor *, u8, u8, u8, s32*, s32*, s32*);

// @recomp: Sniper Scope
RECOMP_PATCH Gfx *func_global_asm_806FF75C(Gfx* dl, Actor *arg1) {
    u8 temp_a2;
    s32 sp70;
    s32 var_v0;
    s32 sp68;
    s32 sp64;
    s32 sp60;
    s32 width, height, pillar;

    var_v0 = 2;

    temp_a2 = arg1->PaaD->unk1A4;
    if (cc_number_of_players >= 2) {
        var_v0 = 3;
    }
    dl = func_global_asm_806FEDB0(dl, temp_a2);
    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);
    gDPSetScissor(dl++, G_SC_NON_INTERLACE, 0, 0, D_global_asm_80744490, D_global_asm_80744494);
    recomp_get_ui_bounds(&width, &height);
    pillar = (width - 320) >> 1;
    // Inner
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x100, 0x40, 3.0f, 2.0f, 0, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x40, 0x40, 2.0f, 3.0f, 0x5A, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x100, 0xB0, 2.0f, 3.0f, 0x10E, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x40, 0xB0, 3.0f, 2.0f, 0xB4, 0.0f);
    // Outer
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x60 - pillar, 0x60, 3.0f, 3.0f, 0, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0xE0 + pillar, 0x60, 3.0f, 3.0f, 0x5A, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0xE0 + pillar, 0x90, 3.0f, 3.0f, 0xB4, 0.0f);
    dl = displayImage(dl, 0x3AU, 3, 1, 0x40, 0x40, 0x60 - pillar, 0x90, 3.0f, 3.0f, 0x10E, 0.0f);
    if ((func_global_asm_806F8AD4(3U, temp_a2)) && (func_global_asm_80690F30(var_v0, &sp70, arg1, 1, 0, 0, &sp68, &sp64, &sp60))) {
        gDPSetPrimColor(dl++, 0, 0, 0x00, 0xC8, 0x00, 0xFF);
    } else {
        gDPSetPrimColor(dl++, 0, 0, 0xC8, 0x00, 0x00, 0xFF);
    }
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    return displayImage(dl, 0x38U, 3, 1, 0x40, 0x40, 0xA0, 0x78, 0.5f, 0.5f, 0x2D, 0.0f);
}

typedef struct Struct8002CBEC_AAD_20_0_4 {
    u8 pad0[0x27];
    u8 unk27;
    u8 pad28[0x2C - 0x28];
    Actor *unk2C;
} Struct8002CBEC_AAD_20_0_4;
typedef struct Struct8002CBEC_AAD_20_0 {
    Actor *unk0;
    Struct8002CBEC_AAD_20_0_4 *unk4;
} Struct8002CBEC_AAD_20_0;
typedef struct Struct8002CBEC_AAD_20 {
    Struct8002CBEC_AAD_20_0 unk0[2];
} Struct8002CBEC_AAD_20;
typedef struct Struct8002CBEC_AAD {
    u8 unk0;
    u8 pad1[0x14 - 0x1];
    s16 unk14;
    s16 unk16;
    s16 unk18;
    s16 unk1A;
    u8 pad1C[2];
    u8 unk1E;
    u8 unk1F;
    Struct8002CBEC_AAD_20 *unk20;
} Struct8002CBEC_AAD;

typedef struct {
    f32 unk0;
    f32 unk4;
    f32 unk8;
    f32 unkC;
    f32 unk10;
} AAD_race_8002BDDC;

// @recomp: Draw placement of dots in Tiny Car Race
RECOMP_PATCH Gfx *func_race_8002BDDC(Gfx *dl, Actor *arg1, f32 arg2, f32 arg3, u8 arg4, u8 arg5, u8 arg6) {
    f32 x, y;
    AAD_race_8002BDDC *aaD;

    aaD = arg1->additional_actor_data;
    x = aaD->unkC - arg2;
    y = aaD->unk10 - arg3;
    x *= aaD->unk4;
    y *= aaD->unk8;
    x = ((x * 0.5f) + 50.0f);
    x *= 4.0f;
    y = ((y * 0.5f) + 60.0f);
    y *= 4.0f;
    gDPSetPrimColor(dl++, 0, 0, arg4, arg5, arg6, 0xC8);
    return displayImage_simple(dl, (x / 4.0f) - 2, (y / 4.0f) - 2, 16, 16, 0x4A, G_IM_FMT_IA, 1, 0.25f, 0.25f, 0, 0);
}

extern Gfx *func_race_8002BEE8(Gfx *dl, Actor *arg1);

// @recomp: Render Tiny Car Race Map
RECOMP_PATCH Gfx* func_race_8002CBEC(Gfx* dl, Actor* arg1) {
    s32 var_s3;
    s32 var_v0;
    s32 var_v1;
    Struct8002CBEC_AAD_20_0_4* temp_s0;
    Struct8002CBEC_AAD* temp_s5;
    Struct8002CBEC_AAD_20* temp_s6;
    Actor* temp_t0;

    temp_s5 = arg1->AAD_as_array[0];
    if (temp_s5->unk0 & 1) {
        temp_s6 = temp_s5->unk20;
        gDPPipeSync(dl++);
        gSPTexture(dl++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_OFF);
        gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
        dl = func_global_asm_805FD030(dl);
        dl = alignHUD(dl, ALIGN_LEFT);
        gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x3C, 0xA0);
        gDPSetCycleType(dl++, G_CYC_1CYCLE);
        gDPSetCombineMode(dl++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
        gDPFillRectangle(dl++, 18, 28, 82, 92);
        gDPPipeSync(dl++);
        gDPSetPrimColor(dl++, 0, 0, 0x80, 0x00, 0xFF, 0x64);
        gDPFillRectangle(dl++, 16, 26, 84, 28);
        gDPFillRectangle(dl++, 16, 92, 84, 94);
        gDPFillRectangle(dl++, 16, 28, 18, 92);
        gDPFillRectangle(dl++, 82, 28, 84, 92);
        gDPPipeSync(dl++);
        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xB4);
        gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
        gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
        gSPTexture(dl++, 0x8000, 0x8000, 0, G_TX_RENDERTILE, G_ON);
        dl = displayImage_simple(dl, (136 >> 2) - 16, (304 >> 2) - 16, 64, 64, temp_s5->unk14, G_IM_FMT_IA, 1, 0.5f, 0.5f, 0, 0);
        dl = displayImage_simple(dl, (264 >> 2) - 16, (304 >> 2) - 16, 64, 64, temp_s5->unk16, G_IM_FMT_IA, 1, 0.5f, 0.5f, 0, 0);
        dl = displayImage_simple(dl, (136 >> 2) - 16, (176 >> 2) - 16, 64, 64, temp_s5->unk18, G_IM_FMT_IA, 1, 0.5f, 0.5f, 0, 0);
        dl = displayImage_simple(dl, (264 >> 2) - 16, (176 >> 2) - 16, 64, 64, temp_s5->unk1A, G_IM_FMT_IA, 1, 0.5f, 0.5f, 0, 0);
        for (var_s3 = 0; var_s3 < temp_s5->unk1E; var_s3++) {
            temp_t0 = temp_s6->unk0[var_s3].unk0;
            if (temp_t0 == NULL) {
                continue;
            }
            temp_s0 = temp_s6->unk0[var_s3].unk4;
            if (temp_s0->unk27 == 0) {
                var_v0 = 0x80;
                var_v1 = 0x80;
            } else if (temp_s0->unk27 == 1) {
                var_v0 = 0xFF;
                var_v1 = 0;
            } else {
                continue;
            }

            dl = func_race_8002BDDC(dl, arg1, temp_t0->x_position, temp_t0->z_position, var_v0, 0, var_v1);
            if (temp_s0->unk2C != NULL) {
                dl = func_race_8002BDDC(dl, arg1, temp_s0->unk2C->x_position, temp_s0->unk2C->z_position, 0xFF, 0xC8, 0);
            }
        }
        dl = popHUD(dl, ALIGN_LEFT);
    }
    return func_race_8002BEE8(dl, arg1);
}

extern s32 D_race_8002FCC0[];
typedef struct Struct8002C67C_48 {
    u8 pad0[0x4];
    s16 unk4;
    u8 pad6[0xA - 0x6];
    s16 unkA;
} Struct8002C67C_48;
typedef struct Struct8002C67C_AAD {
    u8 unk0;
    u8 pad1[0x1E - 0x1];
    u8 unk1E;
    u8 pad1F[0x24 - 0x1F];
    u8 unk24;
} Struct8002C67C_AAD;
typedef struct Struct8002C67C {
    u8 pad0[0x2A];
    u8 unk2A;
    u8 pad2B[0x30 - 0x2B];
    Actor *unk30;
    u8 unk34;
    u8 pad35;
    u8 unk36;
    u8 unk37;
    u8 pad38[0x45 - 0x38];
    u8 unk45;
    u8 unk46;
    u8 unk47;
    Struct8002C67C_48 *unk48;
    u8 pad4C[0x50 - 0x4C];
    Mtx unk50[2];
} Struct8002C67C;

// @recomp: Draw Missles
RECOMP_PATCH Gfx *func_race_8002C14C(Gfx *dl, Struct8002C67C *arg1) {
    // Draw Missiles (Factory Car Race)
    s16 temp_s4;
    s32 base_x;
    s32 y;
    s32 i;

    base_x = arg1->unk48->unk4 + 8;
    y = arg1->unk48->unkA - 38;

    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xC8, 0x00, 0xB4);
    dl = alignHUD(dl, ALIGN_LEFT);
    for (i = 0; i < arg1->unk2A; i++) {
        dl = displayImage_simple(dl,
            (base_x) + (i * 8),
            y,
            16, 16,
            0x4A, G_IM_FMT_IA, 1,
            0.5f, 0.5f, 0, 0
        );
    }
    dl = popHUD(dl, ALIGN_LEFT);
    if (arg1->unk2A) {
        gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    }
    return dl;
}

// @recomp: Race position UI
RECOMP_PATCH Gfx* func_race_8002C76C(Gfx* dl, Struct8002C67C* arg1) {
    Struct8002C67C_AAD* temp_t1;
    s32 pad;
    s32 pad2;
    u8* sp68;
    u8 var_t0;
    u8 var_v0;
    s32 sp60;
    s32 sp5C;
    u8 str[0x40];

    var_t0 = arg1->unk37;
    temp_t1 = arg1->unk30->AAD_as_array[0];
    sp60 = arg1->unk48->unk4 + 8;
    sp5C = arg1->unk48->unkA - 0x10;
    gDPPipeSync(dl++);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);

    if (temp_t1->unk0 & 4) {
        if (var_t0 < temp_t1->unk24) {
            // @recomp: The below line is in the match for this function, but causes a compilation failure
            // var_t0 &= var_t0; // ????
        } else {
            var_t0 = temp_t1->unk24;
        }
        var_t0 = MAX(var_t0, 1);
        // do while(0) required here as we need the scoped sp50/4C/48 
        do {
            u8 *sp50 = getTextString(0x26U, 0xB, 1);
            u8 *sp4C = getTextString(0x26U, 0xC, 1);
            _sprintf(str, "%s %d %s %d", sp50, var_t0, sp4C, temp_t1->unk24);
            dl = alignHUD(dl, ALIGN_LEFT);
            dl = printStyledText(dl, 1, 2.0f * (sp60 * 4), 2.0f * (sp5C * 4), str, 4U);
            dl = popHUD(dl, ALIGN_LEFT);
            gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
            gSPMatrix(dl++, &arg1->unk50[D_global_asm_807444FC], G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
            sp5C -= (0.5f * func_global_asm_806FD894(1));
        } while (0);
    }
    if (temp_t1->unk0 & 2) {
        var_v0 = arg1->unk36;
        if (temp_t1->unk1E == (var_v0 + 1)) {
            var_v0 = 3;
        }
        if (arg1->unk45) {
            var_v0 = 4;
        }
        dl = alignHUD(dl, ALIGN_LEFT);
        dl = printStyledText(dl, 1, 2.0f * (sp60 * 4), 2.0f * (sp5C * 4), getTextString(0x26U, D_race_8002FCC0[var_v0], 1), 4U);
        dl = popHUD(dl, ALIGN_LEFT);
    }
    if ((arg1->unk34 > 2) && (arg1->unk34 < 5)) {
        dl = func_global_asm_806FE078(dl, arg1->unk46, 2, 160.0f, 100.0f, 0.0f, 1.5f);
    }
    return dl;
}

// @recomp: Race missed gates UI
RECOMP_PATCH Gfx *func_race_8002C2E8(Gfx *dl, RaceAdditionalActorData *arg1) {
    f32 temp_f20;
    f32 base_x;
    f32 temp_f24;
    f32 w;
    u32 temp_v0;
    f32 temp_f0; // 70
    f32 a;
    f32 c;
    s32 i;
    u8 *temp_v0_2;
    Struct8002C67C_48 *temp_s0;
    f32 temp;

    temp_s0 = (Struct8002C67C_48*)arg1->unk48;
    temp_v0 = func_global_asm_806FD894(1);
    temp_f0 = temp_v0 * 0.5f;
    temp_f20 = temp_s0->unk4 + 8;
    temp_f24 = (temp_s0->unkA - 0x10);
    temp_f24 -= (2 * temp_f0);

    dl = alignHUD(dl, ALIGN_LEFT);
    temp_v0_2 = getTextString(0x26U, 0xA, 1);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
    dl = printStyledText(dl, 1, (2.0f * (temp_f20 * 4.0f)), (2.0f * (temp_f24 * 4.0f)), temp_v0_2, 4U);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, &arg1->unk50[D_global_asm_807444FC], G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
    c = getCenterOfString(1, temp_v0_2);
    temp_f20 += (0.5f * c);
    base_x = temp_f20 + 1.0;
    temp = temp_f24 + (0.4 * temp_f0) - 6;
    a = 1.5f;
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0x00, 0xFF);
    for (i = 0; i < 5; i++) {
        w = base_x + (i * 12);
        dl = displayImage_simple(dl,
            w, temp,
            64, 64,
            0x4B, G_IM_FMT_IA, 1,
            0.1875f, 0.1875f,
            0, 0
        );
    }
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0x00, 0x00, 0xFF);
    for (i = 0; i < 5 - arg1->unk44; i++) {
        w = base_x + (i * 12);
        dl = displayImage_simple(dl,
            w, temp,
            64, 64,
            0x45, G_IM_FMT_IA, 1,
            0.1875f, 0.1875f,
            0, 0
        );
    }
    dl = popHUD(dl, ALIGN_LEFT);
    gSPMatrix(dl++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    return dl;
}

// @recomp: Batty BB
RECOMP_PATCH void func_bonus_8002570C(void) {
    PlayerAdditionalActorData *sp4C;
    void *temp_a0;
    u8 i;
    s32 t;
    u32 u;
    HandleAAD *aaD;
    u8 div;

    sp4C = gPlayerPointer->additional_actor_data;
    aaD = gCurrentActorPointer->additional_actor_data;
    if (ACTOR_UNINITIALIZED(gCurrentActorPointer)) {
        gCurrentActorPointer->x_position = 52.0f;
        gCurrentActorPointer->z_position = 18.0f;
        aaD->unk19 = func_global_asm_806FDB8C(1, (u8*)"HIT", 8, 0.0f, 0.0f, 0.0f);
        func_global_asm_806FDAB8(aaD->unk19, 0.0f);
        aaD->unk16 = 3;
        aaD->unk14 = 3;
        aaD->reels[0] = func_bonus_800253E4(0x90, -0x15, 1, 0x12);
        aaD->reels[1] = func_bonus_800253E4(0x91, -7, 1, 0x12);
        aaD->reels[2] = func_bonus_800253E4(0x92, 7, 1, 0x12);
        aaD->reels[3] = func_bonus_800253E4(0x93, 0x15, 1, 0x12);
        setAction(0x49, NULL, 0U);
        func_global_asm_8061C6A8(sp4C->unk104, gPlayerPointer, 6, 0, 0xAA, 0, 0, 0, 0, 0, 1.0f);
        playCutscene(NULL, 1, 1);
        switch (current_map) {
            case MAP_BATTY_BARREL_BANDIT_EASY:
                aaD->unk1C = 0x2DU;
                aaD->unk1E = 0x20U;
                aaD->unk1D = 0x20U;
                break;
            case MAP_BATTY_BARREL_BANDIT_EASY_2:
                aaD->unk1C = 0x2DU;
                aaD->unk1E = 0x34U;
                aaD->unk1D = 0x20U;
                break;
            case MAP_BATTY_BARREL_BANDIT_NORMAL:
                aaD->unk1C = 0x28U;
                aaD->unk1E = 0x34U;
                aaD->unk1D = 0x2AU;
                break;
            case MAP_BATTY_BARREL_BANDIT_HARD:
                aaD->unk1C = 0x23U;
                aaD->unk1E = 0x40U;
                aaD->unk1D = 0x37U;
            default:
                break;
        }
    }
    if ((aaD->unk1A != 0) && (gCurrentActorPointer->unk11C->control_state == 5)) {
        gCurrentActorPointer->control_state = 1;
        gCurrentActorPointer->control_state_progress = 0;
    }
    switch (gCurrentActorPointer->control_state) {
        case 0:
            switch (gCurrentActorPointer->control_state_progress) {
                case 0:
                    if (is_cutscene_active != 1) {
                        loadText(gCurrentActorPointer, 0U, 3U);
                        gCurrentActorPointer->control_state_progress += 1;
                    }
                    break;
                case 1:
                    if (!(gCurrentActorPointer->object_properties_bitfield & 0x02000000)) {
                        gCurrentActorPointer->control_state = 3;
                        gCurrentActorPointer->control_state_progress = 0;
                        setSpriteAlignment(ALIGN_LEFT);
                        func_global_asm_80714998(2U);
                        func_global_asm_807149FC(-1);
                        aaD->unk20 = drawSpriteAtPosition(&D_global_asm_80720CF0, 1.0f, 40.0f, 200.0f, 5.0f);
                        break;
                    }
                    break;
            }
            break;
        case 3:
            switch (gCurrentActorPointer->control_state_progress) {
                case 0:
                    func_global_asm_806A2A10(0xDC, 0x2A, aaD->unk1C);
                    gCurrentActorPointer->control_state_progress = 1;
                case 1:
                    if (aaD->reels[3]->control_state == 0) {
                        gCurrentActorPointer->control_state = 2;
                    }
                    break;
            }
            break;
        case 4:
            switch (gCurrentActorPointer->control_state_progress) {
                case 0:
                    aaD->unk10 = 0x400;
                    aaD->unk12 = 0x40;
                    gCurrentActorPointer->control_state_progress += 1;
                    playSoundAtActorPosition(gCurrentActorPointer, 0x179, 0xFFU, 0x7F, 1U);
                    if (aaD->unk1A == 0) {
                        aaD->unk1A = 1U;
                        func_global_asm_806A2B08(gCurrentActorPointer->unk11C);
                        playSong(MUSIC_8_BONUS_MINIGAMES, 1.0f);
                    }
                    break;
                case 1:
                    gCurrentActorPointer->z_rotation = (func_global_asm_80612794(aaD->unk10) * -1024.0f) + 1024.0f;
                    aaD->unk10 += aaD->unk12;
                    if (aaD->unk10 >= 0x800) {
                        aaD->unk12 = -0x40;
                        div = 2;
                        func_bonus_800256C4(aaD,
                            (u32) (aaD->unk1E +
                            ((aaD->unk1D - aaD->unk1E) *
                            ((aaD->unk16 - 1) / (f32) div))));
                        gCurrentActorPointer->unk6E[0] = playSound(0x24D, 0x7FFFU, 64.0f, 1.0f, 0, 0);
                        func_global_asm_8061C464(sp4C->unk104, gCurrentPlayer, 4, 0, 0x78, 0, 0, 0, 0, 0, 0.09f);
                    } else if (aaD->unk10 < 0x400) {
                        gCurrentActorPointer->control_state = 5;
                        gCurrentActorPointer->control_state_progress = 0;
                    }
                    break;
            }
            break;
        case 5:
            if (gCurrentActorPointer->unk168 == 4) {
                gCurrentActorPointer->control_state = 7;
                gCurrentActorPointer->control_state_progress = 0;
                break;
            }
            if (gCurrentActorPointer->control_state_progress != 0) {
                func_bonus_800254B0(
                    aaD->reels[gCurrentActorPointer->unk168]->x_position, 
                    aaD->reels[gCurrentActorPointer->unk168]->y_position, 
                    aaD->reels[gCurrentActorPointer->unk168]->z_position + 20.0f, 0xF);
                aaD->reels[gCurrentActorPointer->unk168]->control_state++;
                gCurrentActorPointer->unk168++;
                gCurrentActorPointer->control_state = 6;
                gCurrentActorPointer->control_state_progress = 0;
            }
            break;
        case 7:
            temp_a0 = D_global_asm_807457E4[gCurrentActorPointer->unk6E[0]];
            if (temp_a0) {
                func_global_asm_80737924(temp_a0);
            }
        case 1:
            if (gCurrentActorPointer->unk11C->control_state != 5) {
                if ((func_bonus_80025480(aaD, 0) == 0) && 
                    (func_bonus_80025480(aaD, 0) == func_bonus_80025480(aaD, 1)) &&
                    (func_bonus_80025480(aaD, 1) == func_bonus_80025480(aaD, 2)) &&
                    (func_bonus_80025480(aaD, 2) == func_bonus_80025480(aaD, 3))) {
                    func_global_asm_806FDAB8(aaD->unk19, MATH_PI_F);
                    aaD->unk16--;
                    if (aaD->unk16 == 0) {
                        gPlayerPointer->control_state_progress = 1;
                        func_bonus_800264E0(0U, 0U);
                        gCurrentActorPointer->control_state = 8;
                        aaD->unk10 = 0;
                        aaD->unk1A = 0U;
                        playCutscene(NULL, 0, 0x11);
                    } else {
                        func_global_asm_8069D2AC(0U, 0, 0xB4, (u8*)getTextString(0x1AU, 0xB, 1), 0U, 0x28U, 8U, 8U);
                        func_bonus_8002563C(aaD);
                    }
                } else {
                    func_global_asm_8069D2AC(0U, 0, 0xB4, (u8*)getTextString(0x1AU, 0xC, 1), 0U, 0x28U, 8U, 8U);
                    func_bonus_8002563C(aaD);
                }
            } else {
                gPlayerPointer->control_state_progress = 2U;
                func_bonus_800265C0(0, 1);
                gCurrentActorPointer->control_state = 9;
                aaD->unk10 = 0;
                aaD->unk1A = 0U;
                playCutscene(NULL, 0, 0x11);
            }
            break;
        case 8:
            for (i = 0; i < 4; i++) {
                if (!((s32)((aaD->unk10 - (i * 8)) + 0x18) % 32)) {
                    func_bonus_800254B0(
                        aaD->reels[i]->x_position,
                        aaD->reels[i]->y_position,
                        aaD->reels[i]->z_position + 20.0f, 0xF);
                }
            }
        case 9:
            aaD->unk10++;
            break;
    }
    if ((gCurrentActorPointer->control_state > 0) && (gCurrentActorPointer->control_state < 8)) {
        addActorToTextOverlayRenderArray(func_bonus_800252A0, gCurrentActorPointer, 3U);
    }
    if (gCurrentActorPointer->control_state >= 8) {
        if (aaD->unk20) {
            func_global_asm_80715908(aaD->unk20);
            aaD->unk20 = NULL;
        }
    }
    renderActor(gCurrentActorPointer, 0U);
}

typedef struct Struct80755264 {
    u8 unk0;
    u8 unk1;
    u8 unk2;
    u8 unk3;
    u16 *unk4;
    u8 unk8;
    u8 unk9;
    u8 unkA;
    u8 unkB;
    Vtx *unkC;
    void *unk10;
} Struct80755264;

typedef struct Struct807FD9E0_unk4 {
    s16 unk0;
    u8 pad2[0x8 - 0x2];
    f32 unk8;
    f32 unkC;
    f32 unk10;
    u8 pad14[0x20 - 0x14];
    s16 unk20;
    s16 unk22;
    s16 unk24;
    u8 pad26[2];
    f32 unk28;
    u8 pad2C[0x30 - 0x2C];
    Mtx unk30[2];
    u8 unkB0;
    u8 unkB1;
    u8 unkB2;
    u8 padB3[0xB8 - 0xB3];
} Struct807FD9E0_unk4;

typedef struct Struct807FD9E0 {
    u16 unk0;
    u8 pad2[2];
    Struct807FD9E0_unk4 *unk4;
} Struct807FD9E0;

Gfx* func_global_asm_807105D4(Gfx*, u8);
extern Struct807FD9E0* D_global_asm_807550E0;
extern Struct80755264 D_global_asm_80755264[];
extern f32 D_global_asm_807FD9EC;
extern u8 D_global_asm_807FDA1A;
extern u8 D_global_asm_807FDA1B;
extern u8 D_global_asm_807FDA1C;
extern s16 D_global_asm_807FDA1E;
extern void* D_global_asm_807FDA20;
extern s32 (*D_global_asm_807FDA24)(Struct807FD9E0_unk4*);
extern u8 D_global_asm_807FDA30[];
extern Struct807FD9E0_unk4* D_global_asm_807FDAB0;
extern s16 D_global_asm_807FDAB4;
extern Actor *D_global_asm_807F5D10;
extern PlayerAdditionalActorData *extra_player_info_pointer;
extern Gfx **D_1000020;
void func_global_asm_80612CA0(f32 (*arg0)[4], f32 arg1);

f32 morphWeather(f32 val) {
    s32 width, height;
    s32 pillar_left;
    recomp_get_ui_bounds(&width, &height);
    pillar_left = -((width - 320) >> 1);
    return (val * ((f32)width / 320.0f)) + pillar_left;
}

/* @recomp: Splitscreen - confine the screen-space weather/spray layer to player 1's viewport.
 *
 * Symptom (user, 2026-10-26): when player 1 pans left, waterfall spray and similar effects slide
 * RIGHT on player 2's screen; player 2's camera never affects player 1's.
 *
 * Cause: this layer is ONE full-screen particle pool (D_global_asm_807550E0), queued with
 * addActorToTextOverlayRenderArray(..., 1) and drawn once by func_global_asm_8068C20C(dl, 1)
 * AFTER the per-viewport loop (patches_ui.c, the 8068C20C call following 8062BF24), so it covers
 * every viewport. Its particles live in screen coordinates and are moved every frame by
 * func_global_asm_8070FA58 (code_114270.c:76-106) by the deltas of character_change_array->
 * (= [0]) yaw and eye position, to keep them world-anchored for PLAYER 1; spawn seeds and slant
 * (D_global_asm_807FDA1E) come from [0] as well, and the renderer below reads gPlayerPointer and
 * D_global_asm_807F5D10. Every input is player 1's. The fluid scissor fix in patches_matrix.c is
 * a different mechanism and could not touch this.
 *
 * Fix: the effect is player 1's, so draw it only inside player 1's viewport. Per-player weather
 * would need a particle pool, drift and spawn state per player - deliberately not attempted.
 *
 * The scissor is derived from [0].unk270 (the same rectangle determineChunkFix uses for 3D)
 * rather than an assumed layout, mapping each edge to the nearest of the left edge, centre and
 * right edge, with the RT64 origin for that anchor. That is the convention alignHUDTopBottom
 * already relies on (LEFT/RIGHT origins, offset 0 = that edge), so a full-width viewport keeps
 * stretching to the window edges in widescreen and a quadrant's inner edge stays on the centre
 * line. alignHUD pushed the scissor; popHUD at the end of the renderer restores it. */
static void weatherEdge(s32 e, s32 w, s32 *origin, s32 *offset) {
    s32 to_left = e, to_centre = e - w / 2, to_right = e - w;
    if (to_left < 0) to_left = -to_left;
    if (to_centre < 0) to_centre = -to_centre;
    if (to_right < 0) to_right = -to_right;
    if (to_left <= to_centre && to_left <= to_right) {
        *origin = G_EX_ORIGIN_LEFT;   *offset = e;
    } else if (to_centre <= to_right) {
        *origin = G_EX_ORIGIN_CENTER; *offset = e - w / 2;
    } else {
        *origin = G_EX_ORIGIN_RIGHT;  *offset = e - w;
    }
}

static Gfx *weatherClipToPlayer1(Gfx *dl) {
    s32 w = D_global_asm_80744490;
    s32 lo, lx, ro, rx;
    weatherEdge(character_change_array[0].unk270[0], w, &lo, &lx);
    weatherEdge(character_change_array[0].unk270[2], w, &ro, &rx);
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, lo, ro,
                  lx, character_change_array[0].unk270[1],
                  rx, character_change_array[0].unk270[3]);
    return dl;
}

//@recomp: Weather renderer
RECOMP_PATCH Gfx* func_global_asm_80710CA0(Gfx* dl, Actor* arg1) {
    f64 var_f2_2;
    f32 sp108[4][4];
    f32 spC8[4][4];
    f32 temp_f0;
    f32 var_f2;
    u8 spBF;
    u8 spBE;
    f64 temp_f0_2;
    u16 temp_s0;
    u16 var_s6;
    s8 var_s5;
    CameraPaad* temp_a2;
    Struct807FD9E0_unk4* temp_s0_2;

    temp_s0 = D_global_asm_807550E0->unk0;
    temp_a2 = D_global_asm_807F5D10->AAD_as_array[0];
    spBE = FALSE;
    spBF = FALSE;
    var_s6 = 0;
    if ((gPlayerPointer->control_state == 3) || (gPlayerPointer->control_state == 5)) {
        temp_f0 = D_global_asm_807F5D10->distance_from_floor;
        if (temp_f0 > 180.0f) {
            var_f2 = 0.0f;
        } else {
            var_f2 = 180.0f - temp_f0;
        }
        D_global_asm_807FD9EC = var_f2 * 0.02 * 240.0;
    } else {
        D_global_asm_807FD9EC = 240.0f;
    }
    if (gPlayerPointer->control_state == 0x42) {
        if ((extra_player_info_pointer->unkBC == 0x62) || (extra_player_info_pointer->unkBC == 0x88)) {
            spBE = TRUE;
        }
    }
    if ((temp_a2->unkFA != 0) && (character_change_array->look_at_eye[1] < (temp_a2->unk90 + 3.0f))) {
        spBF = TRUE;
    }
    gDPPipeSync(dl++);
    gSPDisplayList(dl++, &D_1000118);
    gSPDisplayList(dl++, &D_1000020);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPTexture(dl++, 0x8000, 0x8000, 0, G_TX_RENDERTILE, G_ON);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetTextureFilter(dl++, G_TF_BILERP);
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    //
    dl = alignHUD(dl, ALIGN_LEFT);
    //
    /* @recomp: Splitscreen - see weatherClipToPlayer1 above. */
    if (cc_number_of_players >= 2) {
        dl = weatherClipToPlayer1(dl);
    }
    if (D_global_asm_80755264[D_global_asm_807FDA1C].unk0 == 1) {
        dl = func_global_asm_807105D4(dl, 0);
    }
    var_s5 = 0x7F;
    if (var_s5 >= 0) {
        while ((var_s5 >= 0) && (temp_s0 != var_s6)) {
            temp_s0_2 = &D_global_asm_807550E0->unk4[var_s5];
            D_global_asm_807FDAB0 = temp_s0_2;
            D_global_asm_807FDAB4 = D_global_asm_807FDA1E;
            if ((temp_s0_2->unkB0 != 0) && (((temp_s0_2->unk0 == -1)) || (func_global_asm_806522CC(temp_s0_2->unk8, temp_s0_2->unkC, temp_s0_2->unk0))) && (!spBF) && (!spBE)) {
                gDPSetPrimColor(dl++, 0, 0, D_global_asm_807FDA1B, D_global_asm_807FDA1B, D_global_asm_807FDA1B, temp_s0_2->unkB1);
                if (D_global_asm_807FDA1C == 4) {
                    switch (temp_s0_2->unk20) {
                        case 8:
                        case 10:
                        case 12:
                            dl = func_global_asm_807105D4(dl, ((temp_s0_2->unkB2++ >> 2) % 8) + 2);
                            break;
                        case 15:
                        case 18:
                        case 22:
                            dl = func_global_asm_807105D4(dl, 0);
                            break;
                        default:
                            dl = func_global_asm_807105D4(dl, 1);
                            break;
                    }
                } else {
                    if (D_global_asm_80755264[D_global_asm_807FDA1C].unk0 > 1) {
                        dl = func_global_asm_807105D4(dl, temp_s0_2->unkB2++ % D_global_asm_80755264[D_global_asm_807FDA1C].unk0);
                    }
                }
                temp_f0_2 = temp_s0_2->unk10 * 4.0;
                var_f2_2 = ABS_D(temp_f0_2);
                guScaleF(sp108, temp_f0_2, var_f2_2, 1.0f);
                switch (D_global_asm_807FDA1C) {
                    case 3:
                        temp_s0_2->unk22 += temp_s0_2->unk28;
                        func_global_asm_80612CA0(spC8, temp_s0_2->unk22);
                        break;
                    case 4:
                        func_global_asm_80612CA0(spC8, temp_s0_2->unk24);
                        break;
                    default:
                        func_global_asm_80612CA0(spC8, D_global_asm_807FDA1E);
                        break;
                }
                guMtxCatF(sp108, spC8, sp108);
                guTranslateF(spC8, morphWeather(temp_s0_2->unk8) * 4.0, temp_s0_2->unkC * 4.0, -50.0f);
                guMtxCatF(sp108, spC8, sp108);
                guMtxF2L(sp108, &temp_s0_2->unk30[D_global_asm_807444FC]);
                gSPMatrix(dl++, &temp_s0_2->unk30[D_global_asm_807444FC], G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
                gSPVertex(dl++, osVirtualToPhysical(D_global_asm_807FDA20), 4, 0);
                gSP2Triangles(dl++, 0, 1, 2, 0, 0, 2, 3, 0);
                gDPPipeSync(dl++);
            }
            if (temp_s0_2->unkB0) {
                var_s6++;
                if (D_global_asm_807FDA24(temp_s0_2) || (temp_s0_2->unk10 < 0.01)) {
                    temp_s0_2->unkB0 = 0U;
                    D_global_asm_807FDA1A++;
                    D_global_asm_807FDA30[D_global_asm_807FDA1A] = var_s5;
                    D_global_asm_807550E0->unk0--;
                }
            }
            var_s5--;
        }
    }

    dl = popHUD(dl, ALIGN_LEFT);
    return dl;
}

//@recomp Reposition where items go when they fly to the HUD.
RECOMP_PATCH void func_global_asm_806F8170(s32 HUDItemIndex, f32 *xOut, f32 *yOut, f32 *zOut) {
    s32 temp_v0;

    if (HUDItemIndex < 0) {
        func_global_asm_806F8004(16.5f, 0.0f, xOut, yOut, zOut);
        return;
    }
    if (HUDItemIndex == 8) {
        func_global_asm_806F8004(1.5 - (D_global_asm_80754280->hud_item[HUDItemIndex].hud_count * 7), 26.0f, xOut, yOut, zOut);
        return;
    }
    s32 width, height;
    recomp_get_ui_bounds(&width, &height);
    *xOut = (D_global_asm_80754280->hud_item[HUDItemIndex].unk_10 * width) / 320.0f;
    *yOut = D_global_asm_80754280->hud_item[HUDItemIndex].unk_14;
    *zOut = D_global_asm_80754280->hud_item[HUDItemIndex].unk_18;
}

//@recomp Fairy Camera shutter animation scaled to screen width.
RECOMP_PATCH Gfx *func_global_asm_806FFB2C(Gfx *dl, Actor *arg1) {
    f32 sp3C;
    sp3C = arg1->control_state_progress * 1.4;
    dl = func_global_asm_806FEDB0(dl, arg1->PaaD->unk1A4);
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);
    s32 width, height;
    recomp_get_ui_bounds(&width, &height);
    // We need to bump the scale up a bit to account for float imprecision,
    // otherwise it leaves a 1px gap on the left.
    return displayImage(dl, 0x3C, 3, 1, 0x40, 0x40, 0xA0, 0x78, (5.0f * width) / 320.0f + 1.0f, (5.0f * width) / 320.0f + 1.0f, 0, sp3C);
}


Gfx* func_global_asm_806ABA6C(Gfx*, void*, s32);
extern s8 D_global_asm_80750530[];
extern s8 D_global_asm_80750538;
extern s8 D_global_asm_80750560[];
extern s16 D_global_asm_8075056C[];
extern s8 D_global_asm_807505CC;
extern u8 **D_global_asm_807FC7E0;
typedef struct Struct807FC7F0 {
    f32 unk0;
    f32 unk4;
    s16 unk8;
    s16 unkA;
    s16 unkC;
    s16 unkE;
    s8 unk10;
    u8 unk11[7];
} Struct807FC7F0;
extern Struct807FC7F0 *D_global_asm_807FC7F0[];
extern s8 D_global_asm_807FC7F8[];
extern s8 D_global_asm_807FC80C;
extern s8 D_global_asm_807FC818[];
extern f32 D_global_asm_807FC840[];
extern f32 D_global_asm_807FC868[];
extern f32 D_global_asm_807FC890[];
extern s8 D_global_asm_807FCC4B;
extern u8 D_global_asm_807FCC4C;
typedef struct character_progress {
    u8 moves;
    u8 simian_slam;
    u8 weapon;
    u8 ammo_belt;
    u8 instrument;
    u8 unk5;
    u16 coins;
    u16 instrument_ammo;
    u16 coloured_bananas[14];
    u16 coloured_bananas_fed_to_tns[14];
    u16 golden_bananas[14];
} CharacterProgress;
typedef struct PlayerProgress {
    union {
        CharacterProgress character_progress[6];
        u8 character_progress_as_bytes[6][0x5E];
        u16 character_progress_as_shorts[6][0x2F];
    };
    u8 unk234[0x2F0 - 0x234];
    u16 standardAmmo;
    u16 homingAmmo;
    u16 oranges;
    u16 crystals;
    u16 film;
    s8 unk2FA;
    s8 health;
    u8 melons;
    s8 unk2FD;
    u16 unk2FE[(0x306 - 0x2FE) / 2];
} PlayerProgress;

typedef struct PauseAAD {
    f32 unk0;
    f32 unk4;
    s16 unk8[2];
    s16 unkC[2];
    s16 unk10;
    s8 unk12;
    u8 unk13;
    s8 unk14;
    s8 unk15;
    s8 unk16;
    s8 unk17;
    u8 unk18;
} PauseAAD;

extern void *_malloc(s32);
extern PlayerProgress D_global_asm_807FC950[];
extern u8 getLevelIndex(u8 map, u8 arg1);
extern u8 D_global_asm_8076A0AB;
extern Gfx *func_global_asm_806A921C(Gfx *dl);
extern Gfx *displayImage(Gfx *dl, u16 textureIndex, s32 arg3, u32 codec, s32 width, s32 height, s16 x, s16 y, f32 xScale, f32 yScale, s32 arg11, f32 arg12);
extern Gfx *printText(Gfx *dl, s16 x, s16 y, f32 scale, u8 *string);
extern f32 func_global_asm_80612790(s16 arg0);
extern f32 func_global_asm_80612794(s16 arg0);
extern Gfx *func_global_asm_806AA09C(s16 x, s16 y, s16 arg2, s16 arg3, Gfx *dl, s8 arg5, f32 scale);
extern s16 D_global_asm_807FC828[];
extern u8 func_global_asm_80712628(void);
extern void set_sprite_interpolation_lockdown(s32 value);
extern Gfx *simple_set_model_matrix(Gfx *dl, u8 *pushed, s32 id, s32 sub_id);
extern Gfx *simple_pop_model_matrix(Gfx *dl, u8 pushed);

// @recomp: Pause Menu Text renderer
RECOMP_PATCH Gfx* func_global_asm_806A92B4(Gfx *dl, Actor *arg1) {
    u8 sp160[0x40];
    PauseAAD* sp15C;
    s16 i;
    s16 j;
    PlayerProgress *player;
    s32 world;
    Gfx* local_dl;
    f32 temp_f0;
    s16 temp_f18;
    Gfx* dl_copy;
    f32 temp_f20;
    f32 temp_f22;
    f32 temp_f24;
    f32 temp_f8;
    f32 var_f0;
    f32 var_f14;
    f32 var_f2;
    s16 temp_s0;
    s16 temp_s4_2;
    s16 temp_t1;
    s16 var_s1;
    s32 var_s2_2;
    s16 var_s4;
    s32 gb_count;
    f32 temp_f8_2;
    s32 temp_t7;
    u8 temp_t8; // a8
    s32 temp_t8_2;
    s32 temp_t9_2;
    s32 var_v1;
    s8 health;
    Struct807FC7F0 *temp_v0_2;
    s32 gb_count_0;
    s32 x;
    s32 y;
    s32 offset;
    u8 update_alignment;
    u8 pushed_matrix_group;

    dl_copy = dl;
    sp15C = arg1->AAD_as_array[0];
    player = &D_global_asm_807FC950[0];
    world = getLevelIndex(D_global_asm_8076A0AB, 1U);
    local_dl = _malloc(8000);
    func_global_asm_8061134C(local_dl);
    gSPDisplayList(dl_copy++, local_dl);
    dl = func_global_asm_806A921C(local_dl);
    for (j = 0; j < 2; j++) {
        if (D_global_asm_807FC7F0[j]) {
            for (i = 0; i < D_global_asm_807FC7F8[j]; i++) {
                var_f0 = sp15C->unk0;
                temp_v0_2 = &D_global_asm_807FC7F0[j][i];
                if (temp_v0_2->unk10 == 2) {
                    var_f0 += sp15C->unk4;
                }
                x = (temp_v0_2->unk8 * 4) + (s32)(var_f0 * temp_v0_2->unk0) + (s16)(temp_v0_2->unkC * 4);
                y = (temp_v0_2->unkA * 4) + (s32)(var_f0 * temp_v0_2->unk4) + (temp_v0_2->unkE * 4);
                y += (sp15C->unkC[j] * 4);
                update_alignment = FALSE;
                if (x > (200 * 4)) {
                    dl = alignHUD(dl, ALIGN_RIGHT);
                    update_alignment = TRUE;
                } else if (x < (120 * 4)) {
                    dl = alignHUD(dl, ALIGN_LEFT);
                    update_alignment = TRUE;
                }
                dl = printStyledText(dl, 1, x, y, temp_v0_2->unk11, 1U);
                if (update_alignment) {
                    if (x > (200 * 4)) {
                        dl = popHUD(dl, ALIGN_RIGHT);
                    } else if (x < (120 * 4)) {
                        dl = popHUD(dl, ALIGN_LEFT);
                    }
                }
            }
        }
    }
    switch (sp15C->unk12) {
    case 0:
        temp_t8 = (player->melons * 0x34) - 0x34;
        health = player->health;
        temp_s4_2 = 0x140;
        temp_s4_2 = 0xA0 - (s32) (temp_s4_2 * sp15C->unk0);
        for (i = 0; i < player->melons; i++) {
            temp_s0 = (i * 1024) + (object_timer * 200);
            temp_f24 = (func_global_asm_80612794(temp_s0) * 0.3f) + 3.0f;
            temp_f20 = (func_global_asm_80612794(temp_s0 + 0x800) * 0.3f) + 3.0f;
            temp_f22 = func_global_asm_80612794((temp_s0 >> 1) + 0x200) * 10.0f;
            temp_f8 = ((func_global_asm_80612794(temp_s0) * 0.5f) + 0.5f) * 30.0f;
            temp_f24 *= 0.75f;
            temp_f8 *= 0.75f;
            gDPPipeSync(dl++);
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0x50);
            temp_f8_2 = (((i * 0x69) + 0x280) + (temp_f22 * 0.75f)) - temp_t8;
            dl = displayImage(dl, 0x5DU, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0x30, 0x2A,
                temp_f8_2, temp_s4_2 + (s16)temp_f8,
                temp_f24, -(temp_f20 * 0.75f), 0, 0);
            gDPPipeSync(dl++);
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
            if (health > 0) {
                var_v1 = MIN(health - 1, 3);
                dl = displayImage(dl, var_v1 + 0x5A, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0x30, 0x2A,
                    temp_f8_2, temp_s4_2 + temp_f8,
                    temp_f24, -(temp_f20 * 0.75f), 0, 0);
            }
            health = MAX(0, health - 4);
        }
        gDPPipeSync(dl++);
        var_s1 = 0x198;
        var_s4 = (1.0f - sp15C->unk0) * 255.0f;
        if (var_s4 < 0) {
            var_s4 = 0;
        }
        if (var_s4 >= 0x100) {
            var_s4 = 0xFF;
        }
        if (sp15C->unk17 != 3) {
            for (i = 0; i < 3; i++) {
                pushed_matrix_group = FALSE;
                dl = simple_set_model_matrix(dl, &pushed_matrix_group, MTXTAG_PAUSE_MAIN_OPTIONS, i);
                if (i == sp15C->unk17) {
                    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, var_s4);
                } else {
                    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, var_s4 >> 1);
                }
                if ((i == 2) && ((world == 7) || ((world == 8) && (func_global_asm_80712628()) && (D_global_asm_807505CC == 0)))) {
                    i++;
                }
                j = i;
                if ((i == 1) && (D_global_asm_807505CC != 0)) {
                    j = 4;
                }
                if ((j == 2) && (D_global_asm_807505CC != 0)) {
                    j = 5;
                }
                dl = printText(dl, 0x280, var_s1, 0.7f, D_global_asm_807FC7E0[j]);
                dl = simple_pop_model_matrix(dl, pushed_matrix_group);
                var_s1 += 0x44;
            }
        } else {
            pushed_matrix_group = FALSE;
            dl = simple_set_model_matrix(dl, &pushed_matrix_group, MTXTAG_PAUSE_MAIN_AREYOUSURE, 0);
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, var_s4);
            dl = printText(dl, 0x280, 0x198, 0.7f, D_global_asm_807FC7E0[7]);
            _sprintf(sp160, "q %s", D_global_asm_807FC7E0[0x10]);
            dl = printText(dl, 0x280, 0x1E8, 1, sp160);
            _sprintf(sp160, "b %s", D_global_asm_807FC7E0[0x11]);
            dl = printText(dl, 0x280, 0x238, 1, sp160);
            dl = simple_pop_model_matrix(dl, pushed_matrix_group);
        }
        break;
    case 1:
        for (j = 0; j < 2; j++) {
            temp_t8_2 = sp15C->unkC[j] << 2;
            var_s2_2 = -sp15C->unk10;
            temp_f0 = 1.0f - sp15C->unk0;
            if ((temp_t8_2 < 0x3B6) && (temp_t8_2 >= -0x3B5)) {
                if (temp_f0 > 0.05f) {
                    temp_f20 = 180.0f * temp_f0;
                    temp_f0 *= 3;
                    i = 0;
                    while (i < 5) {
                        temp_s0 = (s32) (func_global_asm_80612794(var_s2_2) * temp_f20) + 0x280;
                        temp_f18 = func_global_asm_80612790(var_s2_2) * temp_f20;
                        offset = i + (j * 5);
                        D_global_asm_807FC840[offset] = (s16) (temp_s0 + 32) - (6 * temp_f0);
                        D_global_asm_807FC868[offset] = (s16) ((s32) (((32 * temp_f0) + 480) - temp_f18) + temp_t8_2) - (30 * temp_f0);
                        D_global_asm_807FC890[offset] = temp_f0 * 1.33;
                        if (D_global_asm_80750530[i++]) {
                            D_global_asm_807FC890[offset] *= 0.75;
                        }
                        var_s2_2 += 0x333;                       
                    }
                    gDPPipeSync(dl++);
                }
                dl = func_global_asm_806ABA6C(dl, sp15C, j);
            }
            temp_t1 = sp15C->unk8[j];
            if (temp_t1 != 8) {
                var_f0 = MAX(sp15C->unk0, sp15C->unk4);
                var_f14 = 780.0f;
                if (temp_t8_2 == 0) {
                    var_f14 += (var_f0 * 400.0);
                }
                gb_count_0 = *(s16*)(&player->character_progress[sp15C->unk14].golden_bananas[D_global_asm_80750560[temp_t1]]);
                dl = func_global_asm_806AA09C(0x2A8,
                    temp_t8_2 + var_f14,
                    gb_count_0,
                    5, dl, 0, 0.8f);
            }
        }
        D_global_asm_80750538++;
        if (D_global_asm_80750538 >= 0xE) {
            D_global_asm_80750538 = 0;
        }
        break;
    case 2:
        for (j = 0; j < 2; j++) {
            temp_t9_2 = sp15C->unkC[j] * 4;
            if ((temp_t9_2 < 0x3B6) && (temp_t9_2 >= -0x3B5)) {
                dl = func_global_asm_806ABA6C(dl, sp15C, j);
            }
            gb_count = 0;
            for (i = 0; i < 5; i++) {
                gb_count += player->character_progress[i].golden_bananas[D_global_asm_80750560[sp15C->unk8[j]]];
            }
            if (sp15C->unk8[j] != 8) {
                var_f0 = MAX(sp15C->unk0, sp15C->unk4);
                var_f14 = 780.0f;
                if (temp_t9_2 == 0) {
                    var_f14 += (var_f0 * 400.0);
                }
                dl = func_global_asm_806AA09C(0x2B0, temp_t9_2 + var_f14, gb_count, 0x19, dl, 0, 0.8f);
            }
        }
        break;
    case 3:
        dl = printText(dl, 0x280, 0x74, 0.5f, D_global_asm_807FC7E0[0x12 + D_global_asm_807FC818[D_global_asm_807FC80C]]);
        dl = printText(dl, 0x280, 0x3C, 0.65, D_global_asm_807FC7E0[6]);
        var_f14 = MAX(sp15C->unk4, sp15C->unk0);
        var_f2 = (1.0f - var_f14) * 0.65f;
        if (var_f2 < 0.01f) {
            var_f2 = 0.01f;
        }
        dl = func_global_asm_806AA09C(0x280, 0x33C, D_global_asm_807FC828[D_global_asm_807FC818[D_global_asm_807FC80C]], D_global_asm_8075056C[D_global_asm_807FC818[D_global_asm_807FC80C]], dl, 1, var_f2);
        break;
    }
    gSPEndDisplayList(dl++);
    return dl_copy;
}

void func_global_asm_806AB808(void*, s32, s32, s32, s32, s32, s32, s32);
u8 func_global_asm_806F6E58(s16 arg0);
s32 func_global_asm_806FA7A4(s32 arg0);
s32 func_global_asm_80731A04(s32 arg0, s32 arg1, s32 arg2, s32 arg3);
s32 func_global_asm_806C8DE0(s32 playerIndex);
s32 func_global_asm_807319D8(s32 arg0, s32 arg1, s32 arg2);
extern u8 isFlagSet(s16 flagIndex, u8 flagType);
extern SpriteData *D_global_asm_80750518[];
extern s8 D_global_asm_80750530[];
extern s16 D_global_asm_807505A4[];
extern u16 D_global_asm_807505B8[];
extern s16 D_global_asm_807505CA;
extern s8 D_global_asm_807505D0;
extern SpriteData *D_global_asm_807505D8[];
extern SpriteData D_global_asm_80721518;
extern SpriteData D_global_asm_807211D0;
extern SpriteData D_global_asm_80720C34;
extern SpriteData D_global_asm_80720D80;
extern SpriteData D_global_asm_80720D5C;
extern SpriteData D_global_asm_80721474;
extern SpriteData D_global_asm_807210EC;
extern SpriteData D_global_asm_80721094;
extern SpriteData D_global_asm_80720D38;
extern SpriteData D_global_asm_8072104C;
typedef struct Struct80755DA8 {
    u8 unk0;
    u8 pad1;
    s16 unk2;
    s16 unk4;
    u8 unk6;
    u8 unk7;
} Struct80755DA8;

extern Struct80755DA8 D_global_asm_80755DA8[];
extern s8 D_global_asm_807FC7F8[];
extern s8 D_global_asm_807FC800;
extern f32 D_global_asm_807FC804;
extern s8 D_global_asm_807FC80C;
extern s8 D_global_asm_807FC80D;
extern s16 D_global_asm_807FC82A;
extern s16 D_global_asm_807FC82E;
extern s16 D_global_asm_807FC83A;
extern s8 D_global_asm_807FC83C;
extern u16 D_global_asm_807FCC40;
extern u16 D_global_asm_807FCC44;
extern u16 D_global_asm_807FCC46;
extern u16 D_global_asm_807FCC48;
extern u8 current_character_index[];
extern s8 D_global_asm_807FC80F;
f32 func_global_asm_806119FC(void);
typedef struct Struct80717D84_unk384_806AB4EC {
    f32 unk0;
    f32 unk4;
    f32 unk8;
    f32 unkC;
    f32 unk10;
    f32 unk14;
    f32 unk18;
    f32 unk1C;
    f32 unk20;
    f32 unk24;
} Struct80717D84_unk384_806AB4EC;

extern rgba D_global_asm_8075054C[];
extern f32 D_global_asm_807FC808;

RECOMP_PATCH void func_global_asm_806AC07C(Struct80717D84* arg0, s8* arg1) {
    PauseAAD* temp_t6; // 54
    f32* temp_a2; // 50
    f32 var_f14; // 4C
    f32 var_f2;
    f32 temp_f2_2;
    s32 sp40;
    s32 temp_t2; // 3C
    s32 temp_v0;
    s32 temp_f10;
    s32 var_v0_2;
    f32 temp_f;

    f32 old_x, old_y, dx, dy;

    temp_t6 = (PauseAAD*)arg0->unk35C;
    temp_a2 = (f32*)arg0->unk384;
    if (!temp_a2) {
        return;
    }
    old_x = arg0->unk340;
    old_y = arg0->unk344;
    var_f14 = temp_t6->unk0;
    sp40 = temp_t6->unkC[(s32)temp_a2[1]] * 4.0;
    temp_f10 = temp_a2[0];
    switch (temp_f10) {
        case 0:
        case 4:
        case 11:
        case 12:
            var_f14 = 1.0 - var_f14;
            if (var_f14 < 0.0f) {
                var_f14 = 0.0f;
            }
            if (var_f14 > 1.0f) {
                var_f14 = 1.0f;
            }
            arg0->unk36D = var_f14 * 255.0f;
            if (temp_f10 == 4) {
                arg0->unk360 = (temp_a2[4] * var_f14) * 4.0;
                arg0->unk364 = arg0->unk360;
            }
            var_f14 = 0.0f;
            arg0->unk340 = temp_a2[2];
            arg0->unk344 = temp_a2[3] + sp40;
            if (temp_f10 == 0xB) {
                arg0->unk340 = 600.0 - D_global_asm_807FC808;
            }
            if (temp_f10 == 0xC) {
                arg0->unk340 = D_global_asm_807FC808 + 680.0;
            }
            break;
        case 1:
        case 2:
        case 7:
            if (temp_f10 != 1) {
                var_f14 += temp_t6->unk4;
            }
            if (temp_f10 == 7) {
                arg0->unk364 = temp_a2[6] + (func_global_asm_80612794(((object_timer * 0x78) & 0xFFF)) * 0.35);
            }
            arg0->unk340 = (temp_a2[4] * var_f14) + temp_a2[2];
            arg0->unk344 = (temp_a2[5] * var_f14) + temp_a2[3] + sp40;
            break;
        case 3:
        case 5:
        case 8:
        case 15:
            var_f14 = 1.0 - var_f14;
            if (var_f14 < 0) {
                var_f14 = 0;
            }
            if (var_f14 > 1) {
                var_f14 = 1;
            }
            temp_v0 = (s32) (temp_a2[2] * 0.25) - temp_t6->unk10;
            var_f2 = 180.0f;
            if (temp_f10 != 3) {
                var_f2 = 240.0f;
            }
            var_f2 *= var_f14;
            arg0->unk360 = (temp_a2[4] * var_f14) * 4.0;
            arg0->unk364 = arg0->unk360;
            arg0->unk340 = (func_global_asm_80612794(temp_v0) * var_f2) + 640.0;
            var_f14 = 0;
            arg0->unk344 = (480.0 - (func_global_asm_80612790(temp_v0) * var_f2)) + sp40;
            if (temp_f10 == 8) {
                var_f14 = 0;
                arg0->unk344 += (func_global_asm_80612794((s16) ((object_timer * 0x78) & 0xFFF)) * 10.0f);
            }
            if (temp_f10 == 0xF) {
                var_f14 = 0;
                arg0->unk364 *= (1.0 + (func_global_asm_80612794(((object_timer * 0x78) & 0xFFF)) * 0.2));
            }
            if ((temp_f10 == 5) || (temp_f10 == 8) || (temp_f10 == 0xF)) {
                var_v0_2 = 0xFF - (s32) ((arg0->unk344 - 240.0) * 1.5);
                if (var_v0_2 < 0x5F) {
                    var_v0_2 = 0x5F;
                }
                if (var_v0_2 > 0xFF) {
                    var_v0_2 = 0xFF;
                }
                arg0->unk36A = var_v0_2;
                arg0->unk36B = var_v0_2;
                arg0->unk36C = var_v0_2;
            }
            break;
        case 6:
            if ((SQ(temp_a2[4] - temp_a2[6]) + SQ(temp_a2[5] - temp_a2[7])) < 400.0f) {
                temp_a2[9] -= 1.0;
                if (temp_a2[9] < 0.0) {
                    temp_a2[8] += (1000.0 + (func_global_asm_806119FC() * 2000.0));
                    temp_t2 = (s32) temp_a2[8] & 0xFFF;
                    temp_a2[8] = temp_t2;
                    temp_f2_2 = ((func_global_asm_806119FC() * 40.0) + 20.0) * 4.0;
                    temp_a2[6] = (func_global_asm_80612794(temp_t2) * (temp_f2_2 * 0.8));
                    temp_a2[7] = func_global_asm_80612790(temp_t2) * temp_f2_2;
                    if (func_global_asm_806119FC() < 0.25) {
                        temp_a2[9] = (func_global_asm_806119FC() * 40.0) + 15.0;
                    } else {
                        temp_a2[9] = 0.0f;
                    }
                }
            }
            var_f2 = (temp_a2[6] - temp_a2[4]) * 0.1;
            if (var_f2 < -8.0) {
                var_f2 = -8.0;
            }
            if (var_f2 > 8.0) {
                var_f2 = 8.0;
            }
            temp_a2[4] += var_f2;
            var_f2 = (temp_a2[7] - temp_a2[5]) * 0.1;
            if (var_f2 < -8.0) {
                var_f2 = -8.0;
            }
            if (var_f2 > 8.0) {
                var_f2 = 8.0;
            }
            temp_a2[5] += var_f2;
            arg0->unk340 = temp_a2[4] + temp_a2[2];
            temp_f = func_global_asm_80612794((object_timer * 0x78) & 0xFFF) * 10.0f;
            arg0->unk344 = (temp_f + (temp_a2[3] + temp_a2[5] + sp40 + (960.0f * var_f14)));
            var_f14 = 0;
            break;
        case 10:
            var_v0_2 = (s32) temp_a2[2];
            arg0->unk340 = D_global_asm_807FC840[var_v0_2];
            arg0->unk344 = D_global_asm_807FC868[var_v0_2];
            arg0->unk360 = D_global_asm_807FC890[var_v0_2];
            arg0->unk364 = D_global_asm_807FC890[var_v0_2];
            D_global_asm_807FC840[var_v0_2] = -200.0f;
            D_global_asm_807FC868[var_v0_2] = -200.0f;
            if (var_v0_2 >= 5) {
                var_v0_2 -= 5;
            }
            if (D_global_asm_80750530[var_v0_2] == 0) {
                arg0->unk36A = D_global_asm_8075054C[var_v0_2].red;
                arg0->unk36B = D_global_asm_8075054C[var_v0_2].green;
                arg0->unk36C = D_global_asm_8075054C[var_v0_2].blue;
            }
            break;
    }
    if ((temp_t6->unk15 != (s32) temp_a2[1]) && ((sp40 < -0x3C0) || (sp40 >= 0x3C1))) {
        *arg1 = 1;
    }
    if ((var_f14 > 1.0f) || (temp_t6->unk0 > 1.0f)) {
        *arg1 = 1;
    }
    dx = ABS_F(arg0->unk340 - old_x);
    dy = ABS_F(arg0->unk344 - old_y);
    if ((dx > 80.0f) || (dy > 80.0f)) {
        // Disable interpolation
        arg0->unk36F |= ALIGN_NO_INTERP;
    } else {
        // Re-enable interpolation
        arg0->unk36F &= ~ALIGN_NO_INTERP;
    }
}

// @recomp: Pause menu sprite draw function
RECOMP_PATCH void func_global_asm_806AB4EC(PauseAAD *arg0, SpriteData *arg1, s32 arg2, s32 arg3, f32 arg4, u8 arg5, s32 arg6) {
    Struct80717D84* var_v0;
    Struct80717D84_unk384_806AB4EC* temp_v0;
    f32 temp_f14;
    f32 temp_f16;
    f32 temp_f0_3;
    s32 var_v0_2;
    void* temp_a0;

    func_global_asm_80714998(arg5);
    if (D_global_asm_807FDB1D == 0) {
        func_global_asm_8071495C();
    }
    func_global_asm_807149FC(-1);
    func_global_asm_80714950((s32)arg0);
    func_global_asm_8071498C(&func_global_asm_806AC07C);
    func_global_asm_80714A28(0x101U);
    if ((s32)arg1 < 0) {
        var_v0 = drawSpriteAtPosition(arg1, arg4, arg2, arg3, -10.0f);
    } else {
        temp_a0 = func_global_asm_806FACE8((u32) arg1);
        var_v0 = drawSpriteAtPosition(temp_a0, arg4, arg2, arg3, -10.0f);
    }
    var_v0_2 = 7;
    if (arg6 == 6) {
        var_v0_2 = 0xA;
    }
    temp_v0 = _malloc(var_v0_2 * 4);
    var_v0->unk384 = temp_v0;
    if (arg6 == 9) {
        arg6 = 7;
        var_v0->unk360 = -var_v0->unk360;
    }
    temp_v0->unk0 = arg6;
    temp_v0->unk4 = arg0->unk15;
    temp_v0->unk8 = var_v0->unk340;
    temp_v0->unkC = var_v0->unk344;
    switch (arg6) {
    case 1:
    case 2:
    case 7:
    case 13:
        temp_f14 = 640.0f - temp_v0->unk8;;
        temp_f16 = 480.0f - temp_v0->unkC;
        temp_f0_3 = _sqrtf((temp_f14 * temp_f14) + (temp_f16 * temp_f16));
        temp_v0->unk10 = (f32) (-(temp_f14 / temp_f0_3) * (1040.0f - temp_f0_3));
        temp_v0->unk14 = (f32) (-(temp_f16 / temp_f0_3) * (1040.0f - temp_f0_3));
        temp_v0->unk18 = (f32) var_v0->unk364;
        if (arg6 == 0xD) {
            temp_v0->unk0 = 2.0f;
            var_v0->unk36C = 0;
            var_v0->unk36B = 0;
            var_v0->unk36A = 0xFF;
        }
        break;
    case 6:
        temp_v0->unk10 = 0.0f;
        temp_v0->unk14 = 0.0f;
        temp_v0->unk18 = 0.0f;
        temp_v0->unk1C = 0.0f;
        temp_v0->unk20 = (f32) (func_global_asm_806119FC() * 4096.0f);
        if (arg2 < 0xA0) {
            var_v0->unk360 = -var_v0->unk360;
        }
        temp_v0->unk24 = 0.0f;
        break;
    case 10:
        temp_v0->unk8 = arg2;
        break;
    case 14:
        temp_v0->unk0 = 3.0f;
        var_v0->unk36C = 0;
        var_v0->unk36B = 0;
        var_v0->unk36A = 0xFF;
    default:
        temp_v0->unk10 = arg4;
        temp_v0->unk14 = 0.0f;
        break;
    }
    if (D_global_asm_807FC80F == 0) {
        var_v0->unk36A = 0x64;
        var_v0->unk36B = 0x64;
        var_v0->unk36C = 0x64;
    }
    D_global_asm_807FC80F = 1;
}


// @recomp: Pause Menu Sprite Initialization Wrapper
RECOMP_PATCH void func_global_asm_806AA304(PauseAAD* arg0, s32 arg1) {
    s32 sp8C;
    f32 temp_f6;
    f32 var_f0;
    SpriteData* var_a1;
    s32 sp7C;
    s32 sp74;
    s8 var_v1; // sp6B
    s8 sp64[4];
    s32 sp58;
    CharacterProgress* temp_t0;
    s16 temp_a0;
    s16 temp_t7_2;
    s32 temp_a2;
    s32 temp_v0;
    s32 var_a2;
    s32 var_t0;
    s32 var_t1;
    CharacterProgress* temp_s0;
    s32 i;
    s32 var_v1_2;

    sp8C = (s32) current_character_index[0];
    temp_v0 = func_global_asm_806C8DE0(0);
    current_character_index[0] = arg0->unk14;
    D_global_asm_807FC7F8[arg0->unk15] = 0;
    temp_t7_2 = arg0->unk8[arg0->unk15];
    temp_s0 = &D_global_asm_807FC950->character_progress[temp_v0];
    temp_t0 = &D_global_asm_807FC950->character_progress[arg0->unk14];
    sp7C = D_global_asm_80750560[temp_t7_2];
    var_v1 = 0;
    set_sprite_interpolation_lockdown(2);
    if (arg1 == 0) {
        D_global_asm_807FC800 = arg0->unk14;
        D_global_asm_807FC80D = D_global_asm_807FC80C;
        arg0->unk10 = 0;
        arg0->unk4 = 0.0f;
        D_global_asm_807FC804 = 0.0f;
    }
    D_global_asm_807FC80F = 1;
    switch (arg0->unk12) {
        case 0:
            current_character_index[0] = sp8C;
            sp7C = getLevelIndex(D_global_asm_8076A0AB, 1U);
            if (sp7C >= 9) {
                sp7C = 7;
            }
            if ((sp7C != 7) && (isFlagSet(0x18B, 0U) != 0)) {
                func_global_asm_806AB808(arg0, 0x1E, 0x1E, 0xC, -0xA, temp_s0->coloured_bananas[sp7C], 1, 0);
                setSpriteAlignment(ALIGN_LEFT);
                func_global_asm_806AB4EC(arg0, 0, 0x1E, 0x1E, 0.75f, 2, 1);
            }
            if (isFlagSet(0x184, 0U) != 0) {
                func_global_asm_806AB808(arg0, 0x1E, 0x5A, 0xC, -0xA, D_global_asm_807FCC44, 1, 1);
                setSpriteAlignment(ALIGN_LEFT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )4, 0x1E, 0x5A, 0.75f, 2, 1);
            }
            if (temp_s0->weapon != 0) {
                func_global_asm_806AB808(arg0, 0x1E, 0x7D, 0xC, -0xA, D_global_asm_807FCC40, 1, 1);
                setSpriteAlignment(ALIGN_LEFT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )2, 0x1E, 0x7D, 0.65f, 2, 1);
            }
            if (func_global_asm_806F6E58((s16) current_character_index[0]) != 0) {
                temp_f6 = func_global_asm_806FA7A4(5);
                func_global_asm_806AB808(arg0, 0x1E, 0xA0, 0xC, -0xA, func_global_asm_80612E40(D_global_asm_807FC950[0].crystals / temp_f6), 1, 1);
                setSpriteAlignment(ALIGN_LEFT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )5, 0x1E, 0xA0, 0.65f, 2, 1);
            }
            if (isFlagSet(0x18C, 0U)) {
                func_global_asm_806AB808(arg0, 0x122, 0x5A, -0xF, -0xA, temp_s0->coins, 1, 0x80);
                setSpriteAlignment(ALIGN_RIGHT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )1, 0x122, 0x5A, 0.75f, 2, 1);
            }
            if (temp_t0->instrument & 1) {
                func_global_asm_806AB808(arg0, 0x122, 0x7D, -0xC, -0xA, temp_t0->instrument_ammo, 2, 0x81);
                setSpriteAlignment(ALIGN_RIGHT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )7, 0x122, 0x7D, 0.75f, 2, 7);
            }
            if (isFlagSet(0x179, 0U)) {
                func_global_asm_806AB808(arg0, 0x122, 0xA0, -0xC, -0xA, D_global_asm_807FCC48, 1, 0x81);
                setSpriteAlignment(ALIGN_RIGHT);
                func_global_asm_806AB4EC(arg0, (SpriteData* )6, 0x122, 0xA0, 0.65f, 2, 1);
            }
            if (D_global_asm_807FC828[0] > 0) {
                func_global_asm_806AB808(arg0, 0x91, 0xBE, 0xF, -0xA, D_global_asm_807FC828[0], 1, 0);
                func_global_asm_806AB4EC(arg0, (SpriteData* )9, 0x91, 0xBE, 1.0f, 2, 1);
            }
            current_character_index[0] = arg0->unk14;
            break;
        case 1:
            if (sp7C != 7) {
                i = sp7C;
                if (sp7C != 8) {
                    func_global_asm_806AB808(arg0, 0x1E, 0x2A, 0xC, -0xA, temp_t0->coloured_bananas[sp7C] + temp_t0->coloured_bananas_fed_to_tns[sp7C], 2, 0);
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, 0, 0x1E, 0x2A, 0.75f, 2, 2);
                } else {
                    i = 7;
                }
                if (D_global_asm_807FC82E > 0) {
                    if (sp7C != 8) {
                        D_global_asm_807FC80F = (D_global_asm_807FC950[0].character_progress[current_character_index[0]].coloured_bananas[sp7C] + D_global_asm_807FC950[0].character_progress[current_character_index[0]].coloured_bananas_fed_to_tns[sp7C]) >= 0x4B;
                    } else {
                        D_global_asm_807FC80F = func_global_asm_80731A04(0x225, i, i, (s32) current_character_index[0]);
                    }
                    setSpriteAlignment(ALIGN_RIGHT);
                    func_global_asm_806AB4EC(arg0, (SpriteData* )0xA, 0x113, 0x7D, 0.75f, 2, 2);
                    if (func_global_asm_80731A04(0x225, i, i, (s32) current_character_index[0]) != 0) {
                        setSpriteAlignment(ALIGN_RIGHT);
                        func_global_asm_806AB4EC(arg0, &D_global_asm_80721518, 0x113, 0x7D, 0.35f, 2, 0xD);
                    }
                }
            }
            if (arg1 == 0) {
                for (i = 0; i < 5; i++) {
                    if (D_global_asm_80750530[i] != 0) {
                        var_a1 = D_global_asm_80750518[i];
                    } else {
                        var_a1 = &D_global_asm_807211D0;
                    }
                    func_global_asm_806AB4EC(arg0, var_a1, i, i, 0.75f, 2, 0xA);
                    temp_a2 = i + 5;
                    func_global_asm_806AB4EC(arg0, var_a1, temp_a2, temp_a2, 0.75f, 2, 0xA);
                }
            }
            if (sp7C != 8) {
                func_global_asm_806AB4EC(arg0, (SpriteData* )9, 0x91, 0xCB, 1.0f, 2, 2);
                var_t0 = FALSE;
                for (i = 0; i < 5; i++) {
                    if (func_global_asm_80731A04(0x1D5, 0, 7, i)) {
                        var_t0 = TRUE;
                    }
                }
                for (i = 0; i < 5; i++); // Used for getting the above loop to match
                if (var_t0) {
                    D_global_asm_807FC80F = isFlagSet(func_global_asm_807319D8(0x1D5, sp7C, (s32) current_character_index[0]), 0U);
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, (SpriteData* )0xC, 0x26, 0x7D, 0.75f, 2, 2);
                    if (isFlagSet(func_global_asm_807319D8(0x1FD, sp7C, (s32) current_character_index[0]), 0U) != 0) {
                        setSpriteAlignment(ALIGN_LEFT);
                        func_global_asm_806AB4EC(arg0, &D_global_asm_80721518, 0x26, 0x7D, 0.35f, 2, 0xD);
                    }
                }
            }
            if (arg1 == 0) {
                arg0->unk10 = D_global_asm_807505A4[arg0->unk14];
                func_global_asm_806AB4EC(arg0, &D_global_asm_80720C34, 0xA0, 0x78, 0.75f, 2, 0);
                if (D_global_asm_807505D0 > 0) {
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80720D80, 0xA0, 0x19, 0.5f, 2, 0xB);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80720D5C, 0xA0, 0x19, 0.5f, 2, 0xC);
                }
            }
            break;
        case 2:
            var_t0 = 0;
            var_v1_2 = 0;
            for (i = 0; i < 5; i++) {
                var_t0 += D_global_asm_807FC950[0].character_progress[i].coloured_bananas[sp7C];
                var_t0 += D_global_asm_807FC950[0].character_progress[i].coloured_bananas_fed_to_tns[sp7C];
                var_v1_2 += D_global_asm_807FC950[0].character_progress[i].golden_bananas[sp7C];
            }
            var_v1 = 0;
            for (i = 0; i < 4; i++) {
                sp64[i] = 0;
            }
            for (i = 0; D_global_asm_80755DA8[i].unk0 != 0xFF; i++) {
                if (sp7C == getLevelIndex(D_global_asm_80755DA8[i].unk0, 1U)) {
                    temp_a0 = D_global_asm_80755DA8[i].unk4;
                    if ((temp_a0 >= 0x24D) && (temp_a0 < 0x261) && (var_v1 < 4)) {
                        sp64[var_v1++] = isFlagSet(temp_a0, 0U);
                    }
                }
            }
            if (sp7C != 7) {
                sp58 = sp7C;
                i = 0;
                if (sp7C != 8) {
                    func_global_asm_806AB808(arg0, 0x24, 0x2A, 0xC, -0xA, var_t0, 1, 0);
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721474, 0x24, 0x2A, 0.75f, 2, 1);
                } else {
                    sp58 = 7;
                }
                for (i = 0; i < 5; i++) {
                    if (sp7C != 8) {
                        D_global_asm_807FC80F = (D_global_asm_807FC950[0].character_progress[i].coloured_bananas_fed_to_tns[sp7C] + D_global_asm_807FC950[0].character_progress[i].coloured_bananas[sp7C]) >= 0x4B;
                    } else {
                        D_global_asm_807FC80F = func_global_asm_80731A04(0x225, sp58, sp58, i);
                    }
                    func_global_asm_806AB4EC(arg0, (SpriteData* )0xA, (s32) D_global_asm_807505A4[i], 0, 0.75f, 2, 3);
                    if (func_global_asm_80731A04(0x225, sp58, sp58, i) != 0) {
                        func_global_asm_806AB4EC(arg0, &D_global_asm_80721518, (s32) D_global_asm_807505A4[i], 0, 0.35f, 2, 0xE);
                    }
                }
                if (D_global_asm_807FC82A > 0) {
                    D_global_asm_807FC80F = isFlagSet(D_global_asm_807505B8[sp7C], 0U);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_807210EC, 0xA0, 0x78, 1.0f, 2, 4);
                }
                if (isFlagSet(0x179, 0U) != 0) {
                    D_global_asm_807FC80F = sp64[0];
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0x3C, 0x78, 1.0f, 2, 6);
                    D_global_asm_807FC80F = sp64[1];
                    setSpriteAlignment(ALIGN_RIGHT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0x104, 0x78, 1.0f, 2, 6);
                }
            } else {
                if (D_global_asm_807FC82A > 0) {
                    D_global_asm_807FC80F = isFlagSet(D_global_asm_807505B8[sp7C], 0U);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_807210EC, 0xA0, 0x55, 1.0f, 2, 4);
                    D_global_asm_807FC80F = isFlagSet(D_global_asm_807505CA, 0U);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_807210EC, 0xA0, 0x91, 1.0f, 2, 4);
                }
                if (isFlagSet(0x179, 0U)) {
                    D_global_asm_807FC80F = sp64[0];
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0x3C, 0x5A, 1.0f, 2, 6);
                    D_global_asm_807FC80F = sp64[1];
                    setSpriteAlignment(ALIGN_LEFT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0x46, 0x96, 1.0f, 2, 6);
                    D_global_asm_807FC80F = sp64[2];
                    setSpriteAlignment(ALIGN_RIGHT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0x104, 0x5A, 1.0f, 2, 6);
                    D_global_asm_807FC80F = sp64[3];
                    setSpriteAlignment(ALIGN_RIGHT);
                    func_global_asm_806AB4EC(arg0, &D_global_asm_80721094, 0xFA, 0x96, 1.0f, 2, 6);
                }
            }
            if (sp7C != 8) {
                func_global_asm_806AB4EC(arg0, (SpriteData* )9, 0x91, 0xCB, 1.0f, 2, 2);
            }
            if ((arg1 == 0) && (D_global_asm_807505D0 > 0)) {
                func_global_asm_806AB4EC(arg0, &D_global_asm_80720D80, 0xA0, 0x19, 0.5f, 2, 0xB);
                func_global_asm_806AB4EC(arg0, &D_global_asm_80720D5C, 0xA0, 0x19, 0.5f, 2, 0xC);
            }
            break;
        case 3:
            D_global_asm_807FC83C = 0;
            for (i = 0; i < 8; i++) {
                if (D_global_asm_807FC828[i] > 0) {
                    D_global_asm_807FC83C++;
                }
            }
            D_global_asm_807FC83A = (s16) (0x1000 / (s8) D_global_asm_807FC83C);
            var_a2 = 0;
            var_t1 = 0;
            for (i = 0; i < 8; i++) {
                if (D_global_asm_807FC828[i] > 0) {
                    if (i != 5) {
                        var_f0 = 0.75f;
                        var_t0 = 5;
                    } else {
                        var_f0 = 1.0f;
                        var_t0 = 8;
                    }
                    func_global_asm_806AB4EC(arg0, D_global_asm_807505D8[i], var_a2, 0, var_f0, 2, var_t0);
                    D_global_asm_807FC818[var_t1] = i;
                    var_t1 += 1;
                    var_a2 += D_global_asm_807FC83A;
                }
            }
            arg0->unk10 = (s16) (D_global_asm_807FC83A * D_global_asm_807FC80C);
            func_global_asm_806AB4EC(arg0, &D_global_asm_80720C34, 0xA0, 0x78, 0.75f, 2, 0);
            break;
    }
    if ((arg1 == 0) && (D_global_asm_807FC828[0] > 0)) {
        setSpriteAlignment(ALIGN_LEFT);
        func_global_asm_806AB4EC(arg0, &D_global_asm_80720D38, 0x2D, 0xC8, 1.0f, 2, 1);
        setSpriteAlignment(ALIGN_RIGHT);
        func_global_asm_806AB4EC(arg0, &D_global_asm_8072104C, 0x113, 0xC8, 1.0f, 2, 1);
    }
    current_character_index[0] = sp8C;
}

typedef struct Struct805FD088 {
    Mtx unk0;
    Mtx unk40;
    Mtx unk80;
    Mtx unkC0;
    Mtx unk100;
    Mtx unk140;
    Mtx unk180;
    Mtx unk1C0;
    Mtx unk200;
    u8 pad240[0xDB0 - 0x240];
    Gfx dl[0x80];
} Struct805FD088;

/* @recomp: Splitscreen - one segment-2 camera block PER VIEWPORT.
 *
 * Segment 2 is this frame's Struct805FD088, filled ONCE per frame by func_global_asm_805FD088
 * below: unk0 = a perspective from character_change_array[0], unk200 = guLookAt of
 * character_change_array[0] (code_450.c:658-678). It is player 1's camera, and it stays bound
 * for every viewport. Anything that builds its projection from it gets player 1's view while
 * player 2's viewport and scissor are active, so it lands at the SAME viewport-relative spot it
 * occupies on player 1's screen. That is the bug the user photographed: the Isles waterfall
 * streak and the butterflies sit at identical positions in both halves, offset by exactly one
 * viewport height, and move in player 2's half when player 1 pans.
 *
 * Users found, each confirmed in source:
 *   - func_global_asm_80697230 (code_9BF30.c:49-50): animated translucent strip (texture frame
 *     unk10++ % 16, G_RM_ZB_XLU_SURF) - the waterfall - loads D_2000000 x D_2000200 outright.
 *   - func_critter_800257D4 (critter/code_0.c:794-797): critters (the butterflies) use
 *     unk88[cc_player_index] x D_2000200 - player 2's lens, player 1's eye.
 *   - the sprite draw above (func_global_asm_80715E94) "restores" D_2000000 x D_2000200 after
 *     every screen-space sprite, leaving player 1's camera bound for what follows.
 *
 * Eliminated on the way, so a future session does not repeat them: the fluid scissor latch
 * (real, fixed in patches_matrix.c, but not this), the screen-space weather layer (clipped to
 * player 1), the distant-screen quads 8066308C (probe: never ran on Isles), the solar flare
 * 807007B8 (single player only), every world sprite (probe: all align=0/mode=3, identical
 * per viewport), RT64 interpolation (user: still wrong at Original 30fps).
 *
 * Fix: re-point segment 2 for each viewport (from func_global_asm_8062C29C, patches_main.c) at a
 * copy of the block whose unk0/unk200 are that player's own perspective and view -
 * character_change_array[p].unk88 / .unk8, which code_450.c:610-650 computes per player as
 * guPerspective / guLookAtHilite from the same eye/at/up that unk200 uses for player 1. Every
 * D_2000000 / D_2000200 user is then correct without touching each one. The other entries are
 * copied unchanged; in particular unk100 (an ortho of PLAYER 1's viewport) is left alone because
 * its users pair it with player 1's viewport deliberately (func_global_asm_8070068C). Only
 * 0x000-0x240 is copied: that is everything addressed through segment 2 (D_2000000..D_2000200;
 * the dl[] tail is referenced physically). Segment 2 is restored to the vanilla block after the
 * viewport loop so the full-screen passes are untouched, and single player never gets here. */
typedef struct {
    u32 w[0x240 / 4];
} SsSeg2Matrices;

static SsSeg2Matrices ss_seg2[2][4];
static Struct805FD088 *ss_seg2_base = NULL;

Gfx *ss_seg2_per_viewport(Gfx *dl) {
    u32 *dst;
    u32 *src;
    u32 *p88;
    u32 *p8;
    s32 i;
    u8 p, f;

    if ((cc_number_of_players < 2) || (ss_seg2_base == NULL)) {
        return dl;
    }
    p = cc_player_index & 3;
    f = D_global_asm_807444FC & 1;
    dst = ss_seg2[f][p].w;
    src = (u32 *)ss_seg2_base;
    for (i = 0; i < 0x240 / 4; i++) {
        dst[i] = src[i];
    }
    p88 = (u32 *)&character_change_array[p].unk88[f];
    p8 = (u32 *)&character_change_array[p].unk8[f];
    for (i = 0; i < 0x40 / 4; i++) {
        dst[(0x000 / 4) + i] = p88[i];
        dst[(0x200 / 4) + i] = p8[i];
    }
    gSPSegment(dl++, 0x02, osVirtualToPhysical(dst));
    return dl;
}

Gfx *func_global_asm_8062BF24(Gfx *, Struct805FD088 *);
Gfx *func_global_asm_8068C20C(Gfx *, u8);
Struct80750948 *func_global_asm_806C7C94(u8);
Gfx *func_global_asm_80701CA0(Gfx *);
Gfx *func_global_asm_80714060(Gfx *);
Gfx *func_global_asm_806FAB20(Gfx *);
Gfx *func_global_asm_80709344(Gfx *);
Gfx *func_global_asm_805FCFD8(Gfx *);
Gfx *func_global_asm_805FE398(Gfx *);
Gfx *func_global_asm_805FE4D4(Gfx *);
Gfx *func_global_asm_80704960(Gfx *);
Gfx *func_global_asm_807007B8(Gfx *);
Gfx *func_global_asm_80629300(Gfx *);
Gfx *func_global_asm_8062A844(Gfx *);
Gfx *func_global_asm_8062CA0C(Gfx *dl, f32 arg1, f32 arg2, f32 arg3);
void func_global_asm_80722280(void);
void func_global_asm_8068C0B4(void);
void func_global_asm_806FBC34(void);
f32 func_global_asm_8062A850(void);
int func_global_asm_80714464(void);

extern u8 D_global_asm_8074447C;
extern u8 D_global_asm_80744480;
extern u8 D_global_asm_80744484;
extern u8 D_global_asm_80744488;
extern u8 D_global_asm_8074448C;
extern s16 D_global_asm_80744490;
extern s16 D_global_asm_80744494;
extern s16 D_global_asm_80744498;
extern s16 D_global_asm_8074449C;
extern s16 D_global_asm_807444A0;
extern s16 D_global_asm_807444A4;
extern s16 D_global_asm_807444A8;
extern s16 D_global_asm_807444AC;
extern s16 D_global_asm_807444B0;
extern s16 D_global_asm_807444B4;
extern f32 D_global_asm_807444B8;
extern f32 D_global_asm_807444BC;
extern f32 D_global_asm_807444C4;
extern f32 D_global_asm_807444C8;
extern u8 D_global_asm_807467E4;
extern u8 D_global_asm_80750AB8;
extern void *D_global_asm_8076A060;
extern u16 D_global_asm_8076A09C;
extern u8 D_global_asm_8076A0B1;
extern u8 D_global_asm_8076A0B3;
extern Gfx* D_global_asm_8076A050[];
extern u8 D_global_asm_807444FC;
extern void *D_global_asm_8076A080;
extern Gfx **D_1000090;
extern void set_sprite_interpolation_state(void);

/* @recomp: Splitscreen - Adventure HUD and full-screen dialogue (2026-10-29). Both are drawn or
 * applied from func_global_asm_805FD088 below; neither does anything outside Adventure with
 * cc_number_of_players >= 2, so single player and Kong Battle are untouched. */
extern u8 D_global_asm_80750AB4;
extern Mtx D_global_asm_807FDAC0;
extern u8 D_global_asm_807501E0;
extern Actor *D_global_asm_807F5D0C;
extern u16 D_global_asm_807F5CF4;    /* running cutscene's flags (playCutscene arg2), 0 when none */
extern s16 D_global_asm_807476F4;    /* running cutscene's index (after jumps) */
extern Actor *ss_cs_cam;  /* patches_interpolation.c - Tag Barrel cutscene scope */
extern Actor *ss_cs_ctrl;
extern int gameIsInAdventureMode(void);
extern void *getPointerTableFile(enum pointertable_e pointerTableIndex, s32 fileIndex, u8 arg2, u8 arg3);
extern Gfx *func_global_asm_806A4284(Gfx *dl, Actor *arg1);

/* @recomp: Splitscreen - "Adventure splitscreen", the one test every Adventure-only splitscreen
 * feature here uses (HUD, full-screen dialogue, widescreen tiles, personal pause). Two or more
 * players and Adventure game mode is NOT enough on its own: Kong Battle arenas also run in
 * GAME_MODE_ADVENTURE (see splitscreen_decide_player_count in the mod), and Kong Battle is the
 * working baseline that must stay untouched. Its four arena maps are the ones the multiplayer
 * overlay's table lists (D_multiplayer_80026FA4, multiplayer/code_0.c:102-143). */
int ss_adventure_splitscreen(void) {
    if ((cc_number_of_players < 2) || !gameIsInAdventureMode() || (character_change_array == NULL)) {
        return FALSE;
    }
    switch (current_map) {
        case MAP_KONG_BATTLE_BATTLE_ARENA:
        case MAP_KONG_BATTLE_ARENA_1:
        case MAP_KONG_BATTLE_ARENA_2:
        case MAP_KONG_BATTLE_ARENA_3:
            return FALSE;
        default:
            return TRUE;
    }
}

/* @recomp: Splitscreen - weapons in Adventure co-op (2026-11-01).
 *
 * User: "I can't take my gun in multiplayer mode." The log agreed: no player's ammo went down
 * once all session.
 *
 * func_global_asm_80714608(arg0) is Kong Battle's "is this that kind of match" test:
 * `cc_number_of_players >= 2 && arg0 == D_global_asm_807552E4.unk0` (code_117880.c:695-697), where
 * D_global_asm_807552E4 is the Kong Battle settings block (multiplayer/code_0.c reads its mode,
 * win condition and limits from it). Called with 0 it means "a no-weapons battle", and 19 sites
 * consult it - every gun draw (code_E4090.c:1599/1620/1934/1945), playerCanThrowOrange, aiming,
 * damage (code_F56F0.c:298 resets the Kong's weapon), pickups (code_F9450.c:610/1037). Nothing
 * writes the block in Adventure, so it reads 0 and Adventure co-op behaved as a no-weapons Kong
 * Battle. Answer "no" in Adventure splitscreen; Kong Battle, which really sets the block, is
 * untouched. Body otherwise verbatim (matched). */
extern struct { s32 unk0; } D_global_asm_807552E4;

RECOMP_PATCH int func_global_asm_80714608(s32 arg0) {
    if (ss_adventure_splitscreen()) {
        return FALSE;
    }
    return (cc_number_of_players >= 2) && arg0 == D_global_asm_807552E4.unk0;
}

/* @recomp: Splitscreen - players 2-4 collect into the SHARED save record (2026-11-01).
 *
 * The HUD's counters for coloured bananas (0), coins (1), instrument ammo (7) and golden bananas
 * (8) point into D_global_asm_807FC950[playerIndex].character_progress[kong] (hud.c:161-162), and
 * every pickup is credited through them (changeCollectableCount(item, playerIndex, ...),
 * code_F9450.c:385-426). Only record 0 is loaded and saved, and Adventure co-op shares progress
 * through record 0 (the mod's func_global_asm_8067B100 already moves MOVES there). So a golden
 * banana collected by player 2 set its collected flag - gone from the level - while its count went
 * into an unsaved record. The pointers are repointed at record 0 by a us.toml hook at the end of
 * func_global_asm_806F833C (the HUD setup). This patch is the other half: the 75-banana medal test
 * below read the COLLECTOR's record (sp48), which with the counts in record 0 would stay at zero
 * and never award a medal for players 2-4. Body verbatim from hud.c:487-535 (matched); only the
 * record sp48 is taken from differs, and only in Adventure splitscreen. */
typedef struct {
    u16 *actual_count_pointer;
    u16 hud_count;
    u8 freeze_timer;
    u8 counter_timer;
    s32 screen_x;
    s32 screen_y;
    f32 unk_10;
    f32 unk_14;
    f32 unk_18;
    u8 unk_1c;
    u8 unk_1d;
    u8 unk_1e;
    u8 unk_1f;
    u32 hud_state;
    s32 unk_24;
    void *counter_pointer;
    u8 unk_2c;
    u8 unk_2d;
    u8 unk_2e;
    u8 unk_2f;
} SsHUDDisplay; /* layout of HUDDisplay, structs.h */
extern SsHUDDisplay *func_global_asm_806F7FD0(u8 playerIndex);
extern u16 func_global_asm_806F8EDC(s32 HUDItemIndex, s32 playerIndex);
extern s32 func_global_asm_805FEF10(s32 *flagIndex);
extern void func_global_asm_80687C48(void);
extern void func_global_asm_806F8278(u8 playerIndex);
extern s32 func_global_asm_807319D8(s32 arg0, s32 arg1, s32 arg2);
extern u8 getLevelIndex(u8 map, u8 arg1);
extern u8 D_global_asm_8076A0AB;
extern void setFlag(s16 flagIndex, u8 newValue, u8 flagType);

RECOMP_PATCH void changeCollectableCount(s32 HUDItemIndex, u8 playerIndex, s16 amount) {
    SsHUDDisplay *HUDItem;
    CharacterProgress *sp48;
    s32 maxItemCapacity;
    s32 levelIndex;
    s32 flagIndex;
    s32 amountBefore; // 38
    s32 pad;
    s32 pad2;

    /* @recomp: Splitscreen - record 0, where the counts now live (see above). */
    sp48 = &D_global_asm_807FC950[ss_adventure_splitscreen() ? 0 : playerIndex].character_progress[func_global_asm_806C8DE0(playerIndex)];
    HUDItem = func_global_asm_806F7FD0(playerIndex);
    if (((HUDItem[HUDItemIndex].unk_2d == 0) || (amount >= 0)) && (HUDItem[HUDItemIndex].unk_2c == 0)) {
        if ((HUDItemIndex != 0xA) && (HUDItemIndex != 0xC)) {
            if (((*HUDItem[HUDItemIndex].actual_count_pointer) + amount) < 0) {
                *HUDItem[HUDItemIndex].actual_count_pointer = 0;
            } else {
                *HUDItem[HUDItemIndex].actual_count_pointer += amount;
                maxItemCapacity = func_global_asm_806F8EDC(HUDItemIndex, playerIndex);
                if (maxItemCapacity < (*HUDItem[HUDItemIndex].actual_count_pointer)) {
                    *HUDItem[HUDItemIndex].actual_count_pointer = maxItemCapacity;
                }
                if ((HUDItemIndex == 8) && (func_global_asm_805FEF10(&flagIndex) != 0)) {
                    setFlag(flagIndex, TRUE, FLAG_TYPE_PERMANENT);
                }
                if ((amount > 0) && (HUDItemIndex == 0)) {
                    levelIndex = getLevelIndex(D_global_asm_8076A0AB, 1);
                    amountBefore = sp48->coloured_bananas[levelIndex] + sp48->coloured_bananas_fed_to_tns[levelIndex];
                    if ((amountBefore >= 75) && ((amountBefore - amount) < 75)) {
                        // Award banana medal
                        /* SS-INSTR BEGIN */
                        /* Krusha (index 5) is Chunky's double in Adventure co-op: 807319D8 returns -1 for
                         * kong >= 5 (code_135D30.c:595) and setFlag ignores it, so his medal went nowhere. */
                        if (ss_adventure_splitscreen() && (current_character_index[playerIndex] == 5)) {
                            setFlag(func_global_asm_807319D8(PERMFLAG_ITEM_MEDAL_JAPES_DK, levelIndex, 4), TRUE, FLAG_TYPE_PERMANENT);
                        } else
                        /* SS-INSTR END */
                        setFlag(func_global_asm_807319D8(PERMFLAG_ITEM_MEDAL_JAPES_DK, levelIndex, current_character_index[playerIndex]), TRUE, FLAG_TYPE_PERMANENT);
                        func_global_asm_80687C48();
                    }
                    if ((amountBefore == 100) && ((amountBefore - amount) < 100)) {
                        // Play 100 bananas collected jingle
                        playSong(0xAC, 1.0f);
                    }
                }
            }

            // fake match
            if (0) {
            }
        }
        if (HUDItemIndex == 8) {
            func_global_asm_806F8278(playerIndex);
        }
    }
}

/* Same layout as TempCBig in code_8F4B0.c: the text-overlay queue that
 * addActorToTextOverlayRenderArray fills during the update and func_global_asm_8068C20C drains
 * (and empties, on layer 7) during this draw. */
typedef struct {
    Gfx *(*fn)(Gfx *, Actor *);
    Actor *actor;
    u8 layer;
    s8 pad[3];
} SsTextOverlayEntry;
extern SsTextOverlayEntry D_global_asm_807FC630[];

/* --- Adventure HUD ------------------------------------------------------------------------
 *
 * Symptom (user, 2026-10-29): no life or item counts anywhere in Adventure splitscreen, while
 * Monkey Smash shows each player's melons and ammo.
 *
 * Cause. Adventure's HUD switches itself off in multiplayer at both ends: the counter pop-up
 * trigger func_global_asm_806F8BC4 (hud.c:335) is a no-op when cc_number_of_players >= 2, and the
 * drawer func_global_asm_806FAB20 (hud.c:816) returns immediately. It is one full-screen
 * sprite HUD built around player 1 (sprites picked by func_global_asm_806C8DE0(0), D_2000180),
 * so re-enabling it would only give player 1 a HUD spread over everyone's viewport.
 *
 * Monkey Smash's per-player HUD is a different drawer that lives in the MULTIPLAYER overlay
 * (func_multiplayer_80024CA4 / 800246EC, queued by the ACTOR_UNKNOWN_318 controller), which is
 * not loaded in Adventure. So this reproduces its layout here, per viewport:
 *   - health as a row of 8x8 pips, TABLE_14 HUD textures 0xB9 (2 segments) and 0xBA (1),
 *     exactly as 800246EC draws it (confirmed in RecompiledFuncs/funcs_76.c: health is the s8
 *     at PlayerProgress+0x2FB, full = health >> 1 at 0x80024920, half = health - 2*full at
 *     0x80024954). Multiplayer health is 10 segments per melon (func_global_asm_8070943C), so
 *     three melons is 15 pips = 120 px, which fits a 4P quadrant. Monkey Smash starts the row at
 *     rect.x1 - 0x30, which would run off a viewport at that length; here it starts top-left.
 *   - standard ammo bottom-left (homing ammo instead, in Monkey Smash's dark orange, while any
 *     is held) and oranges bottom-right, read through func_global_asm_806F8AD4 - the same
 *     accessor Monkey Smash uses. These are the top-level PlayerProgress fields, which are
 *     genuinely per player (changeCollectableCount writes D_global_asm_807FC950[playerIndex]).
 *     Colour/golden bananas are NOT shown: their HUD pointers aim at character_progress of
 *     record [playerIndex], but Adventure progress is forced onto record 0
 *     (func_global_asm_8067B100 in the mod), so they would read 0 for players 2-4.
 * Monkey Smash's ammo/orange ICONS are persistent 3D-sprite objects (drawSpriteAtPosition in
 * func_multiplayer_80026094), not textures, so they are not reproduced; the numbers sit where
 * Monkey Smash puts them and oranges are tinted orange to tell the two apart.
 *
 * Rectangles come from character_change_array[i].unk270 - the viewport the fork actually
 * renders (func_global_asm_8062C29C) - rather than Monkey Smash's func_global_asm_806C7C94
 * table, so the HUD follows any layout change. Text uses D_20000C0 (ortho, 4 units/px) times
 * D_global_asm_807FDAC0 (guScale 0.5, rebuilt every map load by func_global_asm_80712A40), i.e.
 * 8 units per pixel - the same pair 80024CA4 uses with its own 0.5 scale.
 *
 * Pip texels are COPIED into static buffers. The first build held the game's file-cache pointer
 * (getPointerTableFile(.., 1, 0), i.e. cached and ref-counted) and drew from it every frame. It
 * drew correctly on DK Isles and turned to green/blue noise on entering Jungle Japes (user
 * screenshot, 2026-11-01; the one ev=advhud record shows the load at m=34, before the m=7 entry),
 * so that memory is released or reused across a map change regardless of the reference held. A
 * static buffer lives in the patch image and nothing in the game can free it. */
static u16 ss_hud_pip_tex[2][64] __attribute__((aligned(8)));
static void *ss_hud_pip_full = NULL;
static void *ss_hud_pip_half = NULL;
extern s32 func_global_asm_8066B06C(s32 pointerTableIndex, s32 fileIndex);

/* Uncached synchronous load into a fresh malloc (arg3 = 1 skips the cache, as the permanent HUD
 * textures in code_100180.c:56 do), copy out, give the allocation straight back. */
static void *ss_hud_load_pip(s32 file, u16 *dst) {
    u8 *src;
    u8 *out = (u8 *)dst;
    s32 size = func_global_asm_8066B06C(TABLE_14_TEXTURES_HUD, file);
    s32 k;

    src = getPointerTableFile(TABLE_14_TEXTURES_HUD, file, 1, 1);
    recomp_printf("[SS] t=0 m=%d np=%d p=* ev=advhudtex file=%X size=%d src=%X w0=%X\n",
        (int)current_map, (int)cc_number_of_players, (u32)file, (int)size, (u32)src,
        (src != NULL) ? *(u32 *)src : 0);
    if ((src == NULL) || (size < 128)) {
        if (src != NULL) {
            func_global_asm_8061134C(src);
        }
        return NULL;
    }
    for (k = 0; k < 128; k++) {
        out[k] = src[k];
    }
    func_global_asm_8061134C(src);
    return dst;
}

static Gfx *ss_hud_pips(Gfx *dl, s16 *x, s16 y, void *tex, s32 count) {
    /* func_multiplayer_800245B0: one textured rect, count pips wide, S wraps the 8x8 tile. */
    gDPLoadTextureBlock(dl++, tex, G_IM_FMT_RGBA, G_IM_SIZ_16b, 8, 8, 0, G_TX_NOMIRROR | G_TX_WRAP, G_TX_NOMIRROR | G_TX_CLAMP, 3, 3, G_TX_NOLOD, G_TX_NOLOD);
    gSPTextureRectangle(dl++, *x << 2, y << 2, (*x + (count * 8)) << 2, (y + 8) << 2, G_TX_RENDERTILE, 0, 0, 0x0400, 0x0400);
    *x += count * 8;
    return dl;
}

static void ss_hud_itoa(u32 n, char *out) {
    char tmp[12];
    s32 len = 0;
    s32 i;
    do {
        tmp[len++] = '0' + (n % 10);
        n /= 10;
    } while (n != 0 && len < 11);
    for (i = 0; i < len; i++) {
        out[i] = tmp[len - 1 - i];
    }
    out[len] = '\0';
}

/* Widescreen anchoring (2026-11-01). With the tiles widened (G_EX_ORIGIN_TILED, see
 * func_global_asm_8062C29C), a tile edge at x = 0 is the window's left edge, x = W its right
 * edge, and x = W/2 the window's centre line - the only three places a 2-4 player tiling puts a
 * vertical edge. Each HUD element is anchored to the edge it hugs, so it stays at that edge of
 * its widened tile instead of where 4:3 would put it (user: "it doesn't place ammo and health
 * at the edges of the widescreen like it should"). The offset cancels the origin's own shift
 * (RDP::movedFromOrigin adds origin * W / RIGHT), exactly as alignHUDGameplay does for
 * LEFT/RIGHT, including its UI-margin pillar; CENTER is the same with no margin. */
static void ss_hud_edge(s16 edge_x, u32 *origin, s32 *off) {
    s32 w = D_global_asm_80744490;
    s32 pillar = recomp_get_ui_pillar();

    if (edge_x <= 0) {
        *origin = G_EX_ORIGIN_LEFT;
        *off = -pillar * 4;
    } else if (edge_x >= w) {
        *origin = G_EX_ORIGIN_RIGHT;
        *off = -(w - pillar) * 4;
    } else {
        *origin = G_EX_ORIGIN_CENTER;
        *off = -(w / 2) * 4;
    }
}

static Gfx *ss_hud_anchor(Gfx *dl, s16 edge_x) {
    u32 origin;
    s32 off;

    ss_hud_edge(edge_x, &origin, &off);
    gEXSetRectAlign(dl++, origin, origin, off, 0, off, 0);
    gEXSetViewportAlign(dl++, origin, off, 0);
    return dl;
}

/* A rect spanning a whole widened tile: its left edge anchored to x0's edge, its right to x1's. */
static Gfx *ss_hud_anchor_span(Gfx *dl, s16 x0, s16 x1) {
    u32 lorigin, rorigin;
    s32 loff, roff;

    ss_hud_edge(x0, &lorigin, &loff);
    ss_hud_edge(x1, &rorigin, &roff);
    gEXSetRectAlign(dl++, lorigin, rorigin, loff, 0, roff, 0);
    return dl;
}

static Gfx *ss_hud_anchor_end(Gfx *dl) {
    gEXSetRectAlign(dl++, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
    gEXSetViewportAlign(dl++, G_EX_ORIGIN_NONE, 0, 0);
    return dl;
}

/* @recomp: Splitscreen - black backdrop for a Tag Barrel occupant's WHOLE widened tile
 * (2026-11-01). Called from func_global_asm_8062C29C (patches_main.c) before that viewport is set.
 *
 * Symptom (user, 3P, two screenshots): the occupant's quarter shows the Kong-select in the old
 * 4:3 part, and "parts outside the 4:3 ratio portion get glitchy". In the barrel the map itself
 * is switched off for the occupant (vanilla: func_global_asm_806833DC clears
 * global_properties_bitfield 0x30030; ss_viewport_draw_flags keeps that live for the occupant
 * only), so the tile's colour comes from nothing but its backdrop - and every backdrop the game
 * draws is a rectangle in the tile's own 4:3 coordinates (unk270; the default case of the
 * skybox manager func_global_asm_80707980 fills exactly that), which RT64 does not widen. In
 * normal play the world covers the widened margins so that never shows; with the world off,
 * they keep whatever the framebuffer held. So this fills the whole widened tile black first,
 * anchored at its edges like the knocked-out tile in ss_adventure_hud (the same proven span).
 * Leaves the scissor and align for the caller to re-establish (it sets both right after). */
Gfx *ss_barrel_backdrop(Gfx *dl, u8 p) {
    s16 x0 = character_change_array[p].unk270[0];
    s16 y0 = character_change_array[p].unk270[1];
    s16 x1 = character_change_array[p].unk270[2];
    s16 y1 = character_change_array[p].unk270[3];

    gDPPipeSync(dl++);
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, D_global_asm_80744494);
    gDPSetCycleType(dl++, G_CYC_1CYCLE);
    gDPSetRenderMode(dl++, G_RM_OPA_SURF, G_RM_OPA_SURF2);
    gDPSetCombineMode(dl++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);
    dl = ss_hud_anchor_span(dl, x0, x1);
    gDPFillRectangle(dl++, x0, y0, x1, y1);
    dl = ss_hud_anchor_end(dl);
    gDPPipeSync(dl++);
    return dl;
}

/* @recomp: Splitscreen - the span anchoring above, for rectangles drawn outside this file
 * (2026-11-28; first user: the per-player underwater tint in patches_main.c). Call begin right
 * before a rectangle in tile coordinates x0..x1: it opens the scissor to the whole window and
 * anchors the rectangle's edges to the widened tile's edges, so RT64 stretches it across the tile
 * instead of mapping it into the 4:3 band. Call end right after. end also resets the viewport
 * alignment to NONE, so use these only outside the viewport loop, or re-assert TILED after. */
Gfx *ss_tile_span_begin(Gfx *dl, s16 x0, s16 x1) {
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, D_global_asm_80744494);
    return ss_hud_anchor_span(dl, x0, x1);
}
Gfx *ss_tile_span_end(Gfx *dl) {
    return ss_hud_anchor_end(dl);
}

static u8 ss_hud_alpha(s32 i) {
    /* 800246EC: a player with unk2EA set (respawning/fading) fades with its shadow. */
    CharacterChange *cc = &character_change_array[i];
    if (cc->unk2EA && cc->playerPointer != NULL) {
        return (cc->playerPointer->shadow_opacity > 0xFF) ? 0xFF : cc->playerPointer->shadow_opacity;
    }
    return 0xFF;
}

/* --- Personal pause (2026-11-01) ------------------------------------------------------------
 *
 * User: "When you hit start in adventure multiplayer, it should pause just your screen so that
 * one person could go through game totals etc without interrupting the other players. If they
 * hit quit, it should just exit that controller, and make it go from 3 player down to 2, then
 * 2-player down to 1, then the last person has to hit exit to close out to the main menu."
 *
 * Vanilla co-op Start (func_global_asm_806E6234, code_E4090.c:2001-2011, run in the pressing
 * player's own tick) sets global_properties_bitfield bit 1, which func_global_asm_805FC668 turns
 * into a whole-game freeze plus the cut-down "mystery" menu (Return / Quit Game). The full
 * Adventure menu (totals, Save) is a single-player carousel that crashed when forced into
 * co-op (splitscreen_main.c, #if 0), and it is full-screen and global by construction.
 *
 * So co-op Start now opens a small menu of our own in that player's viewport, and freezes only
 * that player, with the game's own per-player input kill switch: PaaD->unk1F4 & 0x20 makes
 * handleInputsForControlState zero that player's buttons and stick (code_E4090.c:184-200).
 * Everyone else keeps playing. The menu reads the player's RAW pad
 * (character_change_array[i].unk294, which func_global_asm_8067B100 hands the input handler),
 * with its own edge detection, since the processed input is the thing being zeroed.
 *   RESUME       - close.
 *   GAME TOTALS  - the counts the vanilla pause carousel computes (code_ACDC0.c:655-695).
 *   SAVE GAME    - func_global_asm_8060DEC8 (saveTheGame; the mod's patch saves shared record 0).
 *   LEAVE GAME   - confirm, then recomp_splitscreen_leave(i) benches that controller in the host
 *                  and the current map is reloaded (func_global_asm_805FF378) with one player
 *                  fewer; the mod restores everybody else's position and Kong. From two players
 *                  this leaves one, who has the normal single-player pause with Exit.
 * Logic runs once per frame from the game update (ss_pause_update, called from the
 * func_global_asm_8068A508 patch) because LEAVE requests a map change; drawing is in
 * ss_adventure_hud. Logged as ev=pause. */
#define SS_PAD_A      0x8000
#define SS_PAD_B      0x4000
#define SS_PAD_START  0x1000
#define SS_PAD_DUP    0x0800
#define SS_PAD_DDOWN  0x0400
#define SS_PAD_DLEFT  0x0200
#define SS_PAD_DRIGHT 0x0100
#define SS_PAUSE_FREEZE_BIT 0x20
/* playSound arguments the single-player pause menu uses for its save confirmation, the DK "OK":
 * func_global_asm_806A8158 at 0x806A887C-94 (RecompiledFuncs) - sound 0x23C, volume 0x7FFF,
 * 0x427C0000 = 63.0f, 1.0f, 0, 0. */
#define SS_SAVE_OK_SOUND 0x23C

/* 2026-11-01 (user): "the start menu in singleplayer adventure mode allows you to see golden
 * bananas, and see total bananas per-kong etc. That should be replicated in multiplayer mode so
 * that you can see all relevant totals." The single-player pause (func_global_asm_806AA304,
 * patched above) shows three views besides the totals - the current Kong in this level, every
 * Kong in this level, and the whole game - so the co-op menu has the same three, read from the
 * shared save (record 0, which Adventure co-op forces for character progress) plus this player's
 * own Kong and consumables. Each view is split into sub-pages of at most six lines, flipped with
 * Left/Right, so it fits a 4-player quarter. */
enum { SS_PAGE_MAIN, SS_PAGE_KONG, SS_PAGE_LEVEL, SS_PAGE_TOTALS, SS_PAGE_LEAVE };
enum { SS_ITEM_RESUME, SS_ITEM_KONG, SS_ITEM_LEVEL, SS_ITEM_TOTALS, SS_ITEM_SAVE, SS_ITEM_LEAVE, SS_ITEM_COUNT };
static const u8 ss_page_subs[] = { 1, 2, 2, 3, 1 };

typedef struct {
    u8 open;
    u8 froze;
    u8 page;
    u8 sub;
    u8 cursor;
    u16 prev;
    s8 prev_dir;
    s8 prev_hdir;
    u8 saved_timer;
} SsPause;

static SsPause ss_pause[4];
static Maps ss_pause_map = (Maps)-1;
static Actor *ss_pause_actor[4];

extern void func_global_asm_8060DEC8(void);
extern void func_global_asm_805FF378(Maps nextMap, s32 nextExit);
extern u8 isFlagSet(s16 flagIndex, u8 flagType);
extern s32 countSetFlags(s32 startIndex, s32 length, u8 flagType);
extern u16 D_global_asm_80744710[];
/* D_global_asm_807505B8 (crown flags) is declared u16[] earlier in this file; vanilla tests it as s16. */
extern int gameIsInDKTVMode(void);
DECLARE_FUNC(s32, recomp_splitscreen_leave, s32);

static void ss_pause_set_freeze(s32 i, u8 on) {
    Actor *pl = character_change_array[i].playerPointer;
    if (pl == NULL) {
        return;
    }
    if (on) {
        pl->PaaD->unk1F4 |= SS_PAUSE_FREEZE_BIT;
        ss_pause[i].froze = 1;
    } else if (ss_pause[i].froze) {
        pl->PaaD->unk1F4 &= ~SS_PAUSE_FREEZE_BIT;
        ss_pause[i].froze = 0;
    }
}

static void ss_pause_close(s32 i, const char *why) {
    if (!ss_pause[i].open) {
        return;
    }
    ss_pause_set_freeze(i, 0);
    ss_pause[i].open = 0;
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=pause on=0 why=%s\n",
        (int)current_map, (int)cc_number_of_players, (int)i, why);
}

/* Called from the patched Start handler, in the pressing player's own tick. */
static void ss_pause_open(s32 i) {
    if ((i < 0) || (i >= 4) || ss_pause[i].open) {
        return;
    }
    ss_pause[i].open = 1;
    ss_pause[i].page = SS_PAGE_MAIN;
    ss_pause[i].cursor = SS_ITEM_RESUME;
    ss_pause[i].prev = 0xFFFF; /* the Start that opened it must not also close it */
    ss_pause[i].sub = 0;
    ss_pause[i].prev_hdir = 0;
    ss_pause[i].prev_dir = 0;
    ss_pause[i].saved_timer = 0;
    ss_pause_actor[i] = character_change_array[i].playerPointer;
    ss_pause_set_freeze(i, 1);
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=pause on=1\n",
        (int)current_map, (int)cc_number_of_players, (int)i);
}

static void ss_pause_close_all(const char *why) {
    s32 i;
    for (i = 0; i < 4; i++) {
        ss_pause_close(i, why);
    }
}

/* Is an actor of this type loaded (any state)? Scans the loaded-actor list D_global_asm_807FB930
 * (GlobalASMStruct53, variables.h; count D_global_asm_807FBB34). */
typedef struct { Actor *unk0; s32 unk4; } SsActorSlot; /* GlobalASMStruct53 (variables.h) */
extern SsActorSlot D_global_asm_807FB930[];
extern u16 D_global_asm_807FBB34;

static Actor *ss_find_actor_of_type(s32 type) {
    u16 i;
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        Actor *a = D_global_asm_807FB930[i].unk0;
        if ((a != NULL) && (a->unk58 == type)) {
            return a;
        }
    }
    return NULL;
}

/* The "Try Again?" prompt a lost bonus game ends in (2026-12-19). Losing puts player 1 in control
 * state 0x73 (setAction 0x43 -> func_global_asm_806EFDFC), whose handler 806D1F28 spawns
 * ACTOR_TRY_AGAIN_DIALOG through func_global_asm_806ACC00 90 frames later (unk23C = 0x5A); the
 * dialog then waits for A (reload the game) or B (back to the level) - code_ACDC0.c:738-785. In
 * co-op it comes up only once every player is out, so every tile is black: and the black is
 * painted by ss_adventure_hud AFTER the text-overlay layers the dialog draws on (5), so it was
 * hidden under it, and it read player 1's pad alone (D_global_asm_807ECD58; the us.toml hook at
 * 0x806ACDCC now ORs in everyone's). Measured: autotest bonus_lose, 4P, sat on Mad Maze Maul for
 * 1800 ticks with player 1 in 0x73 and nothing on screen to answer. While it is up the view goes
 * full-screen (ss_fs_update, which also skips the HUD and its black) and personal pause menus
 * close, so a B meant for a menu cannot answer the prompt. */
static u8 ss_try_again_up(void) {
    return ss_adventure_splitscreen() && (ss_find_actor_of_type(ACTOR_TRY_AGAIN_DIALOG) != NULL);
}

static void ss_respawn_track(u8 new_map); /* co-op respawn points, defined below */

/* Once per frame, from the game update. */
static void ss_relay_frame(u8 new_map); /* minigame relay bookkeeping, further down */
static void ss_blast_frame(u8 new_map); /* co-op Baboon Blast, further down */
static void ss_carry_frame(u8 new_map); /* Kongs carry Kongs, further down */

/* Set while a map load is pending (D_global_asm_8076A0B1 bit 1, see ss_pause_update). */
static u8 ss_pause_load_seen;

void ss_pause_update(void) {
    s32 i;
    OSContPad *pad;
    u16 btn, pressed;
    s8 dir, hdir;

    u8 new_map = FALSE;
    u8 reloaded = FALSE;

    /* A reload of the SAME map is a new map too (2026-12-19). current_map alone misses it, so
     * knock-outs (ss_out) survived "Try Again" - every player back on the fresh map frozen and
     * black. Bit 1 of D_global_asm_8076A0B1 is the pending map load: set by the request
     * (func_global_asm_805FF378, code_3C10.c:368) and cleared at the very end of the load itself
     * (D_global_asm_8076A0B1 ^= 1, code_450.c:1132), so its falling edge is the first update of
     * the freshly loaded map, whichever map that is. ss_fs_update latches it as well, for
     * requests made while the game is frozen and this update does not run. */
    if (D_global_asm_8076A0B1 & 1) {
        ss_pause_load_seen = 1;
    } else if (ss_pause_load_seen) {
        ss_pause_load_seen = 0;
        reloaded = TRUE;
    }

    if ((current_map != ss_pause_map) || reloaded) {
        /* A new map rebuilt every player Actor: nothing of ours is left frozen. */
        for (i = 0; i < 4; i++) {
            ss_pause[i].open = 0;
            ss_pause[i].froze = 0;
        }
        ss_pause_map = current_map;
        new_map = TRUE;
    }
    /* Before the single-player early-out below: the relay runs on single-player detours. */
    ss_relay_frame(new_map);
    if (ss_adventure_splitscreen()) {
        ss_respawn_track(new_map);
        ss_blast_frame(new_map);
    }
    ss_carry_frame(new_map); /* also outside Adventure split: lets go of a Kong still held */
    if (!ss_adventure_splitscreen() || (is_cutscene_active == 1) || ss_try_again_up()) {
        ss_pause_close_all(!ss_adventure_splitscreen() ? "mode" : (is_cutscene_active == 1) ? "cutscene" : "tryagain");
        return;
    }
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        if (!ss_pause[i].open) {
            continue;
        }
        if (character_change_array[i].playerPointer != ss_pause_actor[i]) {
            ss_pause_close(i, "actor");
            continue;
        }
        ss_pause_set_freeze(i, 1); /* re-assert: something else may clear the bit */
        if (ss_pause[i].saved_timer != 0) {
            ss_pause[i].saved_timer--;
        }
        pad = character_change_array[i].unk294;
        if (pad == NULL) {
            continue;
        }
        btn = pad->button;
        pressed = btn & ~ss_pause[i].prev;
        ss_pause[i].prev = btn;
        dir = 0;
        if ((btn & SS_PAD_DUP) || (pad->stick_y > 40)) {
            dir = -1;
        } else if ((btn & SS_PAD_DDOWN) || (pad->stick_y < -40)) {
            dir = 1;
        }
        hdir = 0;
        if ((btn & SS_PAD_DLEFT) || (pad->stick_x < -40)) {
            hdir = -1;
        } else if ((btn & SS_PAD_DRIGHT) || (pad->stick_x > 40)) {
            hdir = 1;
        }

        switch (ss_pause[i].page) {
            case SS_PAGE_MAIN:
                if ((dir != 0) && (dir != ss_pause[i].prev_dir)) {
                    ss_pause[i].cursor = (ss_pause[i].cursor + SS_ITEM_COUNT + dir) % SS_ITEM_COUNT;
                }
                if (pressed & (SS_PAD_START | SS_PAD_B)) {
                    ss_pause_close(i, "resume");
                } else if (pressed & SS_PAD_A) {
                    ss_pause[i].sub = 0;
                    switch (ss_pause[i].cursor) {
                        case SS_ITEM_RESUME:
                            ss_pause_close(i, "resume");
                            break;
                        case SS_ITEM_KONG:
                            ss_pause[i].page = SS_PAGE_KONG;
                            break;
                        case SS_ITEM_LEVEL:
                            ss_pause[i].page = SS_PAGE_LEVEL;
                            break;
                        case SS_ITEM_TOTALS:
                            ss_pause[i].page = SS_PAGE_TOTALS;
                            break;
                        case SS_ITEM_SAVE:
                            func_global_asm_8060DEC8();
                            playSound(SS_SAVE_OK_SOUND, 0x7FFF, 63.0f, 1.0f, 0, 0);
                            ss_pause[i].saved_timer = 90;
                            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=pause save=1\n",
                                (int)current_map, (int)cc_number_of_players, (int)i);
                            break;
                        case SS_ITEM_LEAVE:
                            ss_pause[i].page = SS_PAGE_LEAVE;
                            break;
                    }
                }
                break;
            case SS_PAGE_KONG:
            case SS_PAGE_LEVEL:
            case SS_PAGE_TOTALS:
                if ((hdir != 0) && (hdir != ss_pause[i].prev_hdir)) {
                    u8 n = ss_page_subs[ss_pause[i].page];
                    ss_pause[i].sub = (ss_pause[i].sub + n + hdir) % n;
                }
                if (pressed & (SS_PAD_A | SS_PAD_B | SS_PAD_START)) {
                    ss_pause[i].page = SS_PAGE_MAIN;
                }
                break;
            case SS_PAGE_LEAVE:
                if (pressed & SS_PAD_A) {
                    s32 ok = recomp_splitscreen_leave(i);
                    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=pause leave=%d\n",
                        (int)current_map, (int)cc_number_of_players, (int)i, (int)ok);
                    ss_pause_close_all("leave");
                    if (ok) {
                        func_global_asm_805FF378(current_map, 0);
                    }
                    return;
                } else if (pressed & (SS_PAD_B | SS_PAD_START)) {
                    ss_pause[i].page = SS_PAGE_MAIN;
                }
                break;
        }
        ss_pause[i].prev_dir = dir;
        ss_pause[i].prev_hdir = hdir;
    }
}

static void ss_pause_line(char *out, const char *label, s32 value) {
    char num[12];
    s32 n = 0;
    s32 k = 0;

    while (label[n] != '\0') {
        out[n] = label[n];
        n++;
    }
    out[n++] = ' ';
    ss_hud_itoa((value < 0) ? 0 : (u32)value, num);
    while (num[k] != '\0') {
        out[n++] = num[k++];
    }
    out[n] = '\0';
}

static void ss_pause_cat(char *out, const char *a, const char *b) {
    s32 n = 0;
    s32 k = 0;

    while (a[k] != '\0') {
        out[n++] = a[k++];
    }
    out[n++] = ' ';
    k = 0;
    while (b[k] != '\0') {
        out[n++] = b[k++];
    }
    out[n] = '\0';
}

static Gfx *ss_pause_text(Gfx *dl, s16 x0, s16 x, s16 y, const char *s, u8 hi) {
    if (hi) {
        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xD0, 0x20, 0xFF);
    } else {
        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
    }
    dl = ss_hud_anchor(dl, x0);
    dl = printStyledText(dl, 1, x * 8, y * 8, (u8 *)s, 4);
    dl = ss_hud_anchor_end(dl);
    return dl;
}

static Gfx *ss_pause_draw(Gfx *dl, s32 i) {
    static const char *items[SS_ITEM_COUNT] = { "RESUME", "MY KONG", "THIS LEVEL", "GAME TOTALS", "SAVE GAME", "LEAVE GAME" };
    static const char *kongs[5] = { "DK", "DIDDY", "LANKY", "TINY", "CHUNKY" };
    static const char *levels[8] = { "JAPES", "AZTEC", "FACTORY", "GALLEON", "FOREST", "CAVES", "CASTLE", "ISLES" };
    char line[40];
    char num[12];
    s16 x0 = character_change_array[i].unk270[0];
    s16 y0 = character_change_array[i].unk270[1];
    s16 x1 = character_change_array[i].unk270[2];
    s16 y1 = character_change_array[i].unk270[3];
    s16 tx = x0 + 14;
    s16 lh = (s16)(func_global_asm_806FD894(1) * 0.5f) + 3;
    s16 y = y0 + 6;
    s32 k, gb, keys, crowns;
    /* The player's own Kong (character progress is the shared record 0 in Adventure co-op) and
     * level index as the HUD computes it (hud.c:151; Isles areas fold to 7). */
    u8 kong = current_character_index[i];
    /* Krusha (index 5, 2026-11-27) is Chunky's double: his page shows Chunky's record, medal and
     * blueprint under his own name. */
    u8 pk = (kong == 5) ? 4 : kong;
    u8 lvl = getLevelIndex(D_global_asm_8076A0AB, TRUE);
    CharacterProgress *cp = &D_global_asm_807FC950[0].character_progress[(pk < 5) ? pk : 0];
    PlayerProgress *pp = &D_global_asm_807FC950[i];
    const char *lname = (lvl < 8) ? levels[lvl] : "LEVEL";

    /* Dim the whole tile. */
    gDPPipeSync(dl++);
    gDPSetCycleType(dl++, G_CYC_1CYCLE);
    gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetCombineMode(dl++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xB0);
    dl = ss_hud_anchor_span(dl, x0, x1);
    gDPFillRectangle(dl++, x0, y0, x1, y1);
    dl = ss_hud_anchor_end(dl);

    /* Text state as in ss_adventure_hud. */
    gDPPipeSync(dl++);
    gSPDisplayList(dl++, &D_1000118);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, &D_global_asm_807FDAC0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gDPPipeSync(dl++);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);

    /* Sub-page indicator, top right of the tile, for the multi-page views. */
    if ((ss_pause[i].page != SS_PAGE_MAIN) && (ss_page_subs[ss_pause[i].page] > 1)) {
        s16 ix;
        ss_hud_itoa(ss_pause[i].sub + 1, line);
        k = 0;
        while (line[k] != '\0') {
            k++;
        }
        line[k++] = '/';
        ss_hud_itoa(ss_page_subs[ss_pause[i].page], num);
        {
            s32 m = 0;
            while (num[m] != '\0') {
                line[k++] = num[m++];
            }
        }
        line[k] = '\0';
        ix = x1 - (s16)((getCenterOfString(1, (u8 *)line) + 8) * 0.5f) - 6;
        gDPSetPrimColor(dl++, 0, 0, 0xA0, 0xA0, 0xA0, 0xFF);
        dl = ss_hud_anchor(dl, x1);
        dl = printStyledText(dl, 1, ix * 8, y * 8, (u8 *)line, 4);
        dl = ss_hud_anchor_end(dl);
    }

    switch (ss_pause[i].page) {
        case SS_PAGE_MAIN:
            for (k = 0; k < SS_ITEM_COUNT; k++) {
                const char *label = items[k];
                if ((k == SS_ITEM_SAVE) && (ss_pause[i].saved_timer != 0)) {
                    label = "SAVED";
                }
                dl = ss_pause_text(dl, x0, tx, y, label, k == ss_pause[i].cursor);
                y += lh;
            }
            break;
        case SS_PAGE_KONG:
            /* The single-player pause's first view (func_global_asm_806AA304 case 0/1). */
            dl = ss_pause_text(dl, x0, tx, y, (kong == 5) ? "KRUSHA" : ((kong < 5) ? kongs[kong] : "KONG"), TRUE); y += lh;
            if (ss_pause[i].sub == 0) {
                ss_pause_line(line, "BANANAS", (lvl < 8) ? (cp->coloured_bananas[lvl] + cp->coloured_bananas_fed_to_tns[lvl]) : 0);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "GOLDEN", (lvl < 14) ? cp->golden_bananas[lvl] : 0);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "COINS", cp->coins);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_cat(line, "MEDAL", ((lvl < 8) && (pk < 5) && isFlagSet(func_global_asm_807319D8(PERMFLAG_ITEM_MEDAL_JAPES_DK, lvl, pk), FLAG_TYPE_PERMANENT)) ? "YES" : "NO");
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_cat(line, "BLUEPRINT", ((lvl < 8) && (pk < 5) && isFlagSet(func_global_asm_807319D8(PERMFLAG_ITEM_BLUEPRINT_JAPES_DK, lvl, pk), FLAG_TYPE_PERMANENT)) ? "YES" : "NO");
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE);
            } else {
                ss_pause_line(line, "AMMO", pp->homingAmmo ? pp->homingAmmo : pp->standardAmmo);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "ORANGES", pp->oranges);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "CRYSTALS", pp->crystals / 150);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "FILM", pp->film);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "MUSIC", cp->instrument_ammo);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE);
            }
            break;
        case SS_PAGE_LEVEL:
            /* Every Kong in this level (func_global_asm_806AA304 case 2): coloured bananas
             * (including those fed to Troff 'n' Scoff) on one page, golden on the next. */
            ss_pause_cat(line, lname, (ss_pause[i].sub == 0) ? "BANANAS" : "GOLDEN");
            dl = ss_pause_text(dl, x0, tx, y, line, TRUE); y += lh;
            for (k = 0; k < 5; k++) {
                CharacterProgress *kp = &D_global_asm_807FC950[0].character_progress[k];
                s32 v = 0;
                if (ss_pause[i].sub == 0) {
                    v = (lvl < 8) ? (kp->coloured_bananas[lvl] + kp->coloured_bananas_fed_to_tns[lvl]) : 0;
                } else {
                    v = (lvl < 14) ? kp->golden_bananas[lvl] : 0;
                }
                ss_pause_line(line, kongs[k], v);
                dl = ss_pause_text(dl, x0, tx, y, line, k == pk);
                y += lh;
            }
            break;
        case SS_PAGE_TOTALS:
            if (ss_pause[i].sub == 0) {
                /* As the single-player pause computes them (code_ACDC0.c:655-695). */
                gb = 0;
                for (k = 0; k < 5; k++) {
                    s32 l;
                    for (l = 0; l < 14; l++) {
                        gb += D_global_asm_807FC950[0].character_progress[k].golden_bananas[l];
                    }
                }
                keys = 0;
                for (k = 0; k < 8; k++) {
                    if (isFlagSet(D_global_asm_80744710[k], FLAG_TYPE_PERMANENT)) {
                        keys++;
                    }
                }
                crowns = 0;
                for (k = 0; k < 10; k++) {
                    if (((s16)D_global_asm_807505B8[k] >= 0) && isFlagSet((s16)D_global_asm_807505B8[k], FLAG_TYPE_PERMANENT)) {
                        crowns++;
                    }
                }
                ss_pause_line(line, "GOLDEN", gb);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "MEDALS", countSetFlags(PERMFLAG_ITEM_MEDAL_JAPES_DK, 40, FLAG_TYPE_PERMANENT));
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "CROWNS", crowns);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "FAIRIES", countSetFlags(PERMFLAG_ITEM_FAIRY_JAPES_POOL, 20, FLAG_TYPE_PERMANENT));
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "KEYS", keys);
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE); y += lh;
                ss_pause_line(line, "BLUEPRINTS", countSetFlags(PERMFLAG_ITEM_GB_JAPES_BLUEPRINT_DK, 40, FLAG_TYPE_PERMANENT));
                dl = ss_pause_text(dl, x0, tx, y, line, FALSE);
            } else {
                /* Golden bananas per level, all five Kongs. */
                s32 first = (ss_pause[i].sub == 1) ? 0 : 5;
                s32 last = (ss_pause[i].sub == 1) ? 5 : 8;
                dl = ss_pause_text(dl, x0, tx, y, "GOLDEN BY LEVEL", TRUE); y += lh;
                for (k = first; k < last; k++) {
                    s32 kk;
                    gb = 0;
                    for (kk = 0; kk < 5; kk++) {
                        gb += D_global_asm_807FC950[0].character_progress[kk].golden_bananas[k];
                    }
                    ss_pause_line(line, levels[k], gb);
                    dl = ss_pause_text(dl, x0, tx, y, line, k == lvl);
                    y += lh;
                }
                if (ss_pause[i].sub == 2) {
                    ss_pause_line(line, "COINS", isFlagSet(PERMFLAG_ITEM_NINTENDO_COIN, FLAG_TYPE_PERMANENT) + isFlagSet(PERMFLAG_ITEM_RAREWARE_COIN, FLAG_TYPE_PERMANENT));
                    dl = ss_pause_text(dl, x0, tx, y, line, FALSE);
                }
            }
            break;
        case SS_PAGE_LEAVE:
            dl = ss_pause_text(dl, x0, tx, y, "LEAVE GAME", TRUE); y += lh + 4;
            dl = ss_pause_text(dl, x0, tx, y, "A  YES", FALSE); y += lh;
            dl = ss_pause_text(dl, x0, tx, y, "B  NO", FALSE);
            break;
    }
    gDPPipeSync(dl++);
    return dl;
}

/* --- Co-op death and respawn (2026-11-01) --------------------------------------------------
 *
 * User's rule: a player who loses all their melons "revives at the last tag barrel, or level
 * entrance if they haven't been in one yet", without interrupting anyone else. (Minigames and boss
 * fights - black screen until everyone dies or the rest win - belong with all-player minigames;
 * today those are single-player detours, so nobody else is there.)
 *
 * What happened instead: every co-op death went through KONG BATTLE code. The end of the death
 * sequence, func_global_asm_80712830 (code_114270.c:528-529), and the fall-out-of-the-level path
 * (code_CEAE0.c:590-603) both call func_multiplayer_80026D40 whenever cc_number_of_players >= 2, and
 * the recompiler compiles overlay calls as DIRECT calls to the recompiled function
 * (RecompiledFuncs: `func_multiplayer_80026B0C(rdram, ctx)` at 0x80708D14), so Kong Battle's code
 * really runs in Adventure, overlay loaded or not. It respawned the player at whichever of exits
 * 0-3 was farthest from everyone else (func_multiplayer_80026BD8). Its neighbours ran too: match
 * scoring on death (80026B0C, via func_global_asm_80708C24), a hit tally (80026E20, via
 * func_global_asm_806C9974), and a crowd-noise flag (800268C0) that writes D_multiplayer_80026F70 -
 * an address inside whatever overlay is loaded there in Adventure (.critter). Those last calls are
 * gated on D_global_asm_807FBB64 & 0x04000000, which the mod SETS to enable Adventure splitscreen.
 *
 * The overlay functions themselves are patched (as patches_ui.c already does for bonus, race and
 * boss overlay functions), so every caller is covered: in Adventure splitscreen the three
 * bookkeeping ones do nothing and the respawn puts the player at their own respawn point. Kong
 * Battle runs the original bodies. The respawn reproduces Kong Battle's func_global_asm_806C9434
 * (code_CC800.c:586-622) minus two things that must not run here: its call back into the overlay
 * (800268DC, Kong Battle loadout), and func_global_asm_806C90C4's exit lookup, which also clears and
 * may re-set the loading-zone lockout (global_properties_bitfield 0x400). Respawn points are
 * tracked per player per map in ss_respawn_track (from ss_pause_update): the position each player
 * arrived at, and the position at the moment they leave a Tag Barrel (control_state 0x42). */
typedef struct {
    Maps map;
    f32 x, y, z;
    s16 yrot;
    u8 valid;
} SsRespawnPoint;

static SsRespawnPoint ss_respawn_arrival[4];
static SsRespawnPoint ss_respawn_barrel[4];
static u8 ss_respawn_prev_cs[4];
static u8 ss_out[4]; /* knocked out of the current minigame map - see ss_coop_death */

static void ss_respawn_note(SsRespawnPoint *pt, Actor *pl) {
    pt->map = current_map;
    pt->x = pl->x_position;
    pt->y = pl->y_position;
    pt->z = pl->z_position;
    pt->yrot = pl->y_rotation;
    pt->valid = 1;
}

/* Once per frame from ss_pause_update. new_map is TRUE on the first update of a map. */
static void ss_respawn_track(u8 new_map) {
    s32 i;
    if (new_map) {
        for (i = 0; i < 4; i++) {
            ss_out[i] = 0;
        }
    }
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        Actor *pl = character_change_array[i].playerPointer;
        u8 cs;
        if (!character_change_array[i].does_player_exist || (pl == NULL)) {
            continue;
        }
        if (ss_out[i]) {
            pl->PaaD->unk1F4 |= SS_PAUSE_FREEZE_BIT; /* stays frozen while knocked out */
            /* ...and cannot be hurt (2026-12-19). A knocked-out Kong stays in the world at its
             * respawn point, and the fight went on hitting it: boss_lose_aztec 4P logged player 2,
             * already out (health refilled to 4), taking Dogadon's hit 14 ticks later - control
             * state 0x31, health 4 -> 2, knocked 64 units. Enough of that is a second death of a
             * player who is already out. The game's own post-hit invulnerability timer is kept
             * running instead: PaaD->unkD4 != 0 makes 806EB400, the gate in front of every hurt
             * action, refuse them (code_EFDC0.c:99), and enemy AI (code_12E800.c:459) and
             * 8066F400 skip the player. The player's own tick counts it down once a frame
             * (code_CEAE0.c:515), so it lapses a few frames after the knock-out ends. The one
             * thing it does not stop is action 0x3F, the instant death (806EB400 lets it through). */
            if (pl->PaaD->unkD4 < 8) {
                pl->PaaD->unkD4 = 8;
            }
        }
        cs = pl->control_state;
        if (new_map || !ss_respawn_arrival[i].valid || (ss_respawn_arrival[i].map != current_map)) {
            ss_respawn_note(&ss_respawn_arrival[i], pl);
        }
        if ((ss_respawn_prev_cs[i] == 0x42) && (cs != 0x42)) {
            ss_respawn_note(&ss_respawn_barrel[i], pl);
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=respawnpt kind=barrel x=%d y=%d z=%d\n",
                (int)current_map, (int)cc_number_of_players, (int)i,
                (int)pl->x_position, (int)pl->y_position, (int)pl->z_position);
        }
        ss_respawn_prev_cs[i] = cs;
    }
}

extern void func_global_asm_80605314(Actor *arg0, u8 arg1);
extern void func_global_asm_806C8220(s32 arg0, void *arg1, s32 arg2);
extern void func_global_asm_80709464(u8 playerIndex);
extern void func_global_asm_806C9304(Actor *arg0, PlayerAdditionalActorData *arg1);
extern void func_global_asm_8061EB04(Actor *arg0, s32 arg1);
extern void func_global_asm_806C8D20(Actor *arg0);
extern void func_global_asm_806CFF9C(Actor *arg0);
extern u8 func_global_asm_8061CB50(void);
extern Actor *gCurrentPlayer;

static void ss_coop_respawn(Actor *pl, s32 idx) {
    PlayerAdditionalActorData *PaaD = pl->PaaD;
    void *sp34 = (void *)pl->unk178;
    SsRespawnPoint *pt = NULL;
    Actor *saved_player = gCurrentPlayer;
    const char *kind = "here";
    u8 k;

    if ((idx >= 0) && (idx < 4)) {
        if (ss_respawn_barrel[idx].valid && (ss_respawn_barrel[idx].map == current_map)) {
            pt = &ss_respawn_barrel[idx];
            kind = "barrel";
        } else if (ss_respawn_arrival[idx].valid && (ss_respawn_arrival[idx].map == current_map)) {
            pt = &ss_respawn_arrival[idx];
            kind = "entrance";
        }
    }
    /* The helpers below use gCurrentPlayer (vanilla runs this in the dying player's own tick). */
    gCurrentPlayer = pl;
    PaaD->unk250 = 0x78;
    for (k = 0; k < 2; k++) {
        func_global_asm_80605314(pl, k);
    }
    /* In place of func_global_asm_806C90C4's exit placement (its has_autowalk == 0 case). */
    if (pt != NULL) {
        pl->unkAC = -10000.0f;
        pl->x_position = pt->x;
        pl->y_position = pt->y;
        pl->unkA0 = pt->y;
        pl->z_position = pt->z;
        pl->y_rotation = pt->yrot;
        pl->unkEE = pt->yrot;
    }
    pl->unk6A &= ~0x200;
    func_global_asm_806C8220(0, sp34, pl->unk58);
    func_global_asm_80709464(idx);
    pl->unkB8 = 0.0f;
    PaaD->unk1F0 &= 0xF7FFFF5F;
    PaaD->unk200 = 0;
    PaaD->unk4 = 0.0f;
    func_global_asm_806C9304(pl, PaaD);
    if (!func_global_asm_8061CB50()) {
        func_global_asm_8061EB04(pl, idx);
    }
    func_global_asm_806C8D20(pl);
    func_global_asm_806CFF9C(pl);
    pl->z_rotation = 0;
    pl->x_rotation = 0;
    character_change_array[idx].unk2DC.unk6 |= 1;
    gCurrentPlayer = saved_player;
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=respawn at=%s x=%d y=%d z=%d\n",
        (int)current_map, (int)cc_number_of_players, (int)idx, kind,
        (int)pl->x_position, (int)pl->y_position, (int)pl->z_position);
}

/* Knock-out in minigame maps (battle arenas first; user: in "minigames/boss fights" a dead
 * player's "screen will go black until the other players all die, or they win and exit").
 *
 * Minigame maps carry D_global_asm_807FBB64 & 0x400, and vanilla death there leaves the minigame
 * for everybody (func_global_asm_80712830's 0x400 branch: func_global_asm_805FF800 resolves the way
 * back, func_global_asm_805FF378 goes). In Adventure splitscreen a death there now knocks that
 * player out instead while anyone else is still in: they are respawned (state reset, full
 * melons) at their arrival point, frozen with the per-player input kill switch, and their tile is
 * painted black by ss_adventure_hud. When the last player still in dies, the vanilla exit runs.
 * Cleared on every map change (ss_pause_update). */
extern u32 D_global_asm_807FBB64;
/* s32: TRUE when a way back was found (code_3C10.c:476). Declared void here until 2026-12-08,
 * which was harmless while every caller ignored the result; the 805FF898 patch tests it. */
extern s32 func_global_asm_805FF800(Maps *map, s32 *exit);
/* ss_out (knocked-out players) is declared with the respawn state above. */

static u8 ss_others_in(s32 idx) {
    s32 i;
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        if ((i != idx) && character_change_array[i].does_player_exist && !ss_out[i]) {
            return TRUE;
        }
    }
    return FALSE;
}

/* @recomp: Splitscreen - co-op health is single player's (2026-11-01).
 *
 * User: "In single player mode, you have a single melon to start, but the melon is split into 4
 * quarters. You should have the equivalent amount of life in multiplayer ... the equivalent of 1
 * melon in single player adventure mode is 4 hits or 2 melon sprites in multiplayer."
 *
 * func_global_asm_8070943C is "health segments per melon" (code_10D2D0.c:221-224): 4 in single
 * player, 10 whenever cc_number_of_players > 1 - Kong Battle's tuning. A hit costs one segment
 * (func_global_asm_806C9974(idx, -1)), so a co-op melon took ten hits, and the HUD (two segments
 * per pip, func_multiplayer_800246EC's rule) showed five pips per melon. In Adventure splitscreen
 * return 4: one melon = four hits = two pips, as in single player. Everything that sizes health
 * goes through this - max health (func_global_asm_80709464, the mod's arrival refill), healing caps
 * (func_global_asm_80708C24). Kong Battle keeps its 10. Body otherwise verbatim (matched). */
RECOMP_PATCH s32 func_global_asm_8070943C(void) {
    if (ss_adventure_splitscreen()) {
        return 4;
    }
    return cc_number_of_players > 1 ? 10 : 4;
}

/* Asked by a us.toml hook in the battle-arena controller func_bonus_80024E38 (bonus/code_0.c:441):
 * its failure test is `gPlayerPointer->control_state == 0x39` (code_0.c:478), i.e. PLAYER 1
 * falling ends the arena for everyone before player 1's own death sequence - the one that would
 * knock them out like players 2-3 - ever runs (user, 2026-11-01: "if player 1 does, the bash
 * ends"; the log shows ev=knockout for players 2-3 only). TRUE means "do not fail the arena for
 * player 1 here; their own death sequence will knock them out". */
s32 ss_arena_p1_fall_is_knockout(void) {
    return ss_adventure_splitscreen() && !ss_out[0] && ss_others_in(0);
}

/* Knock player idx out of the current minigame / boss fight while others are still in: respawn
 * them (state reset, full melons) where they came in, freeze them with the per-player input kill
 * switch, and let ss_adventure_hud black their tile. Shared by every knock-out cause - a death
 * (ss_coop_death, ss_coop_boss_knockout) and a minigame's own failure tests
 * (ss_minigame_coop_tick) - so they all look the same in the log: ev=knockout why=<cause>. */
static void ss_knock_out(Actor *pl, s32 idx, const char *why) {
    u8 was_out = ss_out[idx];

    ss_out[idx] = 1;
    ss_respawn_barrel[idx].valid = 0; /* back to where they came in */
    ss_coop_respawn(pl, idx);
    pl->PaaD->unk1F4 |= SS_PAUSE_FREEZE_BIT;
    if (!was_out) {
        recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=knockout why=%s left_in=%d\n",
            (int)current_map, (int)cc_number_of_players, (int)idx, why, (int)ss_others_in(-1));
    }
}

/* --- Baboon Blast for every player (2026-12-20) ---------------------------------------------
 *
 * User: "If someone uses a DK barrel blast pad, it should run in split screen like other mini
 * games where if you fail your screen turns black until all players fail or someone wins. It
 * should also work as long as the player standing on the pad is DK". The pad's own condition
 * (prop script condition 0x12) already passes when ANY DK is locked on it; the mod lists the seven
 * courses in map_coop_race_kong, so everyone enters as DK and the course is a co-op map. What a
 * course does with more than one Kong had to be measured (autotest blast_probe, Japes, 2026-12-20):
 *
 *   START. Only player 1 is ever launched: the intro cutscene's sub-op 0 (80627F04 case 0) writes
 *     gPlayerPointer's PaaD launch block (0x6C speed f32, 0x70 yaw s16, 0x74 vertical f32) and
 *     calls setAction(0x17) for player 1 alone. Everyone spawns on one point, and in 2P player 1's
 *     launch died on its first frame (cs 0x44 -> 0x1E, the flight handler 806D91A4 seeing unkFC):
 *     player 2, standing in the same spot, is a wall to it. unkFC is the OR of the actor-vs-actor
 *     wall test, and that test skips any actor whose noclip_byte is 1 (code_7BBD0.c:40). With
 *     player 2 at noclip_byte 1 player 1 flew into the barrel (probe experiment 4). But 1 also
 *     drops the floor on some courses: on Factory a waiting player at 1 fell through the spawn the
 *     moment it was set (blast_lose_factory 2P, y 468 -> 0, knocked out before ever being launched),
 *     while on Japes it stood. A Kong's own value is 0x3C (806C8D20, "normal collision").
 *   BARRELS hold one Kong. The cannon barrel (ACTOR_CANNON_BARREL, behaviour 8067FB6C) takes its
 *     occupant from a collision while idle (cs 0), then sets noclip_byte 1 itself, so a second Kong
 *     arriving flies through it and falls (probe experiment 3: player 2 launched 20 ticks after
 *     player 1, missed the barrel that had risen with player 1 inside, and fell).
 *   FALLING ends the course for everyone. Six courses use a trigger with action type 12, message 4
 *     to the loading-zone controller, which calls 805FF9AC (patches_lightning.c, case 4). A zone
 *     fires only when someone ENTERS it (activation type 0, the not_in_zone edge, ORed over every
 *     player), so a Kong left standing inside one would keep it occupied for everyone else. On
 *     Galleon and Castle the zone also switches itself off when it fires (a second action, type 6;
 *     ss_blast_rearm_falls), so in co-op the second faller sat in the water in flight state for
 *     2000 ticks (blast_lose_galleon 2P). Neither zone reaches the spawn: Galleon's fired with the
 *     faller at y ~40 (spawn 219), Castle's at y ~175 (spawn 215). Crystal Caves has no zone: a
 *     prop script (80645700) watches player 1 alone - 200 units below the last barrel, or y < 10 -
 *     and sends everyone out. Win and loss leave the same way: the Golden Banana is collected in
 *     flight and the winner falls afterwards.
 *
 * So, in co-op on a course:
 *   - players 2-4 wait on the spawn, frozen (SS_PAUSE_FREEZE_BIT), and each is launched the way
 *     the intro launched player 1 - the same launch block, copied from player 1's PaaD on the
 *     frame player 1 entered cs 0x44 - once the first barrel (the one nearest the spawn) has been
 *     idle for SS_BB_IDLE_FRAMES with nobody flying near it;
 *   - while a launch is leaving the spawn (the intro's, from the course's first frame, and each of
 *     ours) everyone else standing there - waiting or knocked out - is non-solid (noclip_byte 1)
 *     and pinned where they stand, so they neither stop the launch nor fall; afterwards they get
 *     their normal collision back (ss_bb_window);
 *   - the window opens SS_BB_PRELAUNCH frames before each launch of ours, as the intro's is open
 *     from the course's first frame: opened on the launch's own frame it was too late, and every
 *     launch made with another Kong on the spawn died there (cs 0x44 -> 0x1E). A launch that
 *     dies on the spawn anyway is made again (what=relaunch);
 *   - frozen players do not count as inside a trigger zone on a course (the mod's 8072EA90 patch,
 *     trigger_skips_player), and a fall zone that switched itself off is switched back on while
 *     anyone is still in;
 *   - a fall knocks the faller out (ss_blast_fall, and the 80645700 patch on Caves) while anyone
 *     else is still in; the last fall, or any fall once a Golden Banana has been collected on this
 *     course, runs the vanilla exit;
 *   - a barrel will not fire into a barrel another Kong is using (us.toml hook at 0x806801C8,
 *     ss_blast_fire_blocked in recomp_api.cpp) - the shot waits instead.
 * Log: ev=blast what=intro|launch|relaunch|rearm|exit. */
#define SS_BB_CS_FLYING 0x44
#define SS_BB_IDLE_FRAMES 15
#define SS_BB_NEAR_FIRST 700.0f  /* a Kong flying this close to the first barrel blocks a launch */
#define SS_BB_CLEAR 150.0f       /* a launch has left the spawn once this far from it */
#define SS_BB_WINDOW_MAX 45      /* frames a launch window may stay open after its launch */
#define SS_BB_CS_IN_BARREL 0x42
#define SS_BB_RETRIES 3          /* relaunches after a launch that died on the spawn */
#define SS_BB_PRELAUNCH 4        /* frames the others are non-solid before a launch goes */

void ss_blast_rearm_falls(void); /* patches_lightning.c */

static u8 ss_bb_have_launch;     /* player 1's intro launch has been seen; ss_bb_launch holds it */
static u8 ss_bb_launch[12];      /* PaaD 0x6C-0x77 at that launch */
static f32 ss_bb_spawn[3];       /* player 1's position on the last frame before it */
static Actor *ss_bb_first;       /* the barrel nearest the spawn: the one the launch aims at */
static u8 ss_bb_started;         /* bit per player: launched (player 1 by the intro) */
static u8 ss_bb_idle;            /* frames the first barrel has been free */
static u32 ss_bb_gb_entry;       /* Golden Bananas on the records when the course loaded */
static u32 ss_bb_last_knock;     /* object_timer of the last fall knock-out */
static u8 ss_bb_window;          /* a launch is leaving the spawn: the others are non-solid */
static s8 ss_bb_launcher;        /* whose launch (0 = the intro) */
static u8 ss_bb_window_age;      /* frames since our launch (not counted for the intro) */
static u8 ss_bb_pinned;          /* bit per player pinned by the window */
static f32 ss_bb_pin[4][3];
static f32 ss_bb_cave_y[4];      /* Crystal Caves: each player's last barrel height (80645700) */
static u8 ss_bb_retries[4];      /* relaunches so far, per player */
static s8 ss_bb_prelaunch;       /* the player whose launch is waiting out SS_BB_PRELAUNCH, or -1 */
static u8 ss_bb_prelaunch_age;

static u8 ss_map_is_baboon_blast(Maps map) {
    switch (map) {
        case MAP_JAPES_BARREL_BLAST:
        case MAP_AZTEC_BARREL_BLAST:
        case MAP_GALLEON_BARREL_BLAST:
        case MAP_FACTORY_BARREL_BLAST:
        case MAP_CAVES_BARREL_BLAST:
        case MAP_CASTLE_BARREL_BLAST:
        case MAP_FUNGI_BARREL_BLAST:
            return TRUE;
        default:
            return FALSE;
    }
}

/* Every Golden Banana on every co-op player's record. Summed over all records because which
 * record a co-op collection lands on is not this code's concern: any increase is a win. */
static u32 ss_bb_gb_total(void) {
    u32 total = 0;
    s32 r, k, l;
    for (r = 0; (r < cc_number_of_players) && (r < 4); r++) {
        for (k = 0; k < 6; k++) {
            for (l = 0; l < 14; l++) {
                total += D_global_asm_807FC950[r].character_progress[k].golden_bananas[l];
            }
        }
    }
    return total;
}

static u8 ss_bb_actor_loaded(Actor *a) {
    u16 i;
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        if (D_global_asm_807FB930[i].unk0 == a) {
            return TRUE;
        }
    }
    return FALSE;
}

static Actor *ss_bb_nearest_barrel(f32 x, f32 y, f32 z) {
    Actor *best = NULL;
    f32 best_d = 0.0f;
    u16 i;
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        Actor *b = D_global_asm_807FB930[i].unk0;
        f32 dx, dy, dz, d;
        if ((b == NULL) || (b->unk58 != ACTOR_CANNON_BARREL)) {
            continue;
        }
        dx = b->x_position - x;
        dy = b->y_position - y;
        dz = b->z_position - z;
        d = (dx * dx) + (dy * dy) + (dz * dz);
        if ((best == NULL) || (d < best_d)) {
            best = b;
            best_d = d;
        }
    }
    return best;
}

/* A player who is on the spawn and must not be in a launch's way: waiting, or knocked out. */
static u8 ss_bb_on_spawn(s32 i) {
    return ss_out[i] || !(ss_bb_started & (1 << i));
}

/* Keep the window's players non-solid and pinned, or, once it has closed, give them their normal
 * collision back. */
static void ss_bb_apply_window(void) {
    s32 i;
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (!character_change_array[i].does_player_exist || (pl == NULL)) {
            continue;
        }
        if (ss_bb_window && (i != ss_bb_launcher) && ss_bb_on_spawn(i)) {
            if (!(ss_bb_pinned & (1 << i))) {
                ss_bb_pinned |= (u8)(1 << i);
                ss_bb_pin[i][0] = pl->x_position;
                ss_bb_pin[i][1] = pl->y_position;
                ss_bb_pin[i][2] = pl->z_position;
            }
            pl->noclip_byte = 1;
            pl->x_position = ss_bb_pin[i][0];
            pl->y_position = ss_bb_pin[i][1];
            pl->z_position = ss_bb_pin[i][2];
            pl->unkA0 = ss_bb_pin[i][1];
            pl->y_velocity = 0.0f;
            pl->unkB8 = 0.0f;
        } else if (ss_bb_pinned & (1 << i)) {
            ss_bb_pinned &= (u8)~(1 << i);
            func_global_asm_806C8D20(pl);
        }
    }
}

static void ss_bb_launch_player(s32 i, Actor *pl) {
    u8 *dst = (u8 *)pl->PaaD;
    s32 k;
    for (k = 0; k < 12; k++) {
        dst[0x6C + k] = ss_bb_launch[k];
    }
    pl->x_position = ss_bb_spawn[0];
    pl->y_position = ss_bb_spawn[1];
    pl->z_position = ss_bb_spawn[2];
    pl->unkA0 = ss_bb_spawn[1];
    /* Normal collision, the game's own restore (806C8D20, code_CC800.c:435). The first version
     * set 2, the value scripted actors go back to, and the Kong then flew through the barrel it
     * was aimed at: its catch needs the player's collision bits (blast_lose_japes 2P, 2026-12-20:
     * player 2 passed (1756,760,2012) with the barrel at (1746,750,2030) and fell). */
    ss_bb_pinned &= (u8)~(1 << i);
    func_global_asm_806C8D20(pl);
    pl->PaaD->unk1F4 &= ~SS_PAUSE_FREEZE_BIT;
    ss_bb_started |= (u8)(1 << i);
    ss_bb_idle = 0;
    ss_bb_window = 1;
    ss_bb_launcher = (s8)i;
    ss_bb_window_age = 0;
    ss_bb_apply_window();       /* the others are non-solid before the launch's first frame */
    /* The flight handler (806D91A4) drops a Kong whose unkFC is set straight into a fall
     * (806CFF1C, cs 0x1E). unkFC is collision state from earlier frames, so a launch must not
     * inherit it (Japes 3P, 2026-12-20: fc=1 on the launcher at the moment of launch). */
    pl->unkFC = 0;
    setAction(0x17, NULL, (u8)i);
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=blast what=launch\n",
        (int)current_map, (int)cc_number_of_players, (int)i);
}

/* Once per frame, from ss_pause_update - before its cutscene early-out, because the intro launch
 * happens inside the intro cutscene and the waiting players must already be out of its way. */
static void ss_blast_frame(u8 new_map) {
    Actor *p0;
    s32 i;

    if (new_map) {
        ss_bb_have_launch = 0;
        ss_bb_first = NULL;
        ss_bb_started = 1;
        ss_bb_idle = 0;
        ss_bb_gb_entry = ss_bb_gb_total();
        ss_bb_window = 1;       /* the intro launch, at a moment only its cutscene knows */
        ss_bb_launcher = 0;
        ss_bb_window_age = 0;
        ss_bb_pinned = 0;
        ss_bb_prelaunch = -1;
        ss_bb_prelaunch_age = 0;
        for (i = 0; i < 4; i++) {
            ss_bb_cave_y[i] = 0.0f;
            ss_bb_retries[i] = 0;
        }
    }
    if (!ss_map_is_baboon_blast(current_map) || (cc_number_of_players < 2)) {
        return;
    }
    p0 = character_change_array[0].playerPointer;
    if (!character_change_array[0].does_player_exist || (p0 == NULL) || (p0->PaaD == NULL)) {
        return;
    }
    if (!(D_global_asm_8076A0B1 & 1) && ss_others_in(-1)) {
        ss_blast_rearm_falls(); /* Galleon and Castle switch their fall zone off when it fires */
    }
    if (!ss_bb_have_launch) {
        if (p0->control_state != SS_BB_CS_FLYING) {
            ss_bb_spawn[0] = p0->x_position;
            ss_bb_spawn[1] = p0->y_position;
            ss_bb_spawn[2] = p0->z_position;
        } else {
            u8 *src = (u8 *)p0->PaaD;
            for (i = 0; i < 12; i++) {
                ss_bb_launch[i] = src[0x6C + i];
            }
            ss_bb_have_launch = 1;
            ss_bb_first = ss_bb_nearest_barrel(ss_bb_spawn[0], ss_bb_spawn[1], ss_bb_spawn[2]);
            recomp_printf("[SS] t=0 m=%d np=%d p=0 ev=blast what=intro spawn=%d,%d,%d first=%d,%d,%d\n",
                (int)current_map, (int)cc_number_of_players,
                (int)ss_bb_spawn[0], (int)ss_bb_spawn[1], (int)ss_bb_spawn[2],
                (ss_bb_first != NULL) ? (int)ss_bb_first->x_position : 0,
                (ss_bb_first != NULL) ? (int)ss_bb_first->y_position : 0,
                (ss_bb_first != NULL) ? (int)ss_bb_first->z_position : 0);
        }
    }
    /* Waiting players are frozen (knocked-out ones are kept frozen by ss_respawn_track). */
    for (i = 1; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (character_change_array[i].does_player_exist && (pl != NULL) && (pl->PaaD != NULL) &&
            !(ss_bb_started & (1 << i))) {
            pl->PaaD->unk1F4 |= SS_PAUSE_FREEZE_BIT;
        }
    }
    /* A launch about to go: the window is already open, so the others have been non-solid for
     * these frames before it does. Opening the window on the launch's own frame was too late:
     * every such launch died on the spawn while another Kong stood there (cs 0x44 -> 0x1E;
     * Castle and Caves 2P after a knock-out, Japes 3P beside a waiting Kong, 2026-12-20), while
     * the intro's, with the others non-solid from the course's first frame, never did. */
    if (ss_bb_prelaunch >= 0) {
        s32 who = (s32)ss_bb_prelaunch;
        Actor *pl = character_change_array[who].playerPointer;
        ss_bb_apply_window();
        if ((pl == NULL) || (pl->PaaD == NULL) || !character_change_array[who].does_player_exist) {
            ss_bb_prelaunch = -1;
            ss_bb_window = 0;
            return;
        }
        if (++ss_bb_prelaunch_age >= SS_BB_PRELAUNCH) {
            ss_bb_prelaunch = -1;
            ss_bb_launch_player(who, pl);
        }
        return;
    }
    /* Close the launch window once the launch has left the spawn: SS_BB_CLEAR away, or no longer
     * flying (caught, or it failed). The intro's window waits for the intro launch itself. */
    if (ss_bb_window && ((ss_bb_launcher != 0) || ss_bb_have_launch)) {
        Actor *ln = character_change_array[(s32)ss_bb_launcher].playerPointer;
        if (ss_bb_launcher != 0) {
            ss_bb_window_age++;
        }
        if ((ln == NULL) || (ss_bb_window_age > SS_BB_WINDOW_MAX)) {
            ss_bb_window = 0;
        } else if (ss_bb_window_age > 1) {
            f32 dx = ln->x_position - ss_bb_spawn[0];
            f32 dy = ln->y_position - ss_bb_spawn[1];
            f32 dz = ln->z_position - ss_bb_spawn[2];
            u8 near = (((dx * dx) + (dy * dy) + (dz * dz)) <= (SS_BB_CLEAR * SS_BB_CLEAR));
            if ((ln->control_state != SS_BB_CS_FLYING) || !near) {
                ss_bb_window = 0;
                /* Not flying, not caught, still on the spawn: the launch died on its first frames
                 * (cs 0x44 -> 0x1E, as the intro's did against a solid Kong). Wait again and be
                 * launched again, rather than stand on the spawn for the rest of the course
                 * (blast_lose_caves 2P, 2026-12-20: player 2 cs 0x1E -> 0x0C and never flew).
                 * A safety net since the pre-launch window above: no relaunch in the sweep that
                 * followed (seven courses 2P, Japes 3P/4P, Castle 4P). */
                if ((ss_bb_launcher != 0) && near && (ln->control_state != SS_BB_CS_IN_BARREL) &&
                    !ss_out[(s32)ss_bb_launcher] && (ss_bb_retries[(s32)ss_bb_launcher] < SS_BB_RETRIES)) {
                    ss_bb_retries[(s32)ss_bb_launcher]++;
                    ss_bb_started &= (u8)~(1 << ss_bb_launcher);
                    ss_bb_idle = 0;
                    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=blast what=relaunch cs=%d try=%d\n",
                        (int)current_map, (int)cc_number_of_players, (int)ss_bb_launcher,
                        (int)ln->control_state, (int)ss_bb_retries[(s32)ss_bb_launcher]);
                }
            }
        }
        if ((ss_bb_launcher == 0) && ss_bb_have_launch) {
            ss_bb_window_age++; /* the intro: counted from its launch */
        }
    }
    ss_bb_apply_window();
    if (!ss_bb_have_launch || (ss_bb_first == NULL) || ss_bb_window) {
        return;
    }
    if (!ss_bb_actor_loaded(ss_bb_first) || (ss_bb_first->unk58 != ACTOR_CANNON_BARREL)) {
        ss_bb_first = NULL;
        return;
    }
    {
        u8 busy = (ss_bb_first->control_state != 0);
        for (i = 0; (i < cc_number_of_players) && (i < 4) && !busy; i++) {
            Actor *pl = character_change_array[i].playerPointer;
            f32 dx, dy, dz;
            if (!character_change_array[i].does_player_exist || (pl == NULL) || (pl->control_state != SS_BB_CS_FLYING)) {
                continue;
            }
            dx = pl->x_position - ss_bb_first->x_position;
            dy = pl->y_position - ss_bb_first->y_position;
            dz = pl->z_position - ss_bb_first->z_position;
            if (((dx * dx) + (dy * dy) + (dz * dz)) < (SS_BB_NEAR_FIRST * SS_BB_NEAR_FIRST)) {
                busy = TRUE;
            }
        }
        if (busy) {
            ss_bb_idle = 0;
            return;
        }
        if (ss_bb_idle < SS_BB_IDLE_FRAMES) {
            ss_bb_idle++;
            return;
        }
    }
    for (i = 1; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (!character_change_array[i].does_player_exist || (pl == NULL) || (pl->PaaD == NULL) ||
            ss_out[i] || (ss_bb_started & (1 << i))) {
            continue;
        }
        /* Open the window now and launch SS_BB_PRELAUNCH frames later (above). */
        ss_bb_prelaunch = (s8)i;
        ss_bb_prelaunch_age = 0;
        ss_bb_window = 1;
        ss_bb_launcher = (s8)i;
        ss_bb_window_age = 0;
        ss_bb_apply_window();
        return;
    }
}

/* Player i has fallen. TRUE: knocked out, the course goes on. FALSE: run the course's exit - a
 * Golden Banana has been collected here (a win), or nobody else is still in. */
static s32 ss_bb_fall_one(Actor *pl, s32 i) {
    u32 gb;
    if (ss_out[i]) {
        return TRUE; /* a second report of a fall already handled */
    }
    gb = ss_bb_gb_total();
    if (gb > ss_bb_gb_entry) {
        recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=blast what=exit why=won gb=%d entry=%d\n",
            (int)current_map, (int)cc_number_of_players, (int)i, (int)gb, (int)ss_bb_gb_entry);
        return FALSE;
    }
    if (!ss_others_in(i)) {
        recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=blast what=exit why=last\n",
            (int)current_map, (int)cc_number_of_players, (int)i);
        return FALSE;
    }
    ss_knock_out(pl, i, "fell");
    if (ss_bb_window) {
        /* Back on the spawn while a launch is leaving it: out of its way from this frame. */
        pl->noclip_byte = 1;
    }
    ss_bb_last_knock = object_timer;
    return TRUE;
}

/* From the loading-zone controller's message 4 (patches_lightning.c), with the players inside the
 * zone that sent it. TRUE: handled here - every faller was knocked out and the course goes on.
 * FALSE: run the vanilla exit (not a course, not co-op, a win, or the last player still in fell).
 * The fallers are the players inside the zone who are in play: launched, not out, not sitting in
 * a barrel, and not a launch still leaving the spawn. The zone itself says who fell. The first
 * version also required "50 below the spawn", and on Castle that refused the real faller - the
 * zone (y 124, unbounded radius) fired with player 1 at y ~175 against a spawn at 215, so the
 * mask came back empty and everybody was sent out (blast_lose_castle 2P, 2026-12-20,
 * ev=blast what=exit why=nofaller mask=0). Only when nobody in play is inside (the message came
 * a frame late and the faller has dropped through the zone) does the old rule pick one: the lowest
 * Kong in flight more than 50 below the spawn. */
s32 ss_blast_fall(u8 mask) {
    s32 i;
    s32 handled = FALSE;
    u8 cand = 0;
    s32 low = -1;

    if (!ss_adventure_splitscreen() || !ss_map_is_baboon_blast(current_map) || (cc_number_of_players < 2)) {
        return FALSE;
    }
    if (D_global_asm_8076A0B1 & 1) {
        return FALSE; /* the exit is already under way */
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (!character_change_array[i].does_player_exist || (pl == NULL) || ss_out[i] ||
            !(ss_bb_started & (1 << i)) || (pl->control_state == SS_BB_CS_IN_BARREL) ||
            (ss_bb_window && (i == ss_bb_launcher))) {
            continue;
        }
        cand |= (u8)(1 << i);
        if ((pl->control_state == SS_BB_CS_FLYING) && (pl->y_position < (ss_bb_spawn[1] - 50.0f)) &&
            ((low < 0) || (pl->y_position < character_change_array[low].playerPointer->y_position))) {
            low = i;
        }
    }
    mask &= cand;
    if ((mask == 0) && (low >= 0)) {
        mask = (u8)(1 << low);
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        if (!(mask & (1 << i))) {
            continue;
        }
        if (!ss_bb_fall_one(character_change_array[i].playerPointer, i)) {
            return FALSE;
        }
        handled = TRUE;
    }
    if (!handled && ((u32)(object_timer - ss_bb_last_knock) <= 3)) {
        /* No faller, a frame or two after a knock-out moved the faller back to the spawn:
         * the same fall's message arriving late (the duplicate case ss_void_respawn guards
         * against too). Not an exit. */
        handled = TRUE;
    }
    if (!handled) {
        recomp_printf("[SS] t=0 m=%d np=%d p=* ev=blast what=exit why=nofaller mask=%d\n",
            (int)current_map, (int)cc_number_of_players, (int)mask);
    }
    return handled;
}

/* Crystal Caves' course has no fall zone: the prop script below watches gPlayerPointer - player 1
 * - alone, and sends everyone out when THEY fall. In co-op on the course every player in play is
 * watched the same way, each with their own last barrel height, and a fall goes through
 * ss_bb_fall_one. TRUE: handled (the vanilla test is skipped). */
typedef struct {
    f32 unk0;
    f32 unk4;
} Struct80645700_sp20;

extern void func_global_asm_805FF9AC(Maps, s32, s32, s16);

static s32 ss_blast_caves_watch(Struct80645700_sp20 *var_v1) {
    s32 i;
    if (!ss_adventure_splitscreen() || !ss_map_is_baboon_blast(current_map) || (cc_number_of_players < 2)) {
        return FALSE;
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (!character_change_array[i].does_player_exist || (pl == NULL) || ss_out[i] ||
            !(ss_bb_started & (1 << i))) {
            continue;
        }
        if (pl->control_state == 0x42) {
            ss_bb_cave_y[i] = pl->y_position;
        }
        if (((ss_bb_cave_y[i] - pl->y_position) > 200.0) || (pl->y_position < 10.0f)) {
            if (var_v1->unk4 == 0.0) {
                if (!ss_bb_fall_one(pl, i)) {
                    func_global_asm_805FF9AC(0x48, 0x1C, 0, 0);
                    var_v1->unk4 = 1.0f;
                    return TRUE;
                }
                ss_bb_cave_y[i] = 0.0f;
            }
        }
    }
    return TRUE;
}

typedef struct {
    f32 unk0;
    f32 unk4;
    f32 unk8;
} SsCavesSpritePos; /* Struct807F5FD4_unk0 (structs.h:117), the f32 view */
typedef struct {
    SsCavesSpritePos *unk0[2];
    s32 unk8;
} Struct807F5FD4;
extern Struct807F5FD4 *D_global_asm_807F5FD4;
extern SpriteData D_global_asm_80720BC4;
extern void func_global_asm_807149B8(u8 arg0);
extern void func_global_asm_807149A8(s16 arg0);
extern void func_global_asm_8071E3EC(Struct80717D84 *arg0, s8 *arg1);
extern void *_malloc(s32);
#define malloc _malloc  /* the game's allocator is _malloc in this build's symbols */

/* @recomp: Splitscreen - co-op Baboon Blast on Crystal Caves (2026-12-20): see
 * ss_blast_caves_watch above. Body verbatim from propScripts.c:735-765 (matched, 0x1C8 bytes). */
RECOMP_PATCH void func_global_asm_80645700(Struct80645700_sp20 **arg0, s32 arg1, s16 arg2, s16 arg3) {
    u32 sp24;
    Struct80645700_sp20 *var_v1;
    Struct807F5FD4 *temp;

    if (*arg0 == NULL) {
        if (arg3) {
            var_v1 = malloc(8);
            *arg0 = var_v1;
            var_v1->unk0 = 0.0f;
            var_v1->unk4 = 0.0f;
        }
    }
    var_v1 = *arg0;
    sp24 = (func_global_asm_806119A0() / 10000U) % arg2;
    func_global_asm_807149B8(1);
    func_global_asm_80714998(3);
    func_global_asm_80714950(3);
    func_global_asm_8071498C(func_global_asm_8071E3EC);
    func_global_asm_807149A8(0x7D0);
    drawSpriteAtPosition(&D_global_asm_80720BC4, 2.5f, D_global_asm_807F5FD4->unk0[0][sp24].unk0, D_global_asm_807F5FD4->unk0[0][sp24].unk4, D_global_asm_807F5FD4->unk0[0][sp24].unk8);
    if (arg3) {
        /* SS-INSTR BEGIN */
        if (ss_blast_caves_watch(var_v1)) {
            return;
        }
        /* SS-INSTR END */
        if (gPlayerPointer->control_state == 0x42) {
            var_v1->unk0 = gPlayerPointer->y_position;
        }
        if (((var_v1->unk0 - gPlayerPointer->y_position) > 200.0) || gPlayerPointer->y_position < 10.0f) {
            if (var_v1->unk4 == 0.0) {
                func_global_asm_805FF9AC(0x48, 0x1C, 0, 0);
                var_v1->unk4 = 1.0f;
            }
        }
    }
}
#undef malloc

/* --- Kongs pick each other up (2026-12-20) ------------------------------------------------------
 *
 * User: "I want to be able to pickup other kongs. if both kongs are standing still and one presses
 * b it should do the same animation as picking up a small barrel, and lift the other kong above
 * their head. they should be able to throw them just like a barrel. it will do damage and do the
 * knockback animation while throwing the kong as far as a barrel would go."
 *
 * How the game lifts a small barrel (read from the decomp, and from RecompiledFuncs where it is
 * GLOBAL_ASM, 2026-12-20; ARCHITECTURE.md "Kongs carry Kongs" has the addresses):
 *   OFFER  the barrel's post-update (8067A1DC case 9) queues message 0x1000 to a Kong facing it.
 *          The Kong's next pre-update (806794EC, at 0x806799A0) turns that into
 *          D_807FBB70.unk1C = 1 and the barrel pointer at D_807FBB70+0x20 (D_global_asm_807FBB90).
 *   LIFT   B in the idle and walk input sets runs 806E41EC, which with unk1C set (always allowed
 *          with 2+ players) calls setAction(3). Its handler 806EC8C4 takes D_807FBB90 as the
 *          target (PaaD->unk1B0), plays animation 0x2B and enters cs 0x47; at progress 2 the
 *          target becomes the carried object, PaaD->unk1AC.
 *   CARRY  cs 0x48/0x49. Every frame the carrier sends the carried actor a type-0x20 "set your
 *          position" message at the midpoint of its hand bones (806CEE64 -> 806CEFBC ->
 *          8067A70C), and the receiver's own pre-update writes x/y/z. That code is generic: it
 *          moves any actor, a Kong included.
 *   THROW  B while carrying -> cs 0x4B, which calls 8067A784(carrier, carried, y_rotation, vy,
 *          forward) and clears PaaD->unk1AC (vy/forward by thrower: DK, Lanky 40/240, Diddy 40/160,
 *          Tiny 40/120, Chunky, Krusha 100/400; the air throw, cs 0x4D, has its own table). The
 *          barrel flies on that message. Z puts it down instead (cs 0x4A).
 * A Kong never offers itself (the Kong collision table has no type-9 "liftable" entry), and a
 * Kong does nothing with the pickup or throw messages. So, in Adventure splitscreen:
 *   - a standing Kong (cs 0x0C) facing another standing Kong within reach is offered it, with the
 *     very 0x1000 message a barrel sends. The B press, the lift animation, the carry and the throw
 *     animation are then the game's own barrel code, untouched;
 *   - the Kong being carried is frozen (SS_PAUSE_FREEZE_BIT), non-solid (noclip_byte 1, which the
 *     carrier's actor-vs-actor test skips - code_7BBD0.c:40) and its own fall is cancelled every
 *     frame, so the hand messages alone place it;
 *   - the throw (8067A784, patched below to note it) is a hit from the carrier: setAction(0x2E),
 *     the game's own hurt (806EEAF8: one health segment in co-op, since 806C9830 charges a player
 *     attacker exactly -1; knockback animation 0x24 in cs 0x31; 100 frames of invulnerability).
 *     The hurt sends a Kong away from its attacker, so the thrown Kong is first placed out along
 *     the throw's heading (clear of the carrier) and turned to face the thrower; the knockback
 *     then runs at the barrel's forward speed for that thrower (806D6F64, patched below, with the
 *     top speed PaaD->unk38 raised for the flight and put back on landing). DK's throw, measured
 *     2026-12-20 on open ground: 6 units a frame for 24 frames, landing 183 units from the
 *     thrower; a barrel's first bounce comes at about 60-90 and it bounces on;
 *   - put down (Z), or dropped because the carrier was hit (806CF42C): it is simply let go.
 * Log: ev=carry what=offer|lift|throw|fly|land|drop. */
#define SS_CARRY_REACH 40.0f      /* planar distance within which a standing Kong can be lifted */
#define SS_CARRY_DY 20.0f         /* ...and height difference */
#define SS_CARRY_CONE 0x200       /* ...within 45 degrees of the carrier's heading (4096 a turn) */
#define SS_CARRY_THROW_GAP 36.0f  /* the thrown Kong starts this far out along the throw heading: */
                                  /* outside the carrier's collision. At 20 (2026-12-20) the     */
                                  /* flight started inside it and slid round the carrier, 90     */
                                  /* degrees a step, landing 30-60 units off; two Kongs 30-33   */
                                  /* apart stand without pushing (coop_friendly_fire, this test) */
#define SS_CARRY_FLY_WAIT 6       /* frames for the hurt to start before throwing without it */
#define SS_CS_IDLE 0x0C
#define SS_CS_LIFT 0x47           /* 806DA4D8: the lift, target in PaaD->unk1B0 until the grab */
#define SS_CS_HURT 0x31           /* 806EEAF8's knockback for actions 0x2E/0x2F */
#define SS_CS_HURT_DEEP 0x37      /* ...its variant when the Kong is in deep water */

extern void func_global_asm_80679200(Actor *arg0, Actor *arg1, s32 arg2, u8 arg3, s32 arg4, void *arg5);
extern f32 func_global_asm_80612794(s16 arg0); /* sine, 4096 units a turn (x follows it) */
extern f32 func_global_asm_80612790(s16 arg0); /* cosine (z follows it) */
extern s16 func_global_asm_80665DE0(f32 arg0, f32 arg1, f32 arg2, f32 arg3);

typedef struct {
    u8 stage;      /* 0 none; 1 noted by 8067A784; 2 hurt requested; 3 flying */
    s8 carrier;
    s16 angle;
    f32 vy;
    s16 forward;
    u8 age;
    u8 capped;     /* cap0 holds the Kong's own top speed, raised for the flight */
    f32 cap0;
    f32 x0, z0;    /* where the flight started, for the landing log */
} SsThrow;

static s8 ss_carry_held[4];       /* carrier -> the player it carries, or -1 */
static s8 ss_carry_offered[4];    /* carrier -> the player offered to it last frame, or -1 */
static u8 ss_carry_froze;         /* bit per carried player whose freeze bit is ours */
static u8 ss_carry_ready;         /* the tables above hold -1s, not their zero start */
static SsThrow ss_throw[4];

static s32 ss_carry_index(Actor *a) {
    s32 i;
    if (a == NULL) {
        return -1;
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        if (character_change_array[i].does_player_exist && (character_change_array[i].playerPointer == a)) {
            return i;
        }
    }
    return -1;
}

static Actor *ss_carry_actor(s32 i) {
    Actor *a;
    if ((i < 0) || (i >= cc_number_of_players) || (i >= 4) || !character_change_array[i].does_player_exist) {
        return NULL;
    }
    a = character_change_array[i].playerPointer;
    return ((a != NULL) && (a->PaaD != NULL)) ? a : NULL;
}

/* From the patched 8067A784: every throw message. Only a throw of a player is ours. */
static void ss_carry_note_throw(Actor *thrower, Actor *obj, s16 angle, f32 vy, s16 forward) {
    s32 t;
    if (!ss_adventure_splitscreen()) {
        return;
    }
    t = ss_carry_index(obj);
    if (t < 0) {
        return;
    }
    ss_throw[t].stage = 1;
    ss_throw[t].carrier = (s8)ss_carry_index(thrower);
    ss_throw[t].angle = angle;
    ss_throw[t].vy = vy;
    ss_throw[t].forward = forward;
    ss_throw[t].age = 0;
}

/* Is player i somebody else's load right now? */
static u8 ss_carry_is_held(s32 i) {
    s32 c;
    for (c = 0; c < 4; c++) {
        if (ss_carry_held[c] == i) {
            return TRUE;
        }
    }
    return FALSE;
}

static void ss_carry_hold(s32 t, Actor *tp) {
    if (!(tp->PaaD->unk1F4 & SS_PAUSE_FREEZE_BIT)) {
        tp->PaaD->unk1F4 |= SS_PAUSE_FREEZE_BIT;
        ss_carry_froze |= (u8)(1 << t);
    }
    tp->noclip_byte = 1;
    tp->y_velocity = 0.0f;
    tp->unkB8 = 0.0f;
    tp->unk9C = tp->y_position; /* no fall damage for the ride when it lands */
}

static void ss_carry_let_go(s32 t, Actor *tp) {
    if (ss_carry_froze & (1 << t)) {
        ss_carry_froze &= (u8)~(1 << t);
        if (!ss_out[t]) {
            tp->PaaD->unk1F4 &= ~SS_PAUSE_FREEZE_BIT;
        }
    }
    func_global_asm_806C8D20(tp); /* normal collision */
    tp->y_velocity = 0.0f;
    tp->unk9C = tp->y_position;
}

static void ss_carry_throw(s32 t, Actor *tp) {
    SsThrow *th = &ss_throw[t];
    Actor *cp = ss_carry_actor(th->carrier);

    ss_carry_let_go(t, tp);
    if (cp != NULL) {
        tp->x_position = cp->x_position + (SS_CARRY_THROW_GAP * func_global_asm_80612794(th->angle));
        tp->z_position = cp->z_position + (SS_CARRY_THROW_GAP * func_global_asm_80612790(th->angle));
    }
    th->x0 = tp->x_position;
    th->z0 = tp->z_position;
    tp->unkEE = th->angle;
    /* Facing the thrower, as a Kong punched in a fight already is. The knockback's move
     * (806CC970) goes along y_rotation, reversed when that is more than 90 degrees off unkEE, and
     * writes the result back to unkEE, while the hurt turns y_rotation to face unkEE + 0x800. A
     * carried Kong faces anywhere, and the first throws measured 2026-12-20 swung round in 90
     * degree steps as it turned (unkEE 2948 -> 1923 -> 899) and landed 30-40 units off to the side. */
    tp->y_rotation = (th->angle + 0x800) & 0xFFF;
    th->capped = 0;
    tp->PaaD->unkD4 = 0; /* 806EB400 refuses every hurt while this counts down */
    setAction(0x2E, cp, (u8)t);
    th->stage = 2;
    th->age = 0;
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=throw by=%d angle=%d vy=%d forward=%d\n",
        (int)current_map, (int)cc_number_of_players, (int)t, (int)th->carrier, (int)th->angle,
        (int)th->vy, (int)th->forward);
}

/* A Kong that is free to lift or be lifted: standing still, not frozen, in play, empty-handed -
 * and a Kong. current_character_index 0-5 are the Kongs and Krusha; 6 is Rambi, 7 Enguarde. The
 * user's first session with this (2026-12-20) had Kongs lifting a standing Rambi twice (t=21656,
 * t=29942), since Rambi idles in cs 0x0C like a Kong; an animal buddy is neither lifted nor
 * lifts. */
static u8 ss_carry_free(s32 i, Actor *a) {
    return (current_character_index[i] < 6) && (a->control_state == SS_CS_IDLE) &&
           !(a->PaaD->unk1F4 & SS_PAUSE_FREEZE_BIT) && !ss_out[i] && (a->PaaD->unk1AC == NULL) &&
           (ss_carry_held[i] < 0) && !ss_carry_is_held(i);
}

/* Lifts that must not finish. A lift takes several frames from the B press to the grab (cs 0x47
 * progress 2), and the offer that allowed it was made while both Kongs stood free, so two Kongs
 * facing each other who both press B in that window each start lifting the other, and both would
 * end up holding a Kong that is frozen while carried. So, before the grab: two Kongs lifting each
 * other -> the higher player number gives way; a Kong lifting a Kong that is busy lifting someone
 * else -> it gives way; a target that is no longer standing free (walked off, hurt, carried, out)
 * -> the lift is dropped. Dropping is the game's own abort: 806DA4D8 checks its target with
 * 8067AF44 every frame, which finds no actor for NULL, so it clears unk1AC/unk1B0 and goes back
 * to the normal state (806CFF9C). */
static void ss_carry_check_lifts(void) {
    s32 c, t;
    for (c = 0; (c < cc_number_of_players) && (c < 4); c++) {
        Actor *cp = ss_carry_actor(c);
        Actor *tp;
        u8 cancel;
        if ((cp == NULL) || (cp->control_state != SS_CS_LIFT) || (cp->PaaD->unk1AC != NULL)) {
            continue;
        }
        t = ss_carry_index(cp->PaaD->unk1B0);
        tp = ss_carry_actor(t);
        if ((t == c) || (tp == NULL)) {
            continue;
        }
        if ((tp->control_state == SS_CS_LIFT) && (tp->PaaD->unk1AC == NULL)) {
            cancel = (tp->PaaD->unk1B0 != cp) || (c > t);
        } else {
            cancel = !ss_carry_free(t, tp);
        }
        if (cancel) {
            cp->PaaD->unk1B0 = NULL;
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=cancel to=%d cs=%d\n",
                (int)current_map, (int)cc_number_of_players, (int)c, (int)t, (int)tp->control_state);
        }
    }
}

static void ss_carry_frame(u8 new_map) {
    s32 c, t;

    if (new_map || !ss_carry_ready) {
        /* Every player Actor was rebuilt with the map: nothing is carried and nothing is ours. */
        ss_carry_ready = 1;
        for (c = 0; c < 4; c++) {
            ss_carry_held[c] = -1;
            ss_carry_offered[c] = -1;
            ss_throw[c].stage = 0;
            ss_throw[c].capped = 0; /* the rebuilt Actor has its own top speed */
        }
        ss_carry_froze = 0;
    }
    if (cc_number_of_players < 2) {
        return;
    }
    ss_carry_check_lifts();
    /* Loads: keep a carried Kong still, notice a release, and turn a throw into a hit. */
    for (c = 0; (c < cc_number_of_players) && (c < 4); c++) {
        Actor *cp = ss_carry_actor(c);
        t = ss_carry_held[c];
        if (t >= 0) {
            Actor *tp = ss_carry_actor(t);
            if ((cp == NULL) || (tp == NULL) || (cp->PaaD->unk1AC != tp)) {
                ss_carry_held[c] = -1;
                if (tp != NULL) {
                    if ((ss_throw[t].stage == 1) && (ss_throw[t].carrier == c)) {
                        ss_carry_throw(t, tp);
                    } else {
                        ss_carry_let_go(t, tp);
                        recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=drop by=%d cs=%d\n",
                            (int)current_map, (int)cc_number_of_players, (int)t, (int)c,
                            (cp != NULL) ? (int)cp->control_state : -1);
                    }
                }
            } else {
                ss_carry_hold(t, tp);
            }
        }
        if ((ss_carry_held[c] < 0) && (cp != NULL) && (cp->PaaD->unk1AC != NULL)) {
            t = ss_carry_index(cp->PaaD->unk1AC);
            if ((t >= 0) && (t != c)) {
                Actor *tp = ss_carry_actor(t);
                ss_carry_held[c] = (s8)t;
                ss_throw[t].stage = 0;
                if ((tp != NULL) && ss_throw[t].capped) {
                    tp->PaaD->unk38 = ss_throw[t].cap0;
                }
                ss_throw[t].capped = 0;
                if (tp != NULL) {
                    ss_carry_hold(t, tp);
                }
                recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=lift held=%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)c, (int)t);
            }
        }
    }
    /* Flights: once the hurt's knockback has begun, aim it and give it the barrel's speed. */
    for (t = 0; (t < cc_number_of_players) && (t < 4); t++) {
        SsThrow *th = &ss_throw[t];
        Actor *tp = ss_carry_actor(t);
        if ((th->stage < 2) || (tp == NULL)) {
            if (tp == NULL) {
                th->stage = 0;
            }
            continue;
        }
        th->age++;
        if (th->stage == 2) {
            u8 hurt = (tp->control_state == SS_CS_HURT) || (tp->control_state == SS_CS_HURT_DEEP);
            if (hurt || (th->age > SS_CARRY_FLY_WAIT)) {
                if (!hurt) {
                    /* The hurt was refused (806CA1B4 drops a repeat hit from the same attacker
                     * animation): the throw still goes, just without the hit. */
                    tp->y_velocity = th->vy;
                }
                tp->unkEE = th->angle;
                tp->y_rotation = (th->angle + 0x800) & 0xFFF;
                tp->unkB8 = (f32)th->forward;
                recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=fly hurt=%d cs=%d speed=%d vy=%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)t, (int)hurt,
                    (int)tp->control_state, (int)tp->unkB8, (int)tp->y_velocity);
                th->stage = 3;
                th->age = 0;
            }
        } else if (((th->age > 3) && (tp->unk6A & 1)) || (th->age > 200)) {
            f32 dx = tp->x_position - th->x0;
            f32 dz = tp->z_position - th->z0;
            s32 d = 0;
            f32 d2 = (dx * dx) + (dz * dz);
            while (((f32)((d + 1) * (d + 1))) <= d2) {
                d++;
            }
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=land dist=%d frames=%d cs=%d\n",
                (int)current_map, (int)cc_number_of_players, (int)t, (int)d, (int)th->age,
                (int)tp->control_state);
            if (th->capped) {
                tp->PaaD->unk38 = th->cap0;
                th->capped = 0;
            }
            th->stage = 0;
        }
    }
    /* Offers: what a barrel does for a Kong facing it, one Kong to another. */
    if (!ss_adventure_splitscreen()) {
        return;
    }
    for (c = 0; (c < cc_number_of_players) && (c < 4); c++) {
        Actor *cp = ss_carry_actor(c);
        s32 best = -1;
        f32 best_d2 = SS_CARRY_REACH * SS_CARRY_REACH;
        if ((cp == NULL) || !ss_carry_free(c, cp)) {
            ss_carry_offered[c] = -1;
            continue;
        }
        for (t = 0; (t < cc_number_of_players) && (t < 4); t++) {
            Actor *tp = ss_carry_actor(t);
            f32 dx, dy, dz, d2;
            s32 diff;
            if ((t == c) || (tp == NULL) || !ss_carry_free(t, tp)) {
                continue;
            }
            dx = tp->x_position - cp->x_position;
            dy = tp->y_position - cp->y_position;
            dz = tp->z_position - cp->z_position;
            d2 = (dx * dx) + (dz * dz);
            if ((d2 >= best_d2) || (dy > SS_CARRY_DY) || (dy < -SS_CARRY_DY)) {
                continue;
            }
            diff = (func_global_asm_80665DE0(tp->x_position, tp->z_position, cp->x_position, cp->z_position) -
                    cp->y_rotation) & 0xFFF;
            if (diff > 0x800) {
                diff = 0x1000 - diff;
            }
            if (diff >= SS_CARRY_CONE) {
                continue;
            }
            best = t;
            best_d2 = d2;
        }
        if (best >= 0) {
            func_global_asm_80679200(cp, ss_carry_actor(best), 0x1000, 0, 0, NULL);
            if (ss_carry_offered[c] != best) {
                recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=carry what=offer to=%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)c, (int)best);
            }
        }
        ss_carry_offered[c] = (s8)best;
    }
}

/* GlobalASMStruct27 (code_7CA80.c:981), the throw message's payload. */
typedef struct {
    s16 unk0;
    s16 unk2;
    f32 unk4;
    s16 unk8;
    s16 unkA;
} GlobalASMStruct27;

#define malloc _malloc  /* the game's allocator is _malloc in this build's symbols */

/* @recomp: Splitscreen - Kongs carry Kongs (2026-12-20): note a throw of a player, see
 * ss_carry_frame above. Body verbatim from code_7CA80.c:1070-1078 (matched, 0x68 bytes). */
RECOMP_PATCH void func_global_asm_8067A784(Actor *arg0, Actor *arg1, s16 arg2, f32 arg3, s16 arg4) {
    GlobalASMStruct27 *temp_v0;

    /* SS-INSTR BEGIN */
    ss_carry_note_throw(arg0, arg1, arg2, arg3, arg4);
    /* SS-INSTR END */
    temp_v0 = malloc(sizeof(GlobalASMStruct27));
    temp_v0->unk0 = arg2;
    temp_v0->unk4 = arg3;
    temp_v0->unk8 = arg4;
    func_global_asm_80679200(arg1, arg0, 0x4000, 0, 1, temp_v0);
}

/* The knockback's speed is not unkB8: cs 0x31's handler, below, rewrites PaaD->unk4 =
 * D_8075305C[k] (140) every frame of progress 0, and the movement (806CC8B8) runs on that. A
 * thrown Kong's flight measured 2026-12-20 with unkB8 set to 240 once: unkB8 read 140 again the
 * next frame and the Kong covered 3.6 units a frame, 31 units in 19 frames. So a thrown Kong's
 * speed is put in there instead, for as long as its throw is in flight. The heading (unkA = unkEE)
 * stays the game's: the same run showed unkEE turned by the walls, which is how a hurt Kong slides
 * along them rather than into them. */
static void ss_carry_knock_speed(f32 *speed) {
    s32 t = ss_carry_index(gCurrentActorPointer);
    SsThrow *th;
    if ((t < 0) || (ss_throw[t].stage < 2)) {
        return;
    }
    th = &ss_throw[t];
    *speed = (f32)th->forward;
    /* ...and the steering (806CCC54 -> 806CD424) clamps unkB8 to PaaD->unk38, a top speed the hurt
     * never sets: it keeps the one its last ordinary state left (806D024C and the like), DK's 140
     * here. So that is raised too for the flight, and put back on landing (ss_carry_frame). Measured
     * the same day with unk4 at 240 and the cap untouched: unkB8 stayed at 140. */
    if (!th->capped) {
        th->cap0 = extra_player_info_pointer->unk38;
        th->capped = 1;
    }
    if (extra_player_info_pointer->unk38 < *speed) {
        extra_player_info_pointer->unk38 = *speed;
    }
}

extern f32 D_global_asm_8075305C[];
extern s16 D_global_asm_807FD584;
extern s32 handleInputsForControlState(s32 arg0);
extern void func_global_asm_806DF494(s16 *arg0, s16 arg1, s16 arg2);
extern void func_global_asm_806CFF9C(Actor *arg0);
extern void func_global_asm_806CC8B8(void);

/* @recomp: Splitscreen - Kongs carry Kongs (2026-12-20): a thrown Kong's knockback runs at its
 * thrower's barrel speed, see ss_carry_knock_speed above. cs 0x31's handler (the state table at
 * 0x80750B50 holds 806D6F64 for it, read at runtime the same day). Body verbatim from
 * code_D78D0.c:1475-1497 (matched, 0x134 bytes). */
RECOMP_PATCH void func_global_asm_806D6F64(void) {
    setAction(0x3C, NULL, cc_player_index);
    gCurrentActorPointer->unk64 |= 0x200;
    switch (gCurrentActorPointer->control_state_progress) {
        case 0:
            handleInputsForControlState(3);
            extra_player_info_pointer->unk4 = D_global_asm_8075305C[D_global_asm_807FD584];
            /* SS-INSTR BEGIN */
            ss_carry_knock_speed(&extra_player_info_pointer->unk4);
            /* SS-INSTR END */
            extra_player_info_pointer->unkA = gCurrentActorPointer->unkEE;
            func_global_asm_806DF494(&gCurrentActorPointer->y_rotation, ((gCurrentActorPointer->unkEE + 0x800) & 0xFFF), extra_player_info_pointer->unk48 << 1);
            break;
        case 1:
            handleInputsForControlState(3);
            extra_player_info_pointer->unk4 = 0.0f;
            gCurrentActorPointer->unkB8 = 0.0f;
            break;
        case 2:
            func_global_asm_806CFF9C(gCurrentActorPointer);
            break;
    }
    func_global_asm_806CC8B8();
    renderActor(gCurrentActorPointer, 0);
}
#undef malloc

/* The free-roam bonus games that run with every player at once (the mod's whitelist,
 * splitscreen_main.c "Free-roam bonus minigames"). Listed by map because their map property word
 * does NOT carry the minigame bit 0x400 that the knock-out was first gated on: read from the ROM
 * (D_global_asm_8074482C[map].unk0, 2026-12-19), Mad Maze Maul / Stealthy Snoop / Stash Snatch are
 * 0x404884-0x404A86 and Splish-Splash Salvage / Speedy Swing Sortie 0x4802; only the ten battle
 * arenas have 0x400 (Beaver Brawl 0x1120602). Until then ss_minigame_coop_tick - written for
 * exactly these games, and reached only from their controller - returned at its gate every frame,
 * so player 1's fall or capture still failed the game for everyone and nobody else's counted. */
static u8 ss_map_is_simultaneous_bonus(Maps map) {
    switch (map) {
        case MAP_MAD_MAZE_MAUL_EASY:
        case MAP_MAD_MAZE_MAUL_NORMAL:
        case MAP_MAD_MAZE_MAUL_HARD:
        case MAP_MAD_MAZE_MAUL_INSANE:
        case MAP_STEALTHY_SNOOP_VERY_EASY:
        case MAP_STEALTHY_SNOOP_EASY:
        case MAP_STEALTHY_SNOOP_NORMAL:
        case MAP_STEALTHY_SNOOP_NORMAL_NO_LOGO:
        case MAP_STEALTHY_SNOOP_HARD:
        case MAP_STASH_SNATCH_EASY:
        case MAP_STASH_SNATCH_NORMAL:
        case MAP_STASH_SNATCH_HARD:
        case MAP_STASH_SNATCH_INSANE:
        case MAP_SPLISH_SPLASH_SALVAGE_EASY:
        case MAP_SPLISH_SPLASH_SALVAGE_NORMAL:
        case MAP_SPLISH_SPLASH_SALVAGE_HARD:
        case MAP_SPEEDY_SWING_SORTIE_EASY:
        case MAP_SPEEDY_SWING_SORTIE_NORMAL:
        case MAP_SPEEDY_SWING_SORTIE_HARD:
            return TRUE;
        default:
            return FALSE;
    }
}

/* A death (the end of the death sequence, patched 80712830 - not a fall out of the map, which
 * reaches ss_coop_death through 80026D40) in a free-roam bonus game. A safety net only: every one
 * of these maps also carries 0x800, which makes func_global_asm_806C9974 ignore health changes
 * (code_CC800.c:711), so damage cannot kill there - measured 2026-12-19, an instant-kill hit on
 * Mad Maze Maul left health at 4. Those games are lost by falling, being caught or the timer,
 * which is ss_minigame_coop_tick's job. 1: knocked out, the others
 * play on. 2: the last player still in died - the caller runs single player's own death exit,
 * func_global_asm_805FF1B0, which for a bonus map resolves the level through the barrel's return
 * record (getLevelIndex, code_3C10.c:254) and restarts it, exactly as a lone player's death there
 * does. 0: not this case. */
static s32 ss_coop_bonus_death(Actor *pl, s32 idx) {
    if (!ss_adventure_splitscreen() || !ss_map_is_simultaneous_bonus(current_map) || (idx < 0) || (idx >= 4)) {
        return 0;
    }
    if (ss_others_in(idx)) {
        ss_knock_out(pl, idx, "death");
        return 1;
    }
    if (D_global_asm_8076A0B1 & 1) {
        return 1; /* exit already asked for: asking again every frame stalls it (see 80712830) */
    }
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=knockout why=death last=1\n",
        (int)current_map, (int)cc_number_of_players, (int)idx);
    return 2;
}

/* Every Adventure-splitscreen death ends here (patched 80712830 and 80026D40). */
static void ss_coop_death(Actor *pl, s32 idx) {
    if ((D_global_asm_807FBB64 & 0x400) && (idx >= 0) && (idx < 4)) {
        if (ss_others_in(idx)) {
            ss_knock_out(pl, idx, "death");
            return;
        } else {
            Maps map;
            s32 exit;
            /* Once is enough. A fall off an arena reaches here through the out-of-bounds path
             * (code_CEAE0.c:590-603 -> 80026D40) on EVERY frame until the map changes: measured
             * 2026-12-19 (autotest arena_lose, 4P), 252 exit requests from player 4 in Beaver
             * Brawl before the load, each re-running 805FF378 and its transition bookkeeping. */
            if (D_global_asm_8076A0B1 & 1) {
                return;
            }
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=knockout last=1\n",
                (int)current_map, (int)cc_number_of_players, (int)idx);
            pl->control_state_progress++;
            func_global_asm_805FF800(&map, &exit);
            func_global_asm_805FF378(map, exit);
            return;
        }
    }
    ss_coop_respawn(pl, idx);
}

/* --- Co-op boss fights (2026-12-08) ---------------------------------------------------------
 *
 * User's spec (play-test 2026-11-28): one shared, multiplayer fight; a player who dies "sees a
 * black screen until all active players are out (the attempt fails) or one wins"; only the
 * entering player has to be the boss's Kong. The mod (splitscreen_main.c, map_is_coop_boss) makes
 * the seven level-boss maps multiplayer, every player as the boss Kong.
 *
 * Boss maps carry D_global_asm_807FBB64 & 1, and vanilla death there leaves for Troff 'n' Scoff
 * (or the mill for the spider, or the Isles for K. Rool) - func_global_asm_80712830's first
 * branch. That branch runs before the 0x400 (minigame) one, so the minigame knock-out never saw a
 * boss. TRUE here means "knocked out, the fight goes on"; FALSE means "run the vanilla exit" -
 * which is also the last player out, so a lost fight ends exactly as in single player.
 *
 * Only deaths. A fall out of the map's bounds takes the separate func_multiplayer_80026D40 path
 * (code_CEAE0.c:581-603), which in single player is a void-out respawn rather than a lost fight,
 * and stays a respawn here (ss_coop_death). */
static s32 ss_coop_boss_knockout(Actor *pl, s32 idx) {
    if (!ss_adventure_splitscreen() || (idx < 0) || (idx >= 4) || !ss_others_in(idx)) {
        return FALSE;
    }
    ss_knock_out(pl, idx, "boss");
    return TRUE;
}

/* --- Bonus minigames for every player (2026-12-08) ------------------------------------------
 *
 * User's spec (2026-11-01): "any minigame one player starts ... should start for ALL active
 * players"; the best result counts, ties to the starter; an attempt fails only when everyone is
 * out. Two tiers, because one map holds one game world:
 *
 *   SIMULTANEOUS - the free-roam games (Mad Maze Maul, Stealthy Snoop, Stash Snatch, Splish-Splash
 *     Salvage, Speedy Swing Sortie) are splitscreen-eligible maps (mod whitelist), everyone in at
 *     once as their own Kong. Their goal counters are already team totals: kills are the global
 *     enemies_killed and the coin counter is HUD item 0xB, which every player's HUD points at the
 *     single global D_global_asm_80750AC4 (hud.c:248-251). Reaching an exit is a trigger, and
 *     triggers fire for ANY player (func_global_asm_8072EA90 ORs over players). What only ever
 *     looked at player 1 was the controller's failure tests - see ss_minigame_coop_tick.
 *
 *   RELAY - games built around one player (crosshair games, the slot machine, Kremling Kosh,
 *     Beaver Bother, Minecart Mayhem...) stay single-player detours, but a failed attempt reloads
 *     the game for the next co-op player instead of leaving; anyone's win ends it. See
 *     ss_relay_*. */

/* The generic bonus-minigame controller func_bonus_80024158 (bonus/code_0.c:89-404) fails the
 * game on PLAYER 1 only (code_0.c:356-370, all gPlayerPointer): falling below y=0 (types 0, 1, 2,
 * 0x10), being caught (control state 0x73, set per player by func_global_asm_806EFDFC), and
 * crashing in type 3 (0x31). Players 2-4 could fall forever or be caught without consequence, and
 * player 1's fall ended it for everyone.
 *
 * Called from a us.toml hook at 0x80024B20, the controller's `case 0` (still running), inside its
 * own tick so gCurrentActorPointer is the controller, with a0 = its type (sp6F, 0x6F($sp)). Each
 * player still in is tested with vanilla's own conditions, in vanilla's order:
 *   - others still in  -> knocked out (ss_knock_out; the respawn also resets the state and height
 *                         the vanilla test reads, so player 1 being knocked out never trips it);
 *   - the last one in, player 1 -> nothing: vanilla's own test fails the game, exactly as alone;
 *   - the last one in, players 2-4 -> fail it here, with the same message vanilla would use. arg0
 *     is 0 rather than vanilla's 1: 1 swings a failure camera onto gPlayerPointer, who by now is
 *     player 1 waiting out a knock-out at the start.
 * Type 4 (Beaver Bother's hole, with its own sound and cutscene) is not reproduced: that game is a
 * relay game, never simultaneous. */
void ss_minigame_coop_tick(s32 type) {
    s32 i;

    /* Gated on the map list, not D_global_asm_807FBB64 & 0x400: these maps never carry that bit
     * (ss_map_is_simultaneous_bonus), so the 0x400 gate made this whole function dead code. */
    if (!ss_adventure_splitscreen() || !ss_map_is_simultaneous_bonus(current_map)) {
        return;
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        Actor *pl = character_change_array[i].playerPointer;
        u8 text = 0;
        const char *why = "";

        if (!character_change_array[i].does_player_exist || ss_out[i] || (pl == NULL)) {
            continue;
        }
        if (((type == 0) || (type == 1) || (type == 2) || (type == 0x10)) && (pl->y_position < 0.0f)) {
            text = 1;
            why = "fell";
        } else if (pl->control_state == 0x73) {
            text = (type == 1) ? 0x13 : 1;
            why = "caught";
        } else if ((type == 3) && (pl->control_state == 0x31)) {
            text = 0x14;
            why = "crashed";
        }
        if (text == 0) {
            continue;
        }
        if (ss_others_in(i)) {
            ss_knock_out(pl, i, why);
        } else if (i != 0) {
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=knockout why=%s last=1\n",
                (int)current_map, (int)cc_number_of_players, (int)i, why);
            func_bonus_800265C0(0, text);
            return;
        }
    }
}

/* The relay. A minigame that holds one player stays a single-player detour; when that attempt
 * FAILS, the same game is reloaded for the next co-op player who has not had a go, until someone
 * wins or everyone has tried. The starter goes first, so they keep the tie. Input in a detour is
 * the host's single-player merge (every controller drives player 0), so whoever is up simply uses
 * their own pad.
 *
 * Outcome: every bonus-overlay game ends through func_bonus_800264E0 (win) or 800265C0 (fail) -
 * the generic controller, the slot machine and Kremling Kosh, and this file's own patches of the
 * latter two - and us.toml hooks at their entries note which (ss_mg_note_result). The player's
 * win/fail state later leaves through func_global_asm_805FF898 (code_3C10.c:494), patched below
 * to reload instead on a failure. A death on a minigame map leaves through
 * func_global_asm_80712830's 0x400 branch instead, also patched.
 *
 * Reloading is safe for the way back: the bonus return record lives in D_global_asm_8076A160
 * with its return map in unk12, and the map load frees only records whose return map is the map
 * being loaded (func_global_asm_805FFEF8(current_map), code_450.c:1127) - the level's, never the
 * minigame's. Every attempt plays as the starter's Kong (see ss_relay_retry); the mod's
 * player-count decision leaves current_character_index[0] alone on a reload, because only a co-op
 * map captures an entering Kong. Positions and Kongs for the way back stay with the mod (saved when
 * the first attempt was entered). */
extern s32 current_exit;
static u8 ss_mg_result;         /* this attempt: 0 still going, 1 won, 2 failed */
static u8 ss_session_np;        /* co-op players on the last co-op frame; 0 = not a co-op session */
static u8 ss_session_kong[4];
static u8 ss_relay_on;
static Maps ss_relay_map;
static u8 ss_relay_np;
static u8 ss_relay_kong[4];
static u8 ss_relay_tried;       /* bit per player */

static u8 ss_map_is_relay_minigame(Maps map) {
    switch (map) {
        case MAP_KREMLING_KOSH_VERY_EASY:
        case MAP_KREMLING_KOSH_EASY:
        case MAP_KREMLING_KOSH_NORMAL:
        case MAP_KREMLING_KOSH_HARD:
        case MAP_TEETERING_TURTLE_TROUBLE_VERY_EASY:
        case MAP_TEETERING_TURTLE_TROUBLE_EASY:
        case MAP_TEETERING_TURTLE_TROUBLE_NORMAL:
        case MAP_TEETERING_TURTLE_TROUBLE_HARD:
        case MAP_BATTY_BARREL_BANDIT_EASY:
        case MAP_BATTY_BARREL_BANDIT_EASY_2:
        case MAP_BATTY_BARREL_BANDIT_NORMAL:
        case MAP_BATTY_BARREL_BANDIT_HARD:
        case MAP_BUSY_BARREL_BARRAGE_EASY:
        case MAP_BUSY_BARREL_BARRAGE_NORMAL:
        case MAP_BUSY_BARREL_BARRAGE_HARD:
        case MAP_BIG_BUG_BASH_VERY_EASY:
        case MAP_BIG_BUG_BASH_EASY:
        case MAP_BIG_BUG_BASH_NORMAL:
        case MAP_BIG_BUG_BASH_HARD:
        case MAP_SEARCHLIGHT_SEEK_VERY_EASY:
        case MAP_SEARCHLIGHT_SEEK_EASY:
        case MAP_SEARCHLIGHT_SEEK_NORMAL:
        case MAP_SEARCHLIGHT_SEEK_HARD:
        case MAP_KRAZY_KONG_KLAMOUR_EASY:
        case MAP_KRAZY_KONG_KLAMOUR_NORMAL:
        case MAP_KRAZY_KONG_KLAMOUR_HARD:
        case MAP_KRAZY_KONG_KLAMOUR_INSANE:
        case MAP_PERIL_PATH_PANIC_VERY_EASY:
        case MAP_PERIL_PATH_PANIC_EASY:
        case MAP_PERIL_PATH_PANIC_NORMAL:
        case MAP_PERIL_PATH_PANIC_HARD:
        case MAP_BEAVER_BOTHER_EASY:
        case MAP_BEAVER_BOTHER_NORMAL:
        case MAP_BEAVER_BOTHER_HARD:
        case MAP_MINECART_MAYHEM_EASY:
        case MAP_MINECART_MAYHEM_NORMAL:
        case MAP_MINECART_MAYHEM_HARD:
            return TRUE;
        default:
            return FALSE;
    }
}

/* From the us.toml hooks at the entries of func_bonus_800264E0 (a0 = 1) and 800265C0 (a0 = 2). */
void ss_mg_note_result(s32 result) {
    ss_mg_result = (u8)result;
}

/* Krusha (2026-11-27) only exists in co-op: on a single-player detour he plays as Chunky, whose
 * record and content are his (the mod's own detour rule). */
static u8 ss_relay_detour_kong(u8 kong) {
    return (kong == 5) ? 4 : kong;
}

/* Once per frame, from ss_pause_update. */
static void ss_relay_frame(u8 new_map) {
    s32 i;

    if (new_map) {
        ss_mg_result = 0;
    }
    if (ss_adventure_splitscreen()) {
        /* The co-op session as it stands; a transform (6/7) keeps the Kong recorded before it. */
        ss_session_np = (cc_number_of_players > 4) ? 4 : cc_number_of_players;
        for (i = 0; i < ss_session_np; i++) {
            if (current_character_index[i] <= 5) {
                ss_session_kong[i] = current_character_index[i];
            }
        }
        ss_relay_on = FALSE;
        return;
    }
    /* Mid-load (func_global_asm_806C7C10 NULLs the array before it reallocates it, with the
     * player count possibly still the old map's): decide nothing, or the session that has to start
     * the relay could be cleared before the minigame's first frame. */
    if (character_change_array == NULL) {
        return;
    }
    if ((cc_number_of_players == 1) && gameIsInAdventureMode() && ss_map_is_relay_minigame(current_map)) {
        if (!ss_relay_on && (ss_session_np >= 2)) {
            s32 starter = 0;
            ss_relay_on = TRUE;
            ss_relay_map = current_map;
            ss_relay_np = ss_session_np;
            for (i = 0; i < ss_relay_np; i++) {
                ss_relay_kong[i] = ss_session_kong[i];
            }
            /* The mod spawned the detour as the Kong who walked in. */
            for (i = ss_relay_np - 1; i >= 0; i--) {
                if (ss_relay_detour_kong(ss_relay_kong[i]) == current_character_index[0]) {
                    starter = i;
                }
            }
            ss_relay_tried = 1 << starter;
            recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=relay start players=%d kong=%d\n",
                (int)current_map, (int)cc_number_of_players, (int)starter, (int)ss_relay_np,
                (int)current_character_index[0]);
        }
        /* Consumed: only a co-op map can start a relay. */
        ss_session_np = 0;
        return;
    }
    ss_session_np = 0;
    ss_relay_on = FALSE;
}

/* A failed attempt: reload the game for the next player who has not tried. TRUE if it did. */
static s32 ss_relay_retry(const char *why) {
    s32 i;
    u8 kong;

    if (!ss_relay_on || (current_map != ss_relay_map) || (cc_number_of_players != 1)) {
        return FALSE;
    }
    for (i = 0; i < ss_relay_np; i++) {
        if (!(ss_relay_tried & (1 << i))) {
            break;
        }
    }
    if (i >= ss_relay_np) {
        recomp_printf("[SS] t=0 m=%d np=%d p=* ev=relay done result=fail why=%s tried=%X\n",
            (int)current_map, (int)cc_number_of_players, why, (unsigned)ss_relay_tried);
        ss_relay_on = FALSE;
        return FALSE;
    }
    ss_relay_tried |= 1 << i;
    /* Same Kong, next player's turn on the (merged) controls. Not their own Kong: a minigame's
     * or race's reward golden banana is tagged to one Kong (race research 2026-12-08:
     * code_135D30.c:43, 56, 103), so a different Kong could win a banana it cannot collect - and
     * a race waits for that flag before it exits. It also matches the boss rule (everyone as the
     * required Kong) and leaves current_character_index[0] alone mid-fade. */
    kong = current_character_index[0];
    ss_mg_result = 0;
    recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=relay next kong=%d why=%s\n",
        (int)current_map, (int)cc_number_of_players, (int)i, (int)kong, why);
    func_global_asm_805FF378(current_map, current_exit);
    return TRUE;
}

/* At func_global_asm_805FF898: TRUE when a failed attempt was turned into a retry. */
static s32 ss_relay_on_exit(void) {
    if (!ss_relay_on || (current_map != ss_relay_map)) {
        return FALSE;
    }
    if (ss_mg_result == 2) {
        return ss_relay_retry("fail");
    }
    recomp_printf("[SS] t=0 m=%d np=%d p=* ev=relay done result=%s tried=%X\n",
        (int)current_map, (int)cc_number_of_players, (ss_mg_result == 1) ? "win" : "quit",
        (unsigned)ss_relay_tried);
    ss_relay_on = FALSE;
    return FALSE;
}

/* The minigame exit (code_3C10.c:494-506, matched, 0x60 bytes); verbatim apart from the relay. */
extern void func_global_asm_805FFEF8(Maps map);
extern int gameIsInSnidesBonusGameMode(void);

RECOMP_PATCH void func_global_asm_805FF898(void) {
    Maps map;
    s32 exit;

    /* SS-INSTR BEGIN */
    if (ss_relay_on_exit()) {
        return;
    }
    /* SS-INSTR END */
    if (func_global_asm_805FF800(&map, &exit)) {
        func_global_asm_805FFEF8(current_map);
        func_global_asm_805FF378(map, exit);
        return;
    }
    if (gameIsInSnidesBonusGameMode()) {
        func_global_asm_805FF378(MAP_SNIDES_HQ, 0);
    }
}

/* The boss door's Kong check, prop-script condition 0x06 (propScripts.c:3272-3280, matched,
 * 0x68 bytes = 26 instructions). Vanilla compares the level's boss Kong with
 * current_character_index[0] - player 1 - so in co-op the door stayed shut unless PLAYER 1 was the
 * boss Kong, whoever stood at it (user, 2026-11-28: "both players must be the correct Kong and
 * enter together", reported as a bug; ARCHITECTURE.md "Still open" item 2).
 *
 * In Adventure splitscreen it is TRUE when ANY player is the boss Kong. Not "the player at the
 * door": the condition carries no acting player (as for condition 0x19), and when the script
 * evaluates it is not known - nearest-to-the-prop would be a guess at load time, when everyone is
 * stacked on one arrival point. "Any" cannot keep the door shut on the right Kong. Whoever then
 * walks in, everyone spawns as the boss Kong (the mod reads the same table at the transition), so
 * a wrong Kong slipping through cannot put the wrong Kong in the fight. Krusha counts as Chunky,
 * whose boss content is his (§7). */
extern u8 D_global_asm_807446F0[];

RECOMP_PATCH u8 func_global_asm_8064EB9C(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    s32 levelIndex = getLevelIndex(D_global_asm_8076A0AB, FALSE);
    s32 temp;
    if (levelIndex >= 8) {
        levelIndex = 0;
    }
    temp = D_global_asm_807446F0[levelIndex];
    /* SS-INSTR BEGIN */
    if (ss_adventure_splitscreen()) {
        s32 i;
        for (i = 0; i < cc_number_of_players && i < 4; i++) {
            s32 kong;
            if (!character_change_array[i].does_player_exist) {
                continue;
            }
            kong = current_character_index[i];
            if (kong == 5) { /* Krusha */
                kong = 4;
            }
            if (kong == temp) {
                return TRUE;
            }
        }
        return FALSE;
    }
    /* SS-INSTR END */
    return temp == current_character_index[0];
}

/* End of the death sequence (code_114270.c:495-533, matched); verbatim apart from routing an
 * Adventure-splitscreen death on a minigame map through ss_coop_death, and a boss death through
 * ss_coop_boss_knockout. Its multiplayer branch already goes to the patched
 * func_multiplayer_80026D40 below. */
extern void func_global_asm_805FF1B0(s32 exit);
extern u32 D_global_asm_807FBB68;
void func_multiplayer_80026D40(Actor *arg0, s32 playerIndex); /* patched below */

RECOMP_PATCH void func_global_asm_80712830(Actor *arg0, s32 exit) {
    Actor *temp_a2; // TODO: This is just padding too... hmm
    Maps map;
    s32 stackpad;
    Maps sp20;
    s32 sp1C;

    func_global_asm_80709464(exit);
    if (D_global_asm_807FBB64 & 1) {
        /* SS-INSTR BEGIN */
        /* @recomp: Splitscreen - a boss death knocks that player out while anyone is still
         * fighting (2026-12-08); the last one out takes the vanilla exit below. */
        if (ss_coop_boss_knockout(arg0, exit)) {
            return;
        }
        /* The last one out asks for the exit ONCE (2026-12-19). In multiplayer the death state's
         * handler, func_global_asm_806D7A28, calls this function on every frame once its
         * progress passes 3 (code_D78D0.c:1738-1742, `cc_number_of_players >= 2`) - harmless in
         * Kong Battle, whose deaths take the 80026D40 respawn below, but on a boss map each call
         * re-ran 805FF378, and that resets the pre-load countdown D_global_asm_8076A0B2 to 3
         * (code_3C10.c:367-375) which the main loop lowers by one a frame and loads at 0
         * (code_450.c:335, 379-381): the exit never started. It sat until the u8 progress, bumped
         * here each time, wrapped through 255 and restarted the death (measured, autotest
         * boss_win 4P: exit to Troff 'n' Scoff pending for 250+ ticks, then a crash in a
         * knocked-out player's floor collision, func_global_asm_806686F4). */
        if (ss_adventure_splitscreen() && (D_global_asm_8076A0B1 & 1)) {
            return;
        }
        /* SS-INSTR END */
        arg0->control_state_progress++;
        if (D_global_asm_807FBB68 & 2) {
            // K. Rool: Reset Tiny Phase Progress Flags and Round Counter
            setFlag(TEMPFLAG_RESET_TINY_PHASE, TRUE, FLAG_TYPE_TEMPORARY);
            map = MAP_DK_ISLES_OVERWORLD;
            exit = 0xC;
        } else {
            map = MAP_TROFF_N_SCOFF;
            if (current_map == MAP_FUNGI_SPIDER) {
                map = MAP_FUNGI_REAR_PART_OF_MILL;
                exit = 1;
            } else {
                exit = 2;
            }
        }
        func_global_asm_805FF378(map, exit);
        return;
    }
    if (D_global_asm_807FBB64 & 0x400) {
        /* @recomp: Splitscreen - knock-out instead of ending the minigame for everyone. */
        if (ss_adventure_splitscreen()) {
            ss_coop_death(arg0, exit);
            return;
        }
        arg0->control_state_progress++;
        /* SS-INSTR BEGIN */
        /* @recomp: Splitscreen - a death in a relay minigame is a failed attempt (2026-12-08). */
        if (ss_relay_retry("death")) {
            return;
        }
        /* SS-INSTR END */
        func_global_asm_805FF800(&sp20, &sp1C);
        func_global_asm_805FF378(sp20, sp1C);
        return;
    }
    /* SS-INSTR BEGIN */
    /* @recomp: Splitscreen - a death in a free-roam bonus game knocks that player out; the last
     * one out takes single player's death exit (2026-12-19, see ss_coop_bonus_death). */
    switch (ss_coop_bonus_death(arg0, exit)) {
        case 1:
            return;
        case 2:
            func_global_asm_805FF1B0(exit);
            return;
        default:
            break;
    }
    /* SS-INSTR END */
    if (cc_number_of_players >= 2) {
        func_multiplayer_80026D40(arg0, exit);
    } else {
        func_global_asm_805FF1B0(exit);
    }
}

/* Kong Battle's respawn (multiplayer/code_0.c:1169-1180, matched); verbatim apart from the
 * Adventure branch. */
extern u32 D_global_asm_807552E8;
extern s32 func_multiplayer_80024254(s32 playerIndex);
extern s32 func_multiplayer_80026BD8(s32 arg0);
extern void func_global_asm_806C9434(s32 arg0);
/* setAction is declared in patches_ui.h. */

RECOMP_PATCH void func_multiplayer_80026D40(Actor *arg0, s32 playerIndex) {
    if (ss_adventure_splitscreen()) {
        ss_coop_death(arg0, playerIndex);
        return;
    }
    if ((D_global_asm_807552E8 == 4) && (func_multiplayer_80024254(playerIndex) == 0)) {
        D_global_asm_807FC950[playerIndex].health = 0;
        arg0->control_state_progress++;
        setAction(0x5B, NULL, playerIndex);
        arg0->noclip_byte = 1;
    } else {
        func_global_asm_806C9434(func_multiplayer_80026BD8(playerIndex));
        character_change_array[playerIndex].unk2DC.unk6 |= 1;
        func_global_asm_806CFF9C(arg0);
    }
}

/* Kong Battle's death scoring (multiplayer/code_0.c:1112-1129). In Adventure it docked coins
 * (case 2) and instrument ammo (cases 4/5) on death, depending on whatever Kong Battle setting
 * was left in D_global_asm_807552E8, and set the dying Kong's noclip_byte. */
extern void func_multiplayer_800269C8(u8 playerIndex, s8 arg1);

RECOMP_PATCH void func_multiplayer_80026B0C(s32 playerIndex) {
    Actor *player;

    if (ss_adventure_splitscreen()) {
        return;
    }
    player = character_change_array[playerIndex].playerPointer;
    player->noclip_byte = 0xC;
    switch (D_global_asm_807552E8) {
        case 2:
            changeCollectableCount(1, playerIndex, -3);
            break;
        case 5:
            changeCollectableCount(7, playerIndex, -64);
            // fallthrough
        case 3:
            func_multiplayer_800269C8(playerIndex, 0);
            break;
        case 4:
            changeCollectableCount(7, playerIndex, -1);
            break;
    }
}

/* Kong Battle's crowd-noise request (multiplayer/code_0.c:1061-1063): writes overlay data. */
extern u8 D_multiplayer_80026F70;

RECOMP_PATCH void func_multiplayer_800268C0(u8 arg0) {
    if (ss_adventure_splitscreen()) {
        return;
    }
    D_multiplayer_80026F70 |= arg0;
}

/* Kong Battle's hit tally (multiplayer/code_0.c:1182-1205). */
extern Actor *func_global_asm_806C9FD8(Actor *arg0);

RECOMP_PATCH void func_multiplayer_80026E20(u8 playerIndex, s8 arg1) {
    Actor *temp_v0;
    PlayerAdditionalActorData *PaaD;
    s32 temp[3];
    PlayerProgress *PP;
    CharacterChange *CC;

    if (ss_adventure_splitscreen()) {
        return;
    }
    PP = &D_global_asm_807FC950[playerIndex];
    CC = &character_change_array[playerIndex];
    if ((PP->health + PP->unk2FD) > 0) {
        if (CC->unk2A0 != NULL) {
            temp_v0 = func_global_asm_806C9FD8(CC->unk2A0);
            if (temp_v0 != NULL) {
                if (temp_v0->interactable == 1) {
                    PaaD = temp_v0->PaaD;
                    if ((PP->health + PP->unk2FD + arg1) <= 0) {
                        D_global_asm_807FC950[PaaD->unk1A4].unk2FE[playerIndex]++;
                    }
                }
            }
        }
    }
    if (D_global_asm_807552E8 == 3 || D_global_asm_807552E8 == 5) {
        func_multiplayer_800269C8(playerIndex, arg1);
    }
}

/* @recomp: Splitscreen - Start opens a PERSONAL pause in Adventure splitscreen (see above).
 * Body verbatim from code_E4090.c:2001-2011 (matched); only the action on success differs. */
extern f32 D_global_asm_807FD888;
extern u8 D_global_asm_807FC8B9;
extern u8 func_global_asm_8061CB50(void);
extern s32 func_global_asm_8062919C(void);
extern s32 func_global_asm_806291A8(void);
extern int gameIsInMysteryMenuMinigameMode(void);
typedef struct {
    u8 pad0[0x2C];
    u16 unk2C;
    u8 pad2E[0x34 - 0x2E];
} SsInputState; /* layout of Struct807FD610 (variables.h:141-157) up to what is read here */
extern SsInputState D_global_asm_807FD610[];

RECOMP_PATCH void func_global_asm_806E6234(void) {
    if ((D_global_asm_807FD610[cc_player_index].unk2C & START_BUTTON)
        && !func_global_asm_8061CB50()
        && (D_global_asm_807FD888 == 0.0f)
        && (gameIsInAdventureMode() || gameIsInMysteryMenuMinigameMode() || gameIsInDKTVMode())
        && !func_global_asm_8062919C()
        && !func_global_asm_806291A8()) {
        if (ss_adventure_splitscreen()) {
            ss_pause_open(cc_player_index);
            return;
        }
        D_global_asm_807FC8B9 = cc_player_index;
        global_properties_bitfield |= 1;
    }
}

/* Maps judged on minigame coins that run in Adventure co-op: the two beetle races and the Jungle
 * Japes minecart ride (the mod's map_coop_race_kong list). */
extern s16 D_global_asm_80750AC4;
static s32 ss_hud_shows_minigame_coins(void) {
    return (current_map == MAP_AZTEC_BEETLE_RACE) || (current_map == MAP_CAVES_BEETLE_RACE) ||
           (current_map == MAP_JAPES_MINECART);
}

Gfx *ss_adventure_hud(Gfx *dl) {
    static u8 ss_hud_logged_np = 0;
    char buf[12];
    s32 i;
    s32 health, full, half, value, homing;
    s16 x, y, x0, y0, x1, y1;
    u8 alpha;
    f32 fh;

    if (!ss_adventure_splitscreen()) {
        return dl;
    }
    /* Hidden while paused (Monkey Smash's own gate, func_multiplayer_80025264) and during
     * cutscenes, where 1P hides its HUD too. */
    if ((global_properties_bitfield & 3) || (is_cutscene_active == 1)) {
        return dl;
    }
    if (ss_hud_pip_full == NULL) {
        /* One attempt per session; a failure is logged by ss_hud_load_pip and leaves no pips
         * rather than retrying (and loading) every frame. */
        static u8 ss_hud_tried = 0;
        if (!ss_hud_tried) {
            ss_hud_tried = 1;
            ss_hud_pip_full = ss_hud_load_pip(0xB9, ss_hud_pip_tex[0]);
            ss_hud_pip_half = ss_hud_load_pip(0xBA, ss_hud_pip_tex[1]);
        }
    }
    if (ss_hud_logged_np != cc_number_of_players) {
        ss_hud_logged_np = cc_number_of_players;
        recomp_printf("[SS] t=0 m=%d np=%d p=* ev=advhud pipfull=%X piphalf=%X r0=%d,%d,%d,%d\n",
            (int)current_map, (int)cc_number_of_players, (u32)ss_hud_pip_full, (u32)ss_hud_pip_half,
            (int)character_change_array[0].unk270[0], (int)character_change_array[0].unk270[1],
            (int)character_change_array[0].unk270[2], (int)character_change_array[0].unk270[3]);
    }

    /* The whole window, edge to edge: a plain full-screen scissor would be compressed back to the
     * 4:3 centre and clip anything anchored to a window edge (alignHUDTopBottom does the same). */
    gEXPushScissor(dl++);
    gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, D_global_asm_80744494);

    /* Knocked out of a minigame (ss_coop_death): that player's whole tile goes black until the
     * minigame ends one way or the other. Their HUD is skipped below. */
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        if (ss_out[i]) {
            s16 bx0 = character_change_array[i].unk270[0];
            s16 bx1 = character_change_array[i].unk270[2];
            gDPPipeSync(dl++);
            gDPSetCycleType(dl++, G_CYC_1CYCLE);
            gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
            gDPSetCombineMode(dl++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
            gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);
            dl = ss_hud_anchor_span(dl, bx0, bx1);
            gDPFillRectangle(dl++, bx0, character_change_array[i].unk270[1], bx1, character_change_array[i].unk270[3]);
            dl = ss_hud_anchor_end(dl);
        }
    }

    /* Health pips - render state from 800246EC. */
    if ((ss_hud_pip_full != NULL) && (ss_hud_pip_half != NULL)) {
        gDPPipeSync(dl++);
        gSPDisplayList(dl++, &D_1000118);
        gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_NOOP2);
        gDPSetCombineMode(dl++, G_CC_DECALRGBA, G_CC_DECALRGBA);
        gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
        gDPSetTextureFilter(dl++, G_TF_POINT);
        gDPSetTexturePersp(dl++, G_TP_NONE);
        for (i = 0; i < cc_number_of_players; i++) {
            if (!character_change_array[i].does_player_exist || ss_out[i]) {
                continue;
            }
            alpha = ss_hud_alpha(i);
            if (alpha == 0) {
                continue;
            }
            health = D_global_asm_807FC950[i].health;
            if (health <= 0) {
                continue;
            }
            full = health >> 1;
            half = health - (full << 1);
            x = character_change_array[i].unk270[0] + 10;
            y = character_change_array[i].unk270[1] + 8;
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, alpha);
            dl = ss_hud_anchor(dl, character_change_array[i].unk270[0]);
            if (full) {
                dl = ss_hud_pips(dl, &x, y, ss_hud_pip_full, full);
            }
            if (half) {
                dl = ss_hud_pips(dl, &x, y, ss_hud_pip_half, half);
            }
            dl = ss_hud_anchor_end(dl);
        }
    }

    /* Ammo and oranges - text state from 80024CA4. */
    fh = func_global_asm_806FD894(1);
    gDPPipeSync(dl++);
    gSPDisplayList(dl++, &D_1000118);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, &D_global_asm_807FDAC0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    gDPPipeSync(dl++);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    for (i = 0; i < cc_number_of_players; i++) {
        if (!character_change_array[i].does_player_exist || ss_out[i]) {
            continue;
        }
        alpha = ss_hud_alpha(i);
        if (alpha == 0) {
            continue;
        }
        x0 = character_change_array[i].unk270[0];
        y0 = character_change_array[i].unk270[1];
        x1 = character_change_array[i].unk270[2];
        y1 = character_change_array[i].unk270[3];
        if ((x1 <= x0) || (y1 <= y0)) {
            continue;
        }
        y = y1 - (s16)((8.0f + fh) * 0.5f) - 4;

        homing = func_global_asm_806F8AD4(3, i);
        value = homing ? homing : func_global_asm_806F8AD4(2, i);
        if (homing) {
            gDPSetPrimColor(dl++, 0, 0, 0x64, 0x1E, 0x00, alpha);
        } else {
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, alpha);
        }
        ss_hud_itoa(value, buf);
        dl = ss_hud_anchor(dl, x0);
        dl = printStyledText(dl, 1, (x0 + 8) * 8, y * 8, (u8 *)buf, 4);
        dl = ss_hud_anchor_end(dl);

        gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xA0, 0x20, alpha);
        ss_hud_itoa(func_global_asm_806F8AD4(4, i), buf);
        x = x1 - (s16)((getCenterOfString(1, (u8 *)buf) + 8) * 0.5f) - 4;
        dl = ss_hud_anchor(dl, x1);
        dl = printStyledText(dl, 1, x * 8, y * 8, (u8 *)buf, 4);
        dl = ss_hud_anchor_end(dl);

        /* Minigame coins, top-right (2026-12-20). The beetle races and the Japes minecart ride are
         * judged on the coins collected (HUD item 0xB, the one global D_global_asm_80750AC4 every
         * player's HUD points at - a team total), and 1P shows them through
         * func_global_asm_806F8BC4(0xB, ...), which is a no-op with 2+ players (hud.c:336) - so in
         * co-op nobody could see the count the result depends on. Gold, so it is not read as
         * oranges. */
        if (ss_hud_shows_minigame_coins()) {
            gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xD7, 0x00, alpha);
            ss_hud_itoa((u16)D_global_asm_80750AC4, buf);
            x = x1 - (s16)((getCenterOfString(1, (u8 *)buf) + 8) * 0.5f) - 4;
            dl = ss_hud_anchor(dl, x1);
            dl = printStyledText(dl, 1, x * 8, (y0 + 6) * 8, (u8 *)buf, 4);
            dl = ss_hud_anchor_end(dl);
        }
    }
    gDPPipeSync(dl++);
    /* Personal pause menus, over their own tiles. */
    for (i = 0; i < cc_number_of_players && i < 4; i++) {
        if (ss_pause[i].open) {
            dl = ss_pause_draw(dl, i);
        }
    }
    gEXPopScissor(dl++);
    return dl;
}

/* --- Full-screen dialogue ------------------------------------------------------------------
 *
 * Symptom (user, 2026-10-29): Squawks' text cannot be read in splitscreen; asked for it to go
 * full-screen like the shops and cutscene maps (which are full-screen because they are
 * single-player maps - the fork drops to one player there).
 *
 * Cause. The text bubble (func_global_asm_806A5868 ticks it, queues func_global_asm_806A4284 on
 * text-overlay layer 3) is a fixed-size box positioned by projecting the speaker and then
 * clamped to character_change_array[0].unk270 - player 1's viewport only (code_A8400.c:277-280,
 * func_global_asm_806A4DDC). It is a 1P presentation squeezed into one split.
 *
 * Fix: while a bubble is up, render ONE full-screen view, the way vanilla's own single-screen
 * multiplayer mode does (D_global_asm_80750AB8 == 1 -> D_global_asm_80750AB4 = 1,
 * func_global_asm_806C7C10). Two pieces:
 *   1. character_change_array[0]'s viewport (unk270, and the derived unk278/unk27A/unk280
 *      width/height/aspect, as func_global_asm_805FD088 itself recomputes them) becomes the union
 *      of every player's viewport. This is applied at the END of a draw and so is in place for
 *      the next frame's func_global_asm_805FCA94, which builds the per-player perspective from
 *      unk280 BEFORE this draw runs (code_450.c:424/428 then :450) - so no frame is drawn with
 *      a stale aspect. The bubble's clamp then sees the whole screen too.
 *   2. D_global_asm_80750AB4 = 1 for the duration of the viewport loop ONLY. The loop
 *      (func_global_asm_8062BF24, unmatched) re-reads that byte as its bound every iteration
 *      (0x8062BFBC/0x8062C160, RecompiledFuncs), so only viewport 0 is drawn. It is NOT left at 1
 *      across the update: code_36880.c:1683 mallocs per-prop buffers sized by it, and a prop
 *      initialised while it read 1 would be overrun once it went back to N. The other render
 *      readers just loop fewer times; patches_matrix.c's AB4 == 1 path only caches an alpha
 *      that is never read again once AB4 is back to N.
 *      2026-12-19: restricting it to the loop was not enough. Sprites are spawned DURING the
 *      draw, and sprite creation (code_119370.c:335) sizes per-view buffers by AB4 too: 4P
 *      crashed (Japes) and hung (Caves) as the split came back. The loop now tells the host the
 *      true count and both allocators use it - see ss_fs_alloc_views in recomp_api.cpp.
 * Viewport 0 is player 1's camera. During a cutscene every camera runs the cutscene bank (see
 * ss_cs_cam, patches_interpolation.c), so it shows the scene whoever triggered it. Tag Barrel
 * cutscenes, which ss_cs_cam scopes to the occupant, are excluded - the others keep playing.
 *
 * The switch latches for the rest of the cutscene once a bubble has appeared, so the screen does
 * not flick back to split between lines of dialogue. Restoration checks that
 * character_change_array and the map are the ones it saved from, so a map change mid-dialogue
 * (which rebuilds the array from func_global_asm_806C7C94) is never overwritten. */
DECLARE_FUNC(void, recomp_ss_set_fs_views, u8);
static u8 ss_fs_active = 0;
static u8 ss_fs_latched = 0;
static u8 ss_fs_bubble_this_frame = 0;  /* set by ss_fs_sample at the top of each draw */
static CharacterChange *ss_fs_cc = NULL;
static Maps ss_fs_map;
static s16 ss_fs_saved270[4];
static s16 ss_fs_saved278;
static s16 ss_fs_saved27A;
static f32 ss_fs_saved280;

static u8 ss_fs_bubble_queued(void) {
    u8 i;
    for (i = 0; (i < D_global_asm_807501E0) && (i < 8); i++) {
        if (D_global_asm_807FC630[i].fn == func_global_asm_806A4284) {
            return TRUE;
        }
    }
    return FALSE;
}

static void ss_fs_restore(void) {
    s32 k;
    if (!ss_fs_active) {
        return;
    }
    ss_fs_active = 0;
    if ((character_change_array == ss_fs_cc) && (current_map == ss_fs_map) && (ss_fs_cc != NULL)) {
        for (k = 0; k < 4; k++) {
            ss_fs_cc[0].unk270[k] = ss_fs_saved270[k];
        }
        ss_fs_cc[0].unk278 = ss_fs_saved278;
        ss_fs_cc[0].unk27A = ss_fs_saved27A;
        ss_fs_cc[0].unk280 = ss_fs_saved280;
    }
    recomp_printf("[SS] t=0 m=%d np=%d p=* ev=dialogfs on=0 restored=%d r0=%d,%d,%d,%d\n",
        (int)current_map, (int)cc_number_of_players, (int)(character_change_array == ss_fs_cc),
        (character_change_array != NULL) ? (int)character_change_array[0].unk270[0] : -1,
        (character_change_array != NULL) ? (int)character_change_array[0].unk270[1] : -1,
        (character_change_array != NULL) ? (int)character_change_array[0].unk270[2] : -1,
        (character_change_array != NULL) ? (int)character_change_array[0].unk270[3] : -1);
}

static void ss_fs_apply(void) {
    CharacterChange *cc = character_change_array;
    s16 x0, y0, x1, y1;
    s32 i, k;

    x0 = cc[0].unk270[0];
    y0 = cc[0].unk270[1];
    x1 = cc[0].unk270[2];
    y1 = cc[0].unk270[3];
    for (i = 1; i < cc_number_of_players; i++) {
        x0 = MIN(x0, cc[i].unk270[0]);
        y0 = MIN(y0, cc[i].unk270[1]);
        x1 = MAX(x1, cc[i].unk270[2]);
        y1 = MAX(y1, cc[i].unk270[3]);
    }
    if ((x1 <= x0) || (y1 <= y0)) {
        return;
    }
    for (k = 0; k < 4; k++) {
        ss_fs_saved270[k] = cc[0].unk270[k];
    }
    ss_fs_saved278 = cc[0].unk278;
    ss_fs_saved27A = cc[0].unk27A;
    ss_fs_saved280 = cc[0].unk280;
    ss_fs_cc = cc;
    ss_fs_map = current_map;
    cc[0].unk270[0] = x0;
    cc[0].unk270[1] = y0;
    cc[0].unk270[2] = x1;
    cc[0].unk270[3] = y1;
    cc[0].unk278 = x1 - x0;
    cc[0].unk27A = y1 - y0;
    cc[0].unk280 = (f32)cc[0].unk278 / (f32)cc[0].unk27A;
    ss_fs_active = 1;
    recomp_printf("[SS] t=0 m=%d np=%d p=* ev=dialogfs on=1 cs=%d idx=%d csf=%d bubble=%d r0=%d,%d,%d,%d saved=%d,%d,%d,%d\n",
        (int)current_map, (int)cc_number_of_players, (int)is_cutscene_active,
        (int)D_global_asm_807476F4, (int)D_global_asm_807F5CF4, (int)ss_fs_bubble_this_frame,
        (int)x0, (int)y0, (int)x1, (int)y1,
        (int)ss_fs_saved270[0], (int)ss_fs_saved270[1], (int)ss_fs_saved270[2], (int)ss_fs_saved270[3]);
}

/* @recomp: Splitscreen probe (2026-11-01) - "player 2's camera is always tilted slightly off
 * horizontal" (user, 3 players). Roll in the view comes from the up vector the camera tick writes
 * into character_change_array[CaaD->unkFB].look_at_up_* (func_global_asm_8061DBD4, called from
 * code_8F4B0.c:678), and that tick eases the camera's z_rotation toward its TRACKED actor's
 * (CaaD->unk0) z_rotation. So per player: the up vector (x1000), the camera's and the Kong's
 * z_rotation, the camera's owner index unkFB, whether the tracked actor is this player's own
 * Kong, and the viewport/aspect. A heartbeat every 120 frames per player, gated on
 * cc_number_of_players >= 2 so Kong Battle records the same fields as a baseline. Remove once
 * settled. */
static void ss_cam_probe(void) {
    static u32 ss_cp_frame = 0;
    CharacterChange *cc;
    Actor *pl;
    Actor *cam;
    CameraPaad *caad;
    s32 i;

    if ((cc_number_of_players < 2) || (character_change_array == NULL)) {
        return;
    }
    ss_cp_frame++;
    if ((ss_cp_frame % 120) != 0) {
        return;
    }
    for (i = 0; i < cc_number_of_players; i++) {
        cc = &character_change_array[i];
        pl = cc->playerPointer;
        if (!cc->does_player_exist || (pl == NULL)) {
            continue;
        }
        cam = pl->PaaD->unk104;
        caad = (cam != NULL) ? cam->CaaD : NULL;
        recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=camroll adv=%d up=%d,%d,%d camz=%d kongz=%d own=%d trk_self=%d trk=%X r=%d,%d,%d,%d asp=%d fovy=%d\n",
            (int)current_map, (int)cc_number_of_players, (int)i, (int)gameIsInAdventureMode(),
            (int)(cc->look_at_up_x * 1000.0f), (int)(cc->look_at_up_y * 1000.0f), (int)(cc->look_at_up_z * 1000.0f),
            (cam != NULL) ? (int)cam->z_rotation : -99999, (int)pl->z_rotation,
            (caad != NULL) ? (int)caad->unkFB : -1,
            (caad != NULL) ? (int)(caad->unk0 == pl) : -1,
            (caad != NULL) ? (u32)caad->unk0 : 0,
            (int)cc->unk270[0], (int)cc->unk270[1], (int)cc->unk270[2], (int)cc->unk270[3],
            (int)(cc->unk280 * 1000.0f), (int)cc->fov_y);
    }
}

/* Is a text bubble actor alive (ACTOR_TEXT_BUBBLE, not yet in its delete state 5)?
 *
 * Added 2026-12-19: autotest cs_text_any_player (4P) showed a bubble loaded in free gameplay
 * (loadText outside any cutscene, as the game does for Squawks' hints and the Fungi bean line)
 * NEVER went full-screen - four times out of four - while the queue test above is the only thing
 * that can switch it on outside a cutscene. The bubble queues its draw unconditionally while open
 * (code_A8400.c:440-443), so either its entry did not make it into the 8-entry queue
 * (addActorToTextOverlayRenderArray drops anything past 8, code_8F4B0.c:854) or the sample missed
 * it; ss_fs_sample logs which (ev=dialogfs_miss). The actor test does not depend on the queue. */
/* SsActorSlot / D_global_asm_807FB930 are declared with ss_find_actor_of_type, above. */
static u8 ss_fs_bubble_actor(void) {
    u16 i;
    for (i = 0; i < D_global_asm_807FBB34; i++) {
        Actor *a = D_global_asm_807FB930[i].unk0;
        if ((a != NULL) && (a->unk58 == ACTOR_TEXT_BUBBLE) && (a->control_state != 5)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Called at the top of the draw, while the overlay queue still holds this frame's entries. */

static void ss_fs_sample(void) {
    static u8 ss_fs_miss_logged = 0;
    u8 queued = ss_fs_bubble_queued();
    u8 alive = ss_fs_bubble_actor();

    ss_fs_bubble_this_frame = queued || alive;
    /* Measurement: a live bubble that is not in the draw queue. Once per bubble. */
    if (alive && !queued && ss_adventure_splitscreen()) {
        if (!ss_fs_miss_logged) {
            u8 k;
            ss_fs_miss_logged = 1;
            recomp_printf("[SS] t=0 m=%d np=%d p=* ev=dialogfs_miss queue=%d cs=%d fns=",
                (int)current_map, (int)cc_number_of_players, (int)D_global_asm_807501E0, (int)is_cutscene_active);
            for (k = 0; (k < D_global_asm_807501E0) && (k < 8); k++) {
                recomp_printf("%08X/%d,", (u32)D_global_asm_807FC630[k].fn, (int)D_global_asm_807FC630[k].layer);
            }
            recomp_printf("\n");
        }
    } else if (!alive) {
        ss_fs_miss_logged = 0;
    }
}

/* Called at the end of the draw: decides the layout the NEXT frame is computed and drawn with.
 *
 * Every story cutscene goes full-screen, not only those with a text bubble (user, 2026-12-19:
 * "all the cutscenes ... should be fullscreen"). cs_global is "a camera-bank cutscene is running
 * that every viewport plays": is_cutscene_active == 1 is set only by playCutscene (the zipper is
 * 6, arcade/Jetpac 3/4, and the per-player camera focus shots 8061C518/8061C600 leave it at 0 -
 * those stay split, the other players keep playing through them, see ss_cs_input_flags in
 * recomp_api.cpp). Every ACTOR_CAMERA ticks the same bank while it is 1, so each tile already
 * shows the same shot, and every pad is frozen (why=2 there) - full-screen hides nothing anyone
 * could act on. D_global_asm_807F5CF4 is the running cutscene's flag word (zeroed by the end,
 * 8061D4E4); bit 8 is "no letterbox, no freeze", passed only by the Tag Barrel (0xC,
 * code_80150.c:1249), which ss_cs_cam already scopes to the occupant: barrel_scoped covers that
 * case, and !(F4 & 8) keeps any other no-freeze cutscene split, where players may still be
 * moving. Short global-bank beats (flags 5: the GB/key dance 806EFC38, first-barrel texts) go
 * full-screen too; they freeze everyone like any other.
 * Bit 8 rather than D_global_asm_8076A0B1 & 0x10: that bit is shared with focus shots and
 * autowalk. The bubble test remains for bubbles outside any cutscene (Squawks' free hints,
 * loadText from gameplay code); the latch keeps it full-screen between lines. */
static void ss_fs_update(void) {
    u8 eligible;
    u8 barrel_scoped;
    u8 cs_global;
    u8 want;

    /* The pending map load is latched here too, not only in ss_pause_update: that runs from the
     * game update (8068A508), which is skipped while the game is frozen (805FC668 != 0,
     * code_450.c:415-424) - and the "Try Again?" dialog freezes the game and asks for its reload
     * from inside the freeze. Measured, autotest bonus_retry 4P (2026-12-19): with the latch in
     * the update alone, the reload went unseen and three players came back still knocked out.
     * The draw runs on frozen frames (that is how the dialog shows). */
    if (D_global_asm_8076A0B1 & 1) {
        ss_pause_load_seen = 1;
    }
    barrel_scoped = (ss_cs_cam != NULL) && (D_global_asm_807F5D0C == ss_cs_ctrl) && (is_cutscene_active == 1);
    eligible = ss_adventure_splitscreen() && !barrel_scoped;
    cs_global = (is_cutscene_active == 1) && !(D_global_asm_807F5CF4 & 8);
    if (is_cutscene_active != 1) {
        ss_fs_latched = 0;
    } else if (ss_fs_bubble_this_frame) {
        ss_fs_latched = 1;
    }
    /* The "Try Again?" prompt after a lost bonus game is full-screen as well - see
     * ss_try_again_up: under the split it sat beneath every knocked-out tile's black. */
    want = eligible && (cs_global || ss_fs_bubble_this_frame || ss_fs_latched || ss_try_again_up());

    if (ss_fs_active && ((character_change_array != ss_fs_cc) || (current_map != ss_fs_map))) {
        /* The array was rebuilt under us (map change): nothing of ours left to undo. */
        ss_fs_restore();
    }
    if (want && !ss_fs_active) {
        ss_fs_apply();
    } else if (!want && ss_fs_active) {
        ss_fs_restore();
    }
}

/* Autotest read-out (2026-12-19). State these patches keep to themselves, for the scenarios in
 * mods/dk64_splitscreen_main_game/src/ss_autotest.c (exported the way recomp_printf is, and
 * imported there with RECOMP_IMPORT("*", ...)). Read-only; nothing in the game calls it.
 *   0  1 while the full-screen single view is applied (ss_fs_active)
 *   1  bit per player knocked out of the current minigame / boss fight (ss_out)
 *   2  1 while a relay (one-player minigame replayed per player) is running */
s32 recomp_ss_autotest_state(s32 what) RECOMP_EXPORT {
    s32 i, mask = 0;
    switch (what) {
        case 0:
            return ss_fs_active;
        case 1:
            for (i = 0; i < 4; i++) {
                if (ss_out[i]) {
                    mask |= 1 << i;
                }
            }
            return mask;
        case 2:
            return ss_relay_on;
        default:
            return -1;
    }
}

/* @recomp: Splitscreen - the Tag Barrel's overlay belongs in the occupant's tile (2026-11-01).
 *
 * Symptom (user, 3P, two screenshots): with player 1 in the barrel the "KONG" banner and arrow
 * appear in player 3's quarter; with player 3 in it, its quarter shows the Kong-select squeezed to
 * the old 4:3 part with the world showing at the edge.
 *
 * func_global_asm_80683AD8 (the barrel's overlay, queued on text-overlay layer 3 by
 * func_global_asm_8068412C) lays itself out from the full screen size alone - it reads
 * D_global_asm_80744490/94 and nothing per viewport (RecompiledFuncs: no unk270, no
 * cc_player_index) - and draws everything as geometry through the full-screen ortho projection
 * D_20000C0: displayImage loads matrices (0xDA38) and printText sets a modelview and calls
 * printStyledText. In single player "the screen" is the barrel's view; in splitscreen its
 * bottom-centre is simply wherever that falls, which is player 3's quarter.
 *
 * Because it is all projected, a viewport moves and scales the whole thing. While it draws, the
 * current viewport becomes a 4:3 box, the full height of the occupant's tile, centred in that
 * tile as RT64 widens it: the single-player layout shrinks into the occupant's screen with its
 * proportions intact, and nothing reaches anyone else's. The box is placed with a CENTER-origin
 * viewport (RT64 keeps such a viewport 4:3 and positions it as O + (x - O) / s, s = target/4:3
 * aspect, rt64_framebuffer_renderer.cpp) at x = O + (tile centre - O) * s, which lands on the
 * centre of the tile's widened area (tiles widen linearly, G_EX_ORIGIN_TILED). Its width is the
 * tile height's 4:3, capped by the tile's real width (tile width * s). Viewport and scissor are
 * pushed and popped around the one call. The occupant is the player in the barrel state
 * (control_state 0x42, as ss_viewport_draw_flags uses); with none, the overlay draws as vanilla.
 *
 * REVISED 2026-11-01 after a play-test screenshot (player 2 in the barrel): the two arrows landed
 * in the box (x~100-690 px, matching the formula above), but "TINY KONG" was centred on the WHOLE
 * window (x~785). The text is drawn as screen-space rectangles, which ignore the viewport, so a
 * viewport box can move only half of the overlay. Now everything gets the same TRANSLATION
 * instead: while the overlay draws, D_global_asm_80744490/94 (the screen size it lays itself out
 * from) are the box's size - th * 4/3 by th, the tile's height in 4:3, capped by the tile's real
 * width - so it lays out into a box-sized screen at its native scale. That box is moved onto the
 * occupant's tile by one offset applied to both kinds of draw: gEXSetRectAlign (rectangles) and
 * gEXSetViewportAlign on a full-screen viewport (projected geometry; the ortho D_20000C0 was built
 * from the real screen size at frame start, so geometry is 1:1). Both use a CENTER origin, which
 * RT64 keeps 4:3 and positions as O + (x + shift - O) / s; shift = O + s * (tile centre - O) -
 * box width / 2 puts the box's centre on the centre of the tile's widened area. */
/* @recomp: Splitscreen - the Tag Barrel's 6th (Krusha) slot needs a name (2026-11-27).
 * func_global_asm_80683A80 is the overlay's (80683AD8, calls at 0x80683CF0/0x80683EEC with unk6
 * and unk7) name lookup: getTextString(2, D_global_asm_8074E85C[slot], 1) for a selectable slot.
 * D_8074E85C has five entries (0..4); [5] would read the next table. Text file 2 has no known
 * Krusha entry, so slot 5 returns a static string instead - no file load, no table read.
 * Slot 5 exists only in Adventure co-op barrels (us.toml, TB6), so no extra gate is needed.
 * Body verbatim from code_80150.c:1281-1291 (matched). */
typedef struct {
    Actor *unk8;
} Struct80683A80_arg0;

extern s32 D_global_asm_8074E85C[];
static char ss_tb_krusha_name[] = "KRUSHA";

/* The vanilla body below assigns getTextString's u8 * result to an s32 (code_80150.c:1281-1291,
 * matched with the original compiler). The patch build treats pointer-to-int assignment as an
 * error, and the verifier requires the vanilla statement unchanged, so the cast is supplied by
 * this macro for this one function only. The name inside the expansion is not re-expanded, so it
 * still calls the real function. #undef'd right after. */
#define getTextString(a, b, c) ((s32)getTextString((a), (b), (c)))
RECOMP_PATCH s32 func_global_asm_80683A80(Struct80683A80_arg0 *arg0, s32 arg1) {
    s32 new_var;
    s32 var_a2;

    new_var = arg0[arg1 + 2].unk8->unk58;
    var_a2 = 0;
    if ((new_var ^ 0x13C) == 0) {
        /* SS-INSTR BEGIN */
        if (arg1 == 5) {
            return (s32)ss_tb_krusha_name;
        }
        /* SS-INSTR END */
        var_a2 = getTextString(2, D_global_asm_8074E85C[arg1], 1);
    }
    return var_a2;
}
#undef getTextString

extern Gfx *func_global_asm_80683AD8(Gfx *dl, Actor *arg1);
static Vp ss_barrel_vp[2];

static Gfx *ss_barrel_overlay(Gfx *dl, SsTextOverlayEntry *e) {
    s32 i, p = -1;
    s32 ui_w, ui_h;
    s16 x0, y0, x1, y1;
    f32 s, th, tw, vw, tc, xc;
    s32 w = D_global_asm_80744490;
    Vp *vp;

    for (i = 0; i < cc_number_of_players; i++) {
        Actor *pl = character_change_array[i].playerPointer;
        if (character_change_array[i].does_player_exist && (pl != NULL) && (pl->control_state == 0x42)) {
            p = i;
            break;
        }
    }
    if (p < 0) {
        return e->fn(dl, e->actor);
    }
    x0 = character_change_array[p].unk270[0];
    y0 = character_change_array[p].unk270[1];
    x1 = character_change_array[p].unk270[2];
    y1 = character_change_array[p].unk270[3];
    recomp_get_ui_bounds(&ui_w, &ui_h);
    s = (f32)ui_w / 320.0f;
    if (s < 1.0f) {
        s = 1.0f;
    }
    th = (f32)(y1 - y0);
    tw = (f32)(x1 - x0);
    vw = th * (4.0f / 3.0f);
    if (vw > tw * s) {
        vw = tw * s;
    }
    tc = (f32)(x0 + x1) * 0.5f;
    /* Box's left edge in layout coordinates moves to here (see the revision note above). */
    xc = (f32)(w / 2) + (tc - (f32)(w / 2)) * s - vw * 0.5f;
    {
        s32 offx = (s32)((xc - (f32)(w / 2)) * 4.0f);
        s32 offy = (s32)y0 * 4;
        s16 h = D_global_asm_80744494;

        /* A full-screen viewport, moved by the same offset as the rectangles. */
        vp = &ss_barrel_vp[D_global_asm_807444FC & 1];
        vp->vp.vscale[0] = (s16)(w * 2);
        vp->vp.vscale[1] = (s16)(h * 2);
        vp->vp.vscale[2] = G_MAXZ / 2;
        vp->vp.vscale[3] = 0;
        vp->vp.vtrans[0] = (s16)(w * 2);
        vp->vp.vtrans[1] = (s16)(h * 2);
        vp->vp.vtrans[2] = G_MAXZ / 2;
        vp->vp.vtrans[3] = 0;

        gEXPushViewport(dl++);
        gEXPushScissor(dl++);
        gEXSetScissor(dl++, G_SC_NON_INTERLACE, G_EX_ORIGIN_LEFT, G_EX_ORIGIN_RIGHT, 0, 0, 0, h);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_CENTER, offx, offy);
        gSPViewport(dl++, vp);
        /* The viewport align stays set until the overlay is done: printStyledText calls
         * func_global_asm_805FD030, which runs the static D_1000020 / D_1000030 display list and
         * that re-issues the full-screen viewport. RT64 applies the align when a viewport is
         * LOADED (rt64_rsp.cpp:899), so a reset here left the text on the unshifted viewport -
         * the 2026-11-01 screenshot: arrows (displayImage, no 805FD030) in player 2's tile, the
         * Kong name laid out for the box but drawn at the screen's top-left, in player 1's. */
        gEXSetRectAlign(dl++, G_EX_ORIGIN_CENTER, G_EX_ORIGIN_CENTER, offx, offy, offx, offy);

        D_global_asm_80744490 = (s16)vw;
        D_global_asm_80744494 = (s16)th;
        dl = e->fn(dl, e->actor);
        D_global_asm_80744490 = (s16)w;
        D_global_asm_80744494 = h;

        gDPPipeSync(dl++);
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_NONE, 0, 0);
        gEXSetRectAlign(dl++, G_EX_ORIGIN_NONE, G_EX_ORIGIN_NONE, 0, 0, 0, 0);
        gEXPopScissor(dl++);
        gEXPopViewport(dl++);
    }
    return dl;
}

/* @recomp: Splitscreen - the text-overlay drain, so the barrel overlay above can be wrapped.
 * Body verbatim from code_8F4B0.c:817-839 (matched); only that one entry's call differs, and
 * only in Adventure splitscreen. */
RECOMP_PATCH Gfx *func_global_asm_8068C20C(Gfx *dl, u8 arg1) {
    s32 j;
    u8 i;
    u8 k;

    i = D_global_asm_807501E0;

    while (i) {
        j = i - 1;
        k = j;
        i = j;
        if (arg1 == D_global_asm_807FC630[k].layer) {
            gDPPipeSync(dl++);
            if ((D_global_asm_807FC630[i].fn == func_global_asm_80683AD8) && ss_adventure_splitscreen()) {
                dl = ss_barrel_overlay(dl, &D_global_asm_807FC630[i]);
            } else {
                dl = D_global_asm_807FC630[i].fn(dl, D_global_asm_807FC630[i].actor);
            }
        }
    }

    if (arg1 == 7) {
        D_global_asm_807501E0 = 0;
    }
    return dl;
}

// @recomp: General gfx loop
RECOMP_PATCH void func_global_asm_805FD088(Struct805FD088 *arg0, Gfx **arg1, Gfx **arg2) {
    Gfx *dl; // 114
    Gfx *dl_0;

    dl = D_global_asm_8076A050[D_global_asm_807444FC];
    dl_0 = &arg0->dl[0];
    ss_seg2_base = arg0; /* @recomp: Splitscreen - see ss_seg2_per_viewport */
    gSPPerspNormalize(dl_0++, D_global_asm_8076A09C);
    gSPClipRatio(dl_0++, FRUSTRATIO_3);
    gSPSegment(dl++, 0x00, 0x00000000);
    gSPSegment(dl++, 0x02, osVirtualToPhysical(arg0));
    gSPSegment(dl++, 0x01, osVirtualToPhysical(D_global_asm_8076A080));
    gSPSegment(dl_0++, 0x00, 0x00000000);
    gSPSegment(dl_0++, 0x02, osVirtualToPhysical(arg0));
    gSPSegment(dl_0++, 0x01, osVirtualToPhysical(D_global_asm_8076A080));
    gSPDisplayList(dl++, &D_1000090);
    gSPDisplayList(dl_0++, &D_1000090);
    {
        f32 temp_f0;
        f32 temp0;
        f32 temp_f2;
        u32 vf;
        s16 n, d;
        Struct80750948 *temp_v0_6;
        s16 x, y;
        s32 width, height;
        set_sprite_interpolation_state();
        dl = func_global_asm_805FCFD8(dl);
        dl_0 = func_global_asm_805FCFD8(dl_0);
        gDPSetScissorFrac(dl++, G_SC_NON_INTERLACE, 0, 0, D_global_asm_80744490 * 4.0f, D_global_asm_80744494 * 4.0f);
        gDPSetScissorFrac(dl_0++, G_SC_NON_INTERLACE, 0, 0, D_global_asm_80744490 * 4.0f, D_global_asm_80744494 * 4.0f);
        guTranslate(&arg0->unk180, 0.0f, 0.0f, 0.0f);
        guOrtho(&arg0->unk80, 0.0f, (f32) D_global_asm_80744490 - 1.0, (f32) D_global_asm_80744494 - 1.0, 0.0f, -20000.0f, 20000.0f, 1.0f);
        guOrtho(&arg0->unkC0, 0.0f, (f32) D_global_asm_80744490 * 4.0 - 1.0, (f32) D_global_asm_80744494 * 4.0 - 1.0, 0.0f, -20000.0f, 20000.0f, 1.0f);
        guOrtho(&arg0->unk140, 0.0f, 2.0 * (f32) D_global_asm_80744490 - 1.0, 2.0 * (f32) D_global_asm_80744494 - 1.0, 0.0f, -20000.0f, 20000.0f, 1.0f);
        guOrtho(&arg0->unk100, (f32) character_change_array->unk270[0] * 4.0, (f32) character_change_array->unk270[2] * 4.0 - 1.0, (f32) character_change_array->unk270[3] * 4.0 - 1.0, (f32) character_change_array->unk270[1] * 4.0, -20000.0f, 20000.0f, 1.0f);
        temp0 = func_global_asm_8062A850();
        guPerspective(&arg0->unk0, &D_global_asm_8076A09C, D_global_asm_807444B8, temp0 * D_global_asm_807444BC, D_global_asm_807444C8, D_global_asm_807444C4, 1.0f);
        gSPMatrix(dl_0++, &D_2000000, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
        gSPMatrix(dl_0++, &D_2000200, G_MTX_NOPUSH | G_MTX_MUL | G_MTX_PROJECTION);
        gSPMatrix(dl_0++, &D_2000180, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
        dl_0 = func_global_asm_805FD030(dl_0);
        dl = func_global_asm_805FE398(dl);
        gDPPipeSync(dl++);
        dl = func_global_asm_805FE4D4(dl);
        gDPSetColorDither(dl++, G_CD_MAGICSQ);
        gDPSetAlphaDither(dl++, G_AD_PATTERN);
        dl = func_global_asm_80704960(dl);
        gSPClipRatio(dl++, FRUSTRATIO_3);
        gDPPipeSync(dl++);
        gDPSetCycleType(dl++, G_CYC_1CYCLE);
        gSPClearGeometryMode(dl++, G_ZBUFFER | G_SHADE | G_CULL_BOTH | G_FOG | G_LIGHTING | G_TEXTURE_GEN | G_TEXTURE_GEN_LINEAR | G_LOD | G_SHADING_SMOOTH | G_CLIPPING | 0x0040F9FA)
        gSPSetGeometryMode(dl++, G_SHADE | G_CULL_BACK | G_SHADING_SMOOTH);
        /* @recomp: Splitscreen - full-screen dialogue: note whether a text bubble is queued
         * (the queue is emptied by the layer-7 pass below), and while the switch is on draw
         * only viewport 0 - see ss_fs_update. AB4 is restored straight after the loop. */
        ss_fs_sample();
        {
            u8 ss_ab4 = D_global_asm_80750AB4;
            u8 ss_fs_views_set = ss_fs_active;
            if (ss_fs_views_set) {
                /* Sprites and props created while the loop runs size their per-view buffers by
                 * AB4; the host makes those two allocators use the true count instead (us.toml
                 * hooks on 80714D08/806368F0, rationale at ss_fs_alloc_views in recomp_api.cpp).
                 * Without it a sprite spawned here crashed or hung 4P once the split returned. */
                recomp_ss_set_fs_views(ss_ab4);
                D_global_asm_80750AB4 = 1;
            }
            dl = func_global_asm_8062BF24(dl, arg0);
            /* @recomp: Splitscreen - count actor interpolation lockdowns once per frame
             * (patches_matrix.c). Before AB4 is restored, so the tick sees the same mode the
             * loop's draws saw: with one full-screen view the draws already counted. */
            tick_actor_interpolation_lockdowns();
            D_global_asm_80750AB4 = ss_ab4;
            if (ss_fs_views_set) {
                recomp_ss_set_fs_views(0);
            }
        }
        /* @recomp: Splitscreen - end the tiled-viewport alignment func_global_asm_8062C29C set
         * for each tile (patches_main.c), so the full-screen passes below get a normal viewport. */
        if (cc_number_of_players >= 2) {
            gEXSetViewportAlign(dl++, G_EX_ORIGIN_NONE, 0, 0);
        }
        /* @recomp: Splitscreen - the viewport loop left segment 2 on the last viewport's
         * per-player copy (ss_seg2_per_viewport); hand the full-screen passes below the vanilla
         * block back. */
        if (cc_number_of_players >= 2) {
            gSPSegment(dl++, 0x02, osVirtualToPhysical(arg0));
        }
        dl = func_global_asm_80701CA0(dl);
        if (cc_number_of_players == 1) {
            dl = func_global_asm_807007B8(dl);
        }
        dl = func_global_asm_8068C20C(dl, 1);
        dl = func_global_asm_80629300(dl);
        dl = func_global_asm_8062A844(dl);
        if ((current_map == MAP_DK_RAP) || (current_map == MAP_MAIN_MENU) || ((func_global_asm_80714464() != 0) && (current_map != MAP_BLOOPERS_ENDING))) {
            D_global_asm_8076A0B1 &= 0xFFEF;
            D_global_asm_8076A0B3 = 0;
        }
        if (((D_global_asm_8076A0B1 & 0x10) || (D_global_asm_8076A0B3 != 0)) && ((cc_number_of_players == 1) || (D_global_asm_80750AB8 == 1))) {
            gDPPipeSync(dl++);
            gDPSetCycleType(dl++, G_CYC_FILL);
            gDPSetRenderMode(dl++, G_RM_NOOP, G_RM_NOOP2);
            gSPClearGeometryMode(dl++, G_ZBUFFER);
            gDPSetFillColor(dl++, 0x00010001);
            gDPSetScissorFrac(dl++, G_SC_NON_INTERLACE,
                D_global_asm_80744498 * 4.0f,
                D_global_asm_8074449C * 4.0f,
                D_global_asm_807444A0 * 4.0f,
                D_global_asm_807444A4 * 4.0f);

            if (D_global_asm_8076A0B3) {
                D_global_asm_8076A0B3 -= 0xF;
                temp_f2 = (1.0 - (D_global_asm_8076A0B3 / 255.0));
                temp_f0 = (D_global_asm_807444AC - D_global_asm_807444A8) * temp_f2;
                gDPFillRectangle(dl++,
                    0,
                    MAX(D_global_asm_807444A8 - temp_f0, 0.0f),
                    MAX(D_global_asm_80744490, 0),
                    MAX(D_global_asm_807444AC - temp_f0, 0.0f));
                gDPFillRectangle(dl++, 0,
                    D_global_asm_807444B0 + temp_f0,
                    D_global_asm_80744490,
                    D_global_asm_807444B4 + temp_f0);
                character_change_array->unk270[1] = D_global_asm_807444AC - temp_f0;
                character_change_array->unk270[3] = D_global_asm_807444B0 + temp_f0;
            } else {
                gDPFillRectangle(dl++, 0, D_global_asm_807444A8, D_global_asm_80744490, D_global_asm_807444AC);
                gDPFillRectangle(dl++, 0, D_global_asm_807444B0, D_global_asm_80744490, D_global_asm_807444B4);
                character_change_array->unk270[1] = D_global_asm_807444AC;
                character_change_array->unk270[3] = D_global_asm_807444B0;
            }
            character_change_array->unk27A = character_change_array->unk270[3] - character_change_array->unk270[1];
            character_change_array->unk280 = (f32) character_change_array->unk278 / (f32) character_change_array->unk27A;
            gDPPipeSync(dl++);
            gDPSetRenderMode(dl++, G_RM_OPA_SURF, G_RM_OPA_SURF2);
        } else if ((cc_number_of_players >= 2) && (D_global_asm_8076A0B3 != 0)) {
            /* @recomp: Splitscreen - let the letterbox fade-out counter run down (2026-11-01).
             *
             * Symptom (user, 3P): stuck in the Tag Barrel.
             *
             * The cutscene-end function func_global_asm_8061D4E4 sets D_global_asm_8076A0B3 =
             * 0xFF (code_201B0.c:770) so the bars can fade out, and the ONLY thing that counts it
             * back down is the `-= 0xF` in the block above - which vanilla gates on single player
             * (or the single-screen multiplayer mode). In splitscreen it therefore sits at 0xFF
             * after the first in-map cutscene until another cutscene's start zeroes it
             * (code_201B0.c:332/344/568). Meanwhile func_global_asm_805FCA64
             * ("getCutsceneBarState", `!(B1 & 0x10) && !B3`) reads false, and the Tag Barrel's
             * selection function func_global_asm_806836D0 does nothing until it is true
             * (`jal 805FCA64` / `beq v0, zero, L_80683A6C` at 0x80683710-18, RecompiledFuncs).
             * The barrel's own cutscene ends -> B3 = 0xFF -> the barrel waits forever. Ten other
             * call sites gate on the same predicate, health handling included
             * (code_10D2D0.c:114/196), so those were frozen after any in-map cutscene too.
             *
             * Same step as vanilla, so the same 17 frames from 0xFF; no bars are drawn - the
             * letterbox resizes character_change_array[0]'s viewport, which splitscreen must not
             * do. Logged once per run-down; silence after a cutscene means it never started. */
            if (D_global_asm_8076A0B3 == 0xFF) {
                recomp_printf("[SS] t=0 m=%d np=%d p=* ev=lbdecay b3=%d b1=%X cs=%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)D_global_asm_8076A0B3,
                    (u32)D_global_asm_8076A0B1, (int)is_cutscene_active);
            }
            D_global_asm_8076A0B3 = (D_global_asm_8076A0B3 > 0xF) ? (D_global_asm_8076A0B3 - 0xF) : 0;
        }
        if ((D_global_asm_8074447C) || (D_global_asm_80744480) || (D_global_asm_80744484) || (D_global_asm_80744488) || (D_global_asm_8074448C)) {
            temp_v0_6 = func_global_asm_806C7C94(0);
            character_change_array->unk270[0] = temp_v0_6->unk4 + D_global_asm_8074447C;
            character_change_array->unk270[2] = temp_v0_6->unk8 - D_global_asm_80744480;
            character_change_array->unk270[1] = temp_v0_6->unk6 + D_global_asm_80744484;
            character_change_array->unk270[3] = temp_v0_6->unkA - D_global_asm_80744488;
            gDPPipeSync(dl++);
            gDPSetCycleType(dl++, G_CYC_FILL);
            gDPSetRenderMode(dl++, G_RM_NOOP, G_RM_NOOP2);
            gSPClearGeometryMode(dl++, G_ZBUFFER);
            gDPSetFillColor(dl++, 0x00010001);
            gDPSetScissorFrac(dl++,
                G_SC_NON_INTERLACE,
                D_global_asm_80744498 * 4.0f,
                D_global_asm_8074449C * 4.0f,
                D_global_asm_807444A0 * 4.0f,
                D_global_asm_807444A4 * 4.0f);
            // @recomp: Change bounds. Don't use gEX as we don't want this to respect the UI setting
            recomp_get_ui_bounds(&width, &height);
            if (D_global_asm_8074447C) {
                dl = alignHUDGameplay(dl, ALIGN_LEFT);
                gDPFillRectangle(dl++,
                    temp_v0_6->unk4,
                    temp_v0_6->unk6,
                    character_change_array->unk270[0],
                    temp_v0_6->unkA);
                dl = popHUD(dl, ALIGN_LEFT);
            }
            if (D_global_asm_80744480) {
                dl = alignHUDGameplay(dl, ALIGN_RIGHT);
                gDPFillRectangle(dl++,
                    character_change_array->unk270[2],
                    temp_v0_6->unk6,
                    temp_v0_6->unk8,
                    temp_v0_6->unkA);
                dl = popHUD(dl, ALIGN_RIGHT);
            }
            if (D_global_asm_80744484) {
                gDPFillRectangle(dl++,
                    character_change_array->unk270[0],
                    temp_v0_6->unk6,
                    character_change_array->unk270[2],
                    character_change_array->unk270[1]);
            }
            if (D_global_asm_80744488) {
                gDPFillRectangle(dl++,
                    character_change_array->unk270[0],
                    character_change_array->unk270[3],
                    character_change_array->unk270[2],
                    temp_v0_6->unkA);
            }
            gDPPipeSync(dl++);
            character_change_array->unk278 = character_change_array->unk270[2] - character_change_array->unk270[0];
            character_change_array->unk27A = character_change_array->unk270[3] - character_change_array->unk270[1];
            if (
                (!D_global_asm_8074447C) &&
                (!D_global_asm_80744480) &&
                (!D_global_asm_80744484) &&
                (!D_global_asm_80744488)) {
                D_global_asm_8074448C = 0;
            } else {
                D_global_asm_8074448C = 1;
            }
            D_global_asm_8074447C = 0;
            D_global_asm_80744480 = 0;
            D_global_asm_80744484 = 0;
            D_global_asm_80744488 = 0;
            n = temp_v0_6->unk8 - temp_v0_6->unk4;
            d = temp_v0_6->unkA - temp_v0_6->unk6;
            character_change_array->unk280 = (f32)(n) / (f32)(d);
            gDPSetRenderMode(dl++, G_RM_OPA_SURF, G_RM_OPA_SURF2);
        }
        dl = func_global_asm_805FD030(dl);
        dl = func_global_asm_8068C20C(dl, 3);
        dl = func_global_asm_8062CA0C(dl, character_change_array->look_at_eye_x, character_change_array->look_at_eye_y, character_change_array->look_at_eye_z);
        dl = func_global_asm_8068C20C(dl, 5);
        dl = func_global_asm_8068C20C(dl, 7);
        if (D_global_asm_807467E4) {
            D_global_asm_807467E4--;
        }
        dl = func_global_asm_80709344(dl);
        dl = func_global_asm_806FAB20(dl);
        /* @recomp: Splitscreen - per-viewport Adventure HUD (806FAB20 is a no-op in
         * multiplayer); not while one full-screen view is up. */
        if (!ss_fs_active) {
            dl = ss_adventure_hud(dl);
        }
        dl = func_global_asm_80714060(dl);
        func_global_asm_806FBC34();
        func_global_asm_8068C0B4();
        func_global_asm_80722280();
        ss_fs_update(); /* @recomp: Splitscreen - layout for the next frame */
        ss_cam_probe(); /* @recomp: Splitscreen probe - see ss_cam_probe */
        *arg1 = dl;
        *arg2 = dl_0;
    }
}

typedef struct struct80750814 {
    u8 data[4];
} struct80750814;

typedef struct {
    s16 duration;
    s16 cooldown;
    s8 squish_from;
    s8 text_count;
} EndSequenceCardStruct;

extern EndSequenceCardStruct D_global_asm_807506D0[];
extern s8 D_global_asm_80750754;
extern s16 D_global_asm_80750758;

extern f32 D_global_asm_807FC8E8;
extern f32 D_global_asm_807FC8EC;
extern u8 *D_global_asm_807FC8F0;

extern struct80750814 D_global_asm_80750814;
extern f32 D_global_asm_80750818[];
extern f32 D_global_asm_80750828[];
extern void *_malloc(s32);
extern void func_global_asm_8061134C(void *);
extern void func_global_asm_805FEE84(u8 arg0, u8 arg1, u8 arg2, u8 arg3);

// @recomp: Render squish text, do some management
RECOMP_PATCH Gfx *func_global_asm_806C75A4(Gfx *dl, Actor *arg1) {
    s16 i;
    s16 y;
    u8 *str;
    f32 var_f12;
    f32 var_f2;
    f32 var_f0;
    f32 sp108;
    struct80750814 sp104;
    f32 spC4[4][4];
    f32 sp84[4][4];
    Mtx *temp_v0_2;
    s16 var_v1;
    s16 temp_a2;
    s32 width, height;

    sp104 = D_global_asm_80750814;
    if (D_global_asm_80750754 < 0) {
        return dl;
    }
    // @recomp: Amend these figures to account for (lack of) overscan
    D_global_asm_80750818[0] = 120.0f;
    D_global_asm_80750818[1] = 160.0f;
    D_global_asm_80750818[2] = 120.0f;
    D_global_asm_80750818[3] = 160.0f;
    D_global_asm_80750828[1] = 60.0f;
    D_global_asm_80750828[3] = 60.0f;
    i = D_global_asm_807506D0[D_global_asm_80750754].squish_from;

    var_v1 = (((D_global_asm_807FC8E8 - 0.5) * D_global_asm_80750818[i]) + (D_global_asm_80750828[i] * D_global_asm_807FC8EC));
    if (var_v1 < 0) {
        var_v1 = 0;
    }
    sp104.data[i] = var_v1;
    func_global_asm_805FEE84(sp104.data[1], sp104.data[3], sp104.data[0], sp104.data[2]);

    if (D_global_asm_807FC8E8 == 0.0f) {
        return dl;
    }
    temp_v0_2 = _malloc(sizeof(Mtx));
    func_global_asm_8061134C(temp_v0_2);
    gDPPipeSync(dl++);
    gSPDisplayList(dl++, &D_1000118);
    gDPSetCycleType(dl++, G_CYC_1CYCLE);
    gDPSetRenderMode(dl++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gSPMatrix(dl++, &D_20000C0, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    gSPMatrix(dl++, temp_v0_2, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_MODELVIEW);
    var_f2 = 1.0f;
    var_f12 = 1.0f;
    recomp_get_ui_bounds(&width, &height);

    if (i & 1) {
        // left/right
        var_f2 = D_global_asm_807FC8EC;
    } else {
        // top/bottom
        var_f12 = D_global_asm_807FC8EC;
    }
    guScaleF(spC4, var_f2 * 0.55, var_f12 * 0.55, 1.f);
    switch (i) {
        case 0:
            // Top
            var_f0 = 160.0f;
            sp108 = (D_global_asm_80750818[i] * D_global_asm_807FC8E8) + -55.0;
            break;
        case 2:
            // Bottom
            var_f0 = 160.0f;
            sp108 = 265.0 - (D_global_asm_80750818[i] * D_global_asm_807FC8E8);
            break;
        case 1:
            // Left
            var_f0 = (D_global_asm_80750818[i] * D_global_asm_807FC8E8) + -70.0;
            var_f0 -= 12.0f; // @recomp: Move this 20 units to the left (lack of overscan, shortened borders) (was +8)
            var_f0 -= ((width - 320) >> 1);
            sp108 = 120.0f;
            break;
        case 3:
            // Right
            var_f0 = 390.0 - (D_global_asm_80750818[i] * D_global_asm_807FC8E8);
            var_f0 += 12.0f; // @recomp: Move this 20 units to the right (lack of overscan, shortened borders) (was -8)
            var_f0 += ((width - 320) >> 1);
            sp108 = 120.0f;
            break;
    }
    guTranslateF(sp84, var_f0 * 4.0, sp108 * 4.0, 0.0f);
    guMtxCatF(spC4, sp84, spC4);
    guMtxF2L(spC4, temp_v0_2);
    str = D_global_asm_807FC8F0;
    for (i = 0; i < D_global_asm_80750758; str++) {
        if (*str == '\0') {
            i++;
        }
    }
    y = -D_global_asm_807506D0[D_global_asm_80750754].text_count * 35;
    for (i = 0; i < D_global_asm_807506D0[D_global_asm_80750754].text_count; str++, i++) {
        temp_a2 = getCenterOfString(1, str) * 2;
        dl = printStyledText(dl, 1, -temp_a2, y, str, 0);
        y += 0x60;
        while (*str) {
            str++;
        }
    }
    gSPPopMatrix(dl++, G_MTX_MODELVIEW);
    gDPPipeSync(dl++);
    return dl;
}

typedef struct {
    s32 unk0;
    s32 unk4;
    s32 unk8;
    s32 unkC;
    s32 unk10;
    s32 unk14;
} Struct8068DBA4_arg1;

// @recomp: Number Game Timer
RECOMP_PATCH Gfx *func_global_asm_8068DBA4(Gfx *dl, Struct8068DBA4_arg1 *arg1) {
    u8 sp34[12];

    gSPDisplayList(dl++, &D_1000118);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0x96);

    _sprintf(sp34, "%d", arg1->unk14);
    dl = alignHUD(dl, ALIGN_RIGHT);
    dl = printStyledText(dl, 3, 0x370, 0x50, sp34, 1);
    dl = popHUD(dl, ALIGN_RIGHT);
    return dl;
}

// @recomp: Draw Cannon Game lens HUD
RECOMP_PATCH Gfx *func_global_asm_806FEF7C(Gfx *dl, Actor *arg1) {
    dl = func_global_asm_806FEDB0(dl, arg1->PaaD->unk1A4);
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gDPSetPrimColor(dl++, 0, 0, 0x00, 0x00, 0x00, 0xFF);

    s32 width, height;
    recomp_get_ui_bounds(&width, &height);

    return displayImage(dl, 0x3C, 3, 1, 0x40, 0x40, 0xA0, 0x78, (5.0f * width) / 320.0f + 1.0f, (5.0f * width) / 320.0f + 1.0f, 0, 0.001f);
}

// @recomp: Cannon game shots remaining HUD
RECOMP_PATCH Gfx *func_global_asm_8068DAF4(Gfx *dl, u8 *arg1) {
    u8 sp38[8];

    gSPDisplayList(dl++, &D_1000118);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetPrimColor(dl++, 0, 0, 0xFF, 0xFF, 0xFF, 0x96);

    _sprintf(sp38, "%d", *arg1);
    dl = alignHUD(dl, ALIGN_LEFT);
    dl = printStyledText(dl, 3, 260, 80, sp38, 1);
    dl = popHUD(dl, ALIGN_LEFT);
    return dl;
}

// @recomp: Helm Timer
RECOMP_PATCH Gfx *func_global_asm_8068E7B4(Gfx *dl, f32 arg1, f32 arg2, s32 seconds) {
    f32 sp54;
    f32 sp50;
    f32 sp4C;
    f32 pad48;
    s32 pad44;
    s32 minutes;
    char sp3C[4];
    s32 y;
    u8 pushed_matrix_group = FALSE;

    cur_drawn_model_transform_id = MTXTAG_HELMTIMER;
    cur_model_transform_id_offset = 0;
    gSPMatrix(dl++, &identity_fixed_mtx, G_MTX_PUSH | G_MTX_MUL | G_MTX_MODELVIEW);
    dl = set_model_matrix_group(dl, NULL, FALSE, &pushed_matrix_group);
    // 
    sp50 = arg2 - (func_global_asm_806FD894(0x86) * 0.5f);
    _sprintf(sp3C, ":");
    sp4C = getCenterOfString(6, sp3C) * 0.5f;
    sp54 = arg1 - sp4C;
    y = sp50 * 4.0f;
    minutes = seconds / 60;
    dl = printStyledText(dl, 6, sp54 * 4.0f, y, sp3C, 1);
    _sprintf(sp3C, "%2d", minutes);
    sp54 -= getCenterOfString(0x86, sp3C);
    dl = printStyledText(dl, 0x86, sp54 * 4.0f, y, sp3C, 1);
    _sprintf(sp3C, "%02d", seconds - (minutes * 60));
    dl = printStyledText(dl, 0x86, (arg1 + sp4C) * 4.0f, y, sp3C, 1);
    // 
    gSPPopMatrix(dl++, G_MTX_MODELVIEW);
    if (pushed_matrix_group) {
        dl = pop_model_matrix_group(dl);
    }
    return dl;
}
/* @recomp: Splitscreen - Troff 'n' Scoff's feeding pad asks about the player standing on it
 * (2026-11-01).
 *
 * Symptom (user): the hippo pad works in single player, does nothing in 3P - for player 1 too.
 *
 * Measured (ev=propcond, us.toml probe on func_global_asm_8063EA14, map 42): the pad is prop 0.
 * Its feed block is gated by three conditions; with player 1 (onpad=1) and then player 3
 * (onpad=4) standing on it, 0x0D(2) "a player is locked to this pad" = 1 and 0x01(1) "pad is
 * idle" = 1, but 0x06(9) = 0 every time. 0x06 calls D_global_asm_80748048[args[0]], and entry 9
 * (read from donkeykong64.decompressed.us.z64 at the table's ROM offset) is this function:
 * "does the player hold coloured bananas for this level". It reads PlayerProgress
 * [cc_player_index] and current_character_index[cc_player_index] - whichever viewport index
 * happens to be current during the object update, not whoever is on the pad - and in co-op every
 * player's coloured bananas live in record 0 (the 806F833C HUD redirect in us.toml /
 * changeCollectableCount), so any other record reads 0.
 *
 * So in Adventure splitscreen: record 0, and the Kong of the player standing on this pad
 * (arg1 is the prop id, the same identity test condition 0x0D uses: unk10C == prop, lock byte
 * engaged; the lock byte alone breaks ties - see the pad-warp notes in us.toml). If nobody
 * matches, the first player's Kong. Body otherwise verbatim (propScripts.c:3459-3462, matched).
 *
 * 2026-12-18: with several Kongs locked on the pad, the first one HOLDING bananas is asked about,
 * so a Kong with none standing beside one with some does not block the feed. Scoff's own choice
 * of feeder (ss_scoff_feeder, recomp_api.cpp) applies the same rule, so the Kong this test passes
 * for is the Kong that pays. */
extern u8 current_character_index[];
RECOMP_PATCH u8 func_global_asm_8064F358(s32 arg0, s32 arg1, s32 arg2, s32 arg3) {
    PlayerProgress *temp = &D_global_asm_807FC950[cc_player_index];
    /* SS-INSTR BEGIN */
    if (ss_adventure_splitscreen()) {
        s32 i, k = -1, weak = -1, locked = -1;
        u8 lvl = getLevelIndex(D_global_asm_8076A0AB, 0);

        for (i = 0; i < cc_number_of_players; i++) {
            Actor *pl = character_change_array[i].playerPointer;
            if (!character_change_array[i].does_player_exist || (pl == NULL) || (pl->unk10C != (s16)arg1)) {
                continue;
            }
            if (pl->locked_to_pad != 0) {
                u8 kk = (current_character_index[i] == 5) ? 4 : current_character_index[i];
                if (locked < 0) {
                    locked = i;
                }
                if (D_global_asm_807FC950[0].character_progress[kk].coloured_bananas[lvl] > 0) {
                    k = i;
                    break;
                }
                continue;
            }
            if (weak < 0) {
                weak = i;
            }
        }
        if (k < 0) {
            k = (locked >= 0) ? locked : (weak >= 0) ? weak : 0;
        }
        {
            /* Probe (2026-11-01): user reports the pad still only works for player 1. Log who was
             * asked about and what their Kong holds, on change, so "player 2's Kong has no
             * bananas of its own" is told apart from "the wrong player/Kong is checked". */
            static s32 ss_last = -1;
            /* Krusha (5) feeds Chunky's bananas: he is Chunky's double (2026-11-27). */
            u8 kong = (current_character_index[k] == 5) ? 4 : current_character_index[k];
            s32 n = D_global_asm_807FC950[0].character_progress[kong].coloured_bananas[getLevelIndex(D_global_asm_8076A0AB, 0)];
            s32 key = (k << 16) | (kong << 12) | (n & 0xFFF) | ((arg1 & 0xFF) << 20);
            if (key != ss_last) {
                ss_last = key;
                recomp_printf("[SS] t=0 m=%d np=%d p=%d ev=padbananas prop=%d kong=%d n=%d strong=%d\n",
                    (int)current_map, (int)cc_number_of_players, (int)k, (int)arg1, (int)kong, (int)n,
                    (weak < 0 || k != weak) ? 1 : 0);
            }
            return n > 0;
        }
    }
    /* SS-INSTR END */
    return temp->character_progress[current_character_index[cc_player_index]].coloured_bananas[getLevelIndex(D_global_asm_8076A0AB, 0)] > 0;
}

/* =============================================================================================
 * Sound in Adventure splitscreen: looping emitters, room ambience, banana bunches (2026-11-25)
 * =============================================================================================
 *
 * Found by the 2026-11-24 sound/controls sweep and checked against RecompiledFuncs. In co-op
 * DK64 uses three listener models, and they disagree with each other:
 *   - one-shots (playSoundAtPosition) take volume and pan from the NEAREST player's camera
 *     (loop over cc_number_of_players at 0x8060871C-0x8060880C; vanilla multiplayer design);
 *   - Kong voices (func_global_asm_80609B80) use the player's own camera;
 *   - looping and attached emitters (machinery, waterfalls, enemy hums, room ambience) go through
 *     func_global_asm_80603340 -> 80602E6C, which reads character_change_array[0] only.
 * So next to player 2, an enemy's hits and footsteps were audible but its hum was not, and every
 * loop panned as player 1 turned. The patches below make the emitters follow the nearest camera,
 * like the one-shots. Music, music zones and the global echo level deliberately stay with
 * player 1 (decision 2026-11-25: one shared music bus, player 1 leads).
 *
 * All three bodies are verified against the decomp by tools/ss_verify_patch.py. */

void func_global_asm_806357F8(s32 arg0, f32 *x, f32 *y, f32 *z, f32 *xRot, f32 *yRot, f32 *zRot, f32 *scale, f32 *arg8, u8 arg9);
void func_global_asm_806F50C8(s16 arg0, s16 arg1, s16 arg2, u8 arg3, u8 arg4, u8 arg5);
s16 func_global_asm_80632630(s32 arg0, f32 x, f32 y, f32 z, f32 arg4, u8 arg5);
void func_global_asm_806F54E0(u8, s32, u8);
void func_global_asm_806F79E0(s16, u8);
f32 func_global_asm_80602E6C(f32 arg0, f32 arg1, f32 arg2, u8 arg3, u8 arg4, f32 arg5);

extern f32 D_global_asm_80770DDC;
extern f32 D_global_asm_80770DE0;
extern f32 D_global_asm_80770DE8;
extern f32 D_global_asm_80770DEC;
extern f32 D_global_asm_80770DF0;
extern f32 D_global_asm_80770DF4;

/* The in-use player camera nearest (x, y, z): the same choice playSoundAtPosition makes for
 * one-shots (skips records whose byte 0, does_player_exist, is 0). Outside Adventure
 * splitscreen this is character_change_array itself, i.e. vanilla. */
static CharacterChange *ss_nearest_listener(f32 x, f32 y, f32 z) {
    CharacterChange *best = NULL;
    f32 best_d = 0.0f;
    s32 i;

    if (!ss_adventure_splitscreen()) {
        return character_change_array;
    }
    for (i = 0; (i < cc_number_of_players) && (i < 4); i++) {
        CharacterChange *cc = &character_change_array[i];
        f32 dx, dy, dz, d;
        if (!cc->does_player_exist) {
            continue;
        }
        dx = cc->look_at_eye_x - x;
        dy = cc->look_at_eye_y - y;
        dz = cc->look_at_eye_z - z;
        d = (dx * dx) + (dy * dy) + (dz * dz);
        if ((best == NULL) || (d < best_d)) {
            best = cc;
            best_d = d;
        }
    }
    return (best != NULL) ? best : character_change_array;
}

/* @recomp: Splitscreen - every looping or attached emitter is summed through here: 9 call
 * sites in the per-frame update func_global_asm_806057F8, the map's ambient loops in 80603450
 * (jal at 0x806040B4), and room ambience in 80664044 below. It is also the ONLY caller of
 * func_global_asm_80602E6C (RecompiledFuncs funcs_12.c). 80602E6C computes distance, the
 * vertical and behind-camera cuts, and pan from character_change_array[0]: the base is loaded
 * with a plain lw at 0x80602E78, 0x80602FA0, 0x806030C0 and 0x806030DC and never indexed. So for
 * this one call, point character_change_array at the nearest player's record and put it back.
 * Nothing 80602E6C calls reads it (80665E48, 80612D1C and 80612D10 are angle/trig helpers). */
RECOMP_PATCH f32 func_global_asm_80603340(f32 arg0, f32 arg1, f32 arg2, u8 arg3, u8 arg4, f32 arg5) {
    f32 temp_f0;
    f32 temp_f2;
    /* SS-INSTR BEGIN */
    CharacterChange *ss_saved_cc = character_change_array;
    character_change_array = ss_nearest_listener(arg0, arg1, arg2);
    /* SS-INSTR END */

    temp_f0 = func_global_asm_80602E6C(arg0, arg1, arg2, arg3, arg4, arg5);
    /* SS-INSTR BEGIN */
    character_change_array = ss_saved_cc;
    /* SS-INSTR END */
    if (temp_f0 < 10.0f) {
        return 0.0f;
    }
    temp_f2 = D_global_asm_80770DDC * 0.007874015748031496;
    D_global_asm_80770DE8 += temp_f0 * temp_f2;
    D_global_asm_80770DEC += temp_f0 * (1.0f - temp_f2);
    if (D_global_asm_80770DE0 > 0.0f) {
        D_global_asm_80770DF0 += temp_f0 * D_global_asm_80770DE0;
    }
    if (D_global_asm_80770DE0 < 0.0f) {
        D_global_asm_80770DF4 -= temp_f0 * D_global_asm_80770DE0;
    }
    return temp_f0;
}

/* Room-ambience emitter table (code_68AA0.c). Copied exactly: the vanilla loop reads unk7[j]
 * for j up to 4, deliberately past the declared one-element array into unk8/unk9/unkA, so the
 * layout (stride 0xC) must not change. Renamed to avoid clashing with the decomp's typedef. */
typedef struct {
    s16 unk0;
    s16 unk2;
    s16 unk4;
    u8 unk6;
    s8 unk7[1];
    s8 unk8[1];
    s8 unk9;
    s16 unkA;
} SsStruct807F9420;

extern SsStruct807F9420 *D_global_asm_807F9420;
extern s16 D_global_asm_807F9424;

/* Is a player other than player 1 standing in `chunk`? Adventure splitscreen only. */
static s32 ss_other_player_in_chunk(s32 chunk) {
    s32 i;

    if ((chunk < 0) || !ss_adventure_splitscreen()) {
        return FALSE;
    }
    for (i = 1; (i < cc_number_of_players) && (i < 4); i++) {
        if (character_change_array[i].does_player_exist && (character_change_array[i].chunk == chunk)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* @recomp: Splitscreen - room ambience plays when ANY player's camera is in the emitter's chunks.
 * Each emitter lists up to five chunks (unk7[], -1 terminated) and was kept only when
 * character_change_array[0].chunk (player 1's camera) was among them (code_68AA0.c:79; recompiled
 * 0x806640D4 reads the base without an index). So a room's ambience was dropped before any
 * distance test unless player 1 was in it. It now also counts when another player's camera is
 * there; 80603340 above then measures it from the nearest camera. */
RECOMP_PATCH void func_global_asm_80664044(u8 arg0, u8 arg1, u8 arg2, f32 arg3) {
    s32 new_var;
    s32 found;
    s32 j;
    s32 i;

    for (i = 0; i < D_global_asm_807F9424; i++) {
        if (arg0 == D_global_asm_807F9420[i].unk6) {
            new_var = TRUE;
            j = 0;
            found = FALSE;
            while (TRUE) {
                if (D_global_asm_807F9420[i].unk7[j] == (*character_change_array).chunk) {
                    found = new_var;
                }
                /* SS-INSTR BEGIN */
                else if (ss_other_player_in_chunk(D_global_asm_807F9420[i].unk7[j])) {
                    found = new_var;
                }
                /* SS-INSTR END */

                // fake match
                if (1) {
                }

                j++;
                if (((j >= 5) || found) || (D_global_asm_807F9420[i].unk7[j] == -1)) {
                    break;
                }
            }

            if (found) {
                func_global_asm_80603340(D_global_asm_807F9420[i].unk0, D_global_asm_807F9420[i].unk2, D_global_asm_807F9420[i].unk4, arg1, arg2, arg3);
            }
        }
    }
}

/* @recomp: Splitscreen - a banana bunch makes a sound in co-op (2026-11-25).
 *
 * In single player a bunch spawns five single bananas that fly to the HUD
 * (func_global_asm_806F50C8), and each one plays the single-banana sound 0x2A0 when it lands
 * (func_global_asm_806F79E0, cases 0xA/0xD/0x16/0x1E/0x1F). With 2+ players vanilla takes the
 * Kong Battle path instead: each banana is credited straight away through
 * func_global_asm_806F54E0, which plays nothing for these types, and the pickup's own
 * 806F79E0(0x2B) is silent too (code_F9450.c, case 0x2B: break). So bunches were silent in
 * co-op. Keep the immediate credit, since the fly-to-HUD queue is player 1's HUD, and play the
 * single-banana sound once for the bunch. */
RECOMP_PATCH void func_global_asm_806F58A0(u8 arg0, s16 arg1, Actor *arg2) {
    s32 var_s0;
    s32 i;
    f32 x, y, z;
    f32 xRot, yRot, zRot;
    f32 scale;
    f32 sp60;
    s16 var_s2;

    if (cc_number_of_players == 1) {
        func_global_asm_806357F8(arg1, &x, &y, &z, &xRot, &yRot, &zRot, &scale, &sp60, 1);
    }

    switch (arg2->unk58) {
        case ACTOR_DIDDY:
            var_s2 = 0xA;
            break;
        case ACTOR_TINY:
            var_s2 = 0x16;
            break;
        case ACTOR_LANKY:
        case ACTOR_ENGUARDE:
            var_s2 = 0x1E;
            break;
        case ACTOR_CHUNKY:
        case ACTOR_KRUSHA:
            var_s2 = 0x1F;
            break;
        case ACTOR_DK:
        case ACTOR_RAMBI:
            var_s2 = 0xD;
            break;
        default:
            var_s2 = 0xD;
            break;
    }
    var_s0 = 0;
    for (i = 0; i != 5; i++) {
        if (cc_number_of_players == 1) {
            func_global_asm_806F50C8(func_global_asm_80632630(var_s2, x, y, z, 0.0f, 0), var_s2, var_s0, 1, 0, 1);
        } else {
            func_global_asm_806F54E0(arg0, var_s2, 0);
            /* SS-INSTR BEGIN */
            if ((i == 0) && ss_adventure_splitscreen()) {
                func_global_asm_806F79E0(var_s2, arg0);
            }
            /* SS-INSTR END */
        }
        var_s0 += 3;
    }
}

void func_global_asm_80613194(Actor *actor, s16 arg1); /* functions.h:498 */
s16 playSoundAtPosition(f32 x, f32 y, f32 z, s16 arg3, u8 arg4, s16 arg5, u8 arg6, u8 arg7, f32 arg8, u8 arg9); /* functions.h:293 */

/* @recomp: Splitscreen - Krusha is Chunky's double in Adventure co-op (2026-11-27), so a Gorilla
 * Gone pad must sound like Chunky's. Vanilla gives a non-Chunky actor only the gameplay flag
 * (PaaD->unk1F0 0x40) and the shadow_opacity fade to 100 in the countdown (code_CEAE0.c:737-744).
 * The model swap to Chunky's Gorilla Gone model 0x10 is skipped on purpose for Krusha: it is a
 * whole replacement model, so he would turn into a ghostly Chunky. Only the sfx and the music are
 * added. Verified against the decomp by tools/ss_verify_patch.py (code_F56F0.c:361-372). */
RECOMP_PATCH void func_global_asm_806F1250(Actor *arg0) {
    PlayerAdditionalActorData *PaaD = arg0->PaaD;
    if (arg0->unk58 == ACTOR_CHUNKY) {
        func_global_asm_80613194(arg0, 0x10);
        playSoundAtPosition(arg0->x_position, arg0->y_position, arg0->z_position, 0x2E2, 0xFF, 0xA0, 0, 0x32, 0.0f, 0);
        if ((D_global_asm_807FBB68 & 2) == 0) {
            // Gorilla Gone
            playSong(MUSIC_108_GORILLA_GONE, 1.0f);
        }
    }
    /* SS-INSTR BEGIN */
    else if ((arg0->unk58 == ACTOR_KRUSHA) && ss_adventure_splitscreen()) {
        playSoundAtPosition(arg0->x_position, arg0->y_position, arg0->z_position, 0x2E2, 0xFF, 0xA0, 0, 0x32, 0.0f, 0);
        if ((D_global_asm_807FBB68 & 2) == 0) {
            playSong(MUSIC_108_GORILLA_GONE, 1.0f);
        }
    }
    /* SS-INSTR END */
    PaaD->unk1F0 |= 0x40;
}

void func_global_asm_80613214(Actor *actor); /* functions.h:500 */
void func_global_asm_80602B60(s32 arg0, u8 arg1); /* functions.h:271 */

/* @recomp: Splitscreen - the end of Gorilla Gone, the stop paired with the start above
 * (2026-11-28). The 806F1250 patch starts the Gorilla Gone song (0x6C, MUSIC_108) for Krusha, but
 * vanilla stops it here only for ACTOR_CHUNKY.
 * When the effect simply runs out, the countdown already stops 0x6C for every Kong before calling
 * this: 806CB53C at 0x806CBC5C, code_CEAE0.c:753-756, with no actor-type test. So this branch matters
 * only when the effect ends EARLY, through 806C93E4 (code_CC800.c:579) - a bananaport or an exit
 * taken while Gorilla Gone is active (806E56EC case 9 and cases 5/3, 0x806834DC). That path clears
 * unk1F0 0x40, so the countdown's stop never runs, and Krusha's song kept playing until something
 * else replaced the music. (The first version of this comment named the wrong mechanism; corrected
 * in the 2026-11-28 fix review.) 80602B60 clears a slot only if it holds 0x6C, so the stop is a no-op
 * when the start was skipped (D_global_asm_807FBB68 & 2).
 * Krusha's model was never swapped, so the 80613214 model restore is not added, only the stop. The
 * gate is the start's own gate, so the two stay paired. 21 instructions, matched (RecompiledFuncs
 * agrees with the decomp line for line). Verified against the decomp by tools/ss_verify_patch.py
 * (code_F56F0.c:374-381). */
RECOMP_PATCH void func_global_asm_806F12FC(Actor *actor) {
    PlayerAdditionalActorData *PaaD = actor->PaaD;
    if (actor->unk58 == ACTOR_CHUNKY) {
        func_global_asm_80613214(actor);
        func_global_asm_80602B60(0x6C, 0);
    }
    /* SS-INSTR BEGIN */
    else if ((actor->unk58 == ACTOR_KRUSHA) && ss_adventure_splitscreen()) {
        func_global_asm_80602B60(0x6C, 0);
    }
    /* SS-INSTR END */
    PaaD->unk1F0 &= ~0x40;
}

/* @recomp: Splitscreen - a player's own-tile viewport gets the TILED alignment (2026-11-28).
 * 806FEDB0(dl, p) loads player p's tile viewport and scissor for the first-person overlays drawn
 * from the overlay drain AFTER the viewport loop: the sniper scope and reticle, the fairy-camera
 * frame and shutter, the cannon lens and the fairy-photo result (callers 806FEF7C and siblings,
 * plus the patched ones at patches_ui.c ~1259/2045/5320). The loop's TILED alignment is reset to
 * NONE straight after the loop, and RT64 latches the alignment when gSPViewport is issued
 * (rt64_rsp.cpp:898-914). A NONE viewport narrower than the frame is compressed into its 4:3 band
 * and its projection is not aspect-corrected (rt64_framebuffer_renderer.cpp:1499-1505,
 * rt64_projection_processor.cpp:95-101). So in a half-width tile (3P bottom, 4P) the scope mask
 * and shutter covered only the tile's centre 4:3 part, the reticle was off, and the outer strips
 * showed the world unmasked. Which tile a player had decided it: the "only some screens" part of
 * the widescreen report (vis-viewport-806fedb0-firstperson-overlays,
 * vis-shared-806FEDB0-overlays-not-tiled). Marking the viewport TILED maps it across the widened
 * tile and aspect-corrects it like the tile's own 3D, which is what the overlays' widescreen
 * scaling already assumes in single player's full-width view. The alignment is reset to NONE
 * straight after, as the drain expects. Inside the loop, the only caller is the sun (player 1's
 * tile, 80707980), and 8062C29C re-asserts TILED with its own viewport after the sky pass.
 * Adventure splitscreen only (AB4 >= 2): single player and Kong Battle emit exactly the vanilla
 * list. Verified against the decomp by tools/ss_verify_patch.py (code_103AB0.c:32-48). */
RECOMP_PATCH Gfx *func_global_asm_806FEDB0(Gfx *dl, u8 arg1) {
    gDPPipeSync(dl++);
    /* SS-INSTR BEGIN */
    if ((D_global_asm_80750AB4 >= 2) && ss_adventure_splitscreen()) {
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_TILED, 0, 0);
    }
    /* SS-INSTR END */
    gSPViewport(dl++, osVirtualToPhysical(&character_change_array[arg1].unk250[D_global_asm_807444FC]));
    /* SS-INSTR BEGIN */
    if ((D_global_asm_80750AB4 >= 2) && ss_adventure_splitscreen()) {
        gEXSetViewportAlign(dl++, G_EX_ORIGIN_NONE, 0, 0);
    }
    /* SS-INSTR END */
    gDPSetScissor(
        dl++,
        G_SC_NON_INTERLACE,
        character_change_array[arg1].unk270[0],
        character_change_array[arg1].unk270[1],
        character_change_array[arg1].unk270[2],
        character_change_array[arg1].unk270[3]
    );
    gSPDisplayList(dl++, &D_1000118);
    gDPSetCombineMode(dl++, G_CC_MODULATEIA_PRIM, G_CC_MODULATEIA_PRIM);
    gDPSetRenderMode(dl++, G_RM_CLD_SURF, G_RM_CLD_SURF2);
    gSPMatrix(dl++, &D_2000080, G_MTX_NOPUSH | G_MTX_LOAD | G_MTX_PROJECTION);
    return dl;
}

/* @recomp: Splitscreen - size-filtered walls test the COLLIDING Kong, not player 1 (2026-11-28).
 *
 * Every wall triangle carries a filter code (+0x50), and the collision loop skips the wall when
 * 80672CBC(code) returns 0 (code_77B90.s:1083-1090). The moving actor's type is
 * D_global_asm_807FB53C (set per collision by 80672C70(actor->unk58), code_70FD0.c:1033/1482), but
 * the SIZE and state it is compared with were read from player 1: character_change_array[0].unk2C0
 * (cases 2, 3 and 7) and gPlayerPointer->PaaD (cases 6 and 7). In co-op that meant:
 * - With Tiny as player 2-4, Mini Monkey did not let her through the small-Tiny-only walls
 *   (code 2), and the walls meant to stop small Tiny (code 3) did not, because player 1 was
 *   normal size. Mini Monkey passages could not be done by Tiny unless she was player 1.
 * - While player 1 was Hunky Chunky, a normal-size Tiny elsewhere walked through Mini Monkey walls.
 * - Hunky Chunky as player 2-4 walked THROUGH the code-7 walls that stop big Chunky.
 * (A TRUE return makes the wall solid; the collision loop skips the wall on FALSE.)
 * Found by the 2026-11-28 player-2-4 audit (p24-wall-filter-p1-size, confirmed in
 * RecompiledFuncs: case 2 0x80672D38/0x80672D40, case 3 0x80672D6C/0x80672D74, case 6
 * 0x80672DC4-0x80672DD4).
 *
 * The vanilla body is kept verbatim. Inside the SS-INSTR block, block-scope locals SHADOW the three
 * globals it reads, so its unchanged statements read the colliding player's entry:
 * - character_change_array: the entry of the player whose Kong has this actor type. Normally that
 *   is the player being ticked (a player's collision runs in its own tick, where 8067B100 has set
 *   cc_player_index); otherwise the first in-use player of that type (two players on one Kong is
 *   the only ambiguity left).
 * - gPlayerPointer: that player's actor.
 * - D_global_asm_807FB53C: the type, with Krusha (7) read as Chunky (6), so the code-7 walls that
 *   stop a Hunky Chunky stop a Hunky Krusha too, the double he is (ARCHITECTURE.md §7). Only case 7
 *   can tell 6 and 7 apart.
 * Outside Adventure splitscreen every local equals its global, so single player and Kong Battle
 * are unchanged. The initialisers are helper calls, because a local cannot read the global it
 * shadows. Verified against the decomp by tools/ss_verify_patch.py (code_70FD0.c:1789-1840). */
extern s32 D_global_asm_807FB53C;
extern u8 D_global_asm_807FB548;
static CharacterChange *ss_wall_cc(void) {
    s32 t = D_global_asm_807FB53C;
    s32 i;
    if (!ss_adventure_splitscreen() || (character_change_array == NULL)) {
        return character_change_array;
    }
    if ((cc_player_index < cc_number_of_players) && character_change_array[cc_player_index].does_player_exist &&
        (character_change_array[cc_player_index].playerPointer != NULL) &&
        (character_change_array[cc_player_index].playerPointer->unk58 == t)) {
        return &character_change_array[cc_player_index];
    }
    for (i = 0; i < cc_number_of_players; i++) {
        if (character_change_array[i].does_player_exist && (character_change_array[i].playerPointer != NULL) &&
            (character_change_array[i].playerPointer->unk58 == t)) {
            return &character_change_array[i];
        }
    }
    return character_change_array;
}
static Actor *ss_wall_player(void) {
    CharacterChange *cc;
    if (!ss_adventure_splitscreen()) {
        return gPlayerPointer;
    }
    cc = ss_wall_cc();
    return ((cc != NULL) && (cc->playerPointer != NULL)) ? cc->playerPointer : gPlayerPointer;
}
static s32 ss_wall_type(void) {
    if ((D_global_asm_807FB53C == ACTOR_KRUSHA) && ss_adventure_splitscreen()) {
        return ACTOR_CHUNKY;
    }
    return D_global_asm_807FB53C;
}
RECOMP_PATCH s32 func_global_asm_80672CBC(s8 arg0) {
    PlayerAdditionalActorData *PaaD;
    /* SS-INSTR BEGIN */
    CharacterChange *character_change_array = ss_wall_cc();
    Actor *gPlayerPointer = ss_wall_player();
    s32 D_global_asm_807FB53C = ss_wall_type();
    /* SS-INSTR END */

    switch (arg0) {
        case 0:
            if (D_global_asm_807FB53C == 0xBC) {
                return TRUE;
            }
            break;
        case 1:
            if (D_global_asm_807FB53C != 0xBC) {
                return TRUE;
            }
            break;
        case 2:
            if ((D_global_asm_807FB53C != 5) || (character_change_array->unk2C0 == 1)) {
                return TRUE;
            }
            break;
        case 3:
            if ((D_global_asm_807FB53C == 5) && (character_change_array->unk2C0 != 1)) {
                return TRUE;
            }
            break;
        case 4:
            if (D_global_asm_807FB53C == 8) {
                return TRUE;
            }
            break;
        case 5:
            D_global_asm_807FB548 = 1;
            return TRUE;
        case 6:
            PaaD = gPlayerPointer->PaaD;
            if ((D_global_asm_807FB53C == 3) && (PaaD->unk1A3 != 0)) {
                return TRUE;
            }
            break;
        case 7:
            PaaD = gPlayerPointer->PaaD;
            if ((D_global_asm_807FB53C == 6) && ((character_change_array->unk2C0 != 1) || (PaaD->unk1CC != PaaD->unk1C0))) {
                return TRUE;
            }
            break;
        case 8:
            if (D_global_asm_807FB53C == 9) {
                return TRUE;
            }
            break;
    }
    return FALSE;
}
