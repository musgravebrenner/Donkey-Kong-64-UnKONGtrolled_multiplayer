#include <cmath>

#include "recomp.h"
#include "librecomp/overlays.hpp"
#include "librecomp/addresses.hpp"
#include "donk_config.h"
#include "recompinput/recompinput.h"
#include "recompinput/players.h"
#include "recompui/recompui.h"
#include "recompui/renderer.h"
#include "donk_sound.h"
#include "donk_draw.h"
#include "librecomp/helpers.hpp"
#include "../patches/input.h"
#include "../patches/graphics.h"
#include "../patches/sound.h"
#include "../patches/options.h"
#include "ultramodern/ultramodern.hpp"
#include "ultramodern/config.hpp"
#include "../lib/N64ModernRuntime/thirdparty/xxHash/xxh3.h"
#include "dk64_autotest.h"

extern "C" void recomp_update_inputs(uint8_t* rdram, recomp_context* ctx) {
    recompinput::poll_inputs();
}

extern "C" void recomp_puts(uint8_t* rdram, recomp_context* ctx) {
    PTR(char) cur_str = _arg<0, PTR(char)>(rdram, ctx);
    u32 length = _arg<1, u32>(rdram, ctx);

    /* This runs on the recompiled game's thread, whose stack is sized from
     * the original N64 osCreateThread call and is far smaller than a host
     * thread's - so keep it stack-trivial. dbg_log_putc is just an atomic
     * increment plus a byte store into a ring buffer that the logger thread
     * drains; doing real stdio here instead overruns that stack and trips
     * STATUS_STACK_BUFFER_OVERRUN during boot. */
    for (u32 i = 0; i < length; i++) {
        char c = (char)MEM_B(i, (gpr)cur_str);
        fputc(c, stdout);
        recompinput::dbg_log_putc(c);
    }
}

/* Diagnostic for the Adventure-mode pad-warp identity hook (us.toml
 * [[patches.hook]] on func_global_asm_8063FA48 at 0x80641578). Called straight
 * from the recompiled game thread, so it obeys the same rule as recomp_puts
 * above: no stdio and no formatting library, just the atomic ring push. Remove
 * along with the rest of the [ss]/[probe] scaffolding before release. */
static void ss_push_c(char c) { recompinput::dbg_log_putc(c); }
static void ss_push_s(const char* s) { while (*s) ss_push_c(*s++); }
static void ss_push_i(int32_t v) {
    char buf[12];
    int i = 0;
    if (v < 0) { ss_push_c('-'); v = -v; }
    do { buf[i++] = (char)('0' + (v % 10)); v /= 10; } while (v != 0 && i < 11);
    while (i > 0) ss_push_c(buf[--i]);
}

/* via:    -1 no match, 0 matched this script's own object, >0 matched an object a 0x31
 *         condition in the block points at (the trigger-chain case; see us.toml).
 * linked: the first such linked object id, or -1 if the block has no 0x31 condition. */
extern "C" void ss_log_padwarp(int32_t prop_id, int32_t n_players, int32_t chosen, int32_t strong, int32_t map,
                               int32_t via, int32_t linked) {
    auto push_c = ss_push_c;
    auto push_s = ss_push_s;
    auto push_i = ss_push_i;
    /* Emitted in the mod's own [SS] record format so that
     * mods/dk64_splitscreen_main_game/tools/ss_logcheck.py can parse it
     * alongside everything else - see docs/splitscreen/TELEMETRY.md. The frame
     * counter lives in the mod and is not reachable from here, so t=0 marks
     * "engine-side, no frame context"; the analyser only uses t for ordering
     * and coverage, so that is harmless.
     *
     * p= is the resolved player when the identity test matched, and '*' when it
     * did not (meaning vanilla's hardcoded player 1 stands). chosen= repeats it
     * explicitly so the no-match case is still greppable. */
    push_s("[SS] t=0 m=");    push_i(map);
    push_s(" np=");           push_i(n_players);
    if (chosen >= 0) {
        push_s(" p=");        push_i(chosen);
    } else {
        push_s(" p=*");
    }
    push_s(" ev=padwarp prop="); push_i(prop_id);
    push_s(" chosen=");       push_i(chosen);
    push_s(" strong=");       push_i(strong);
    push_s(" via=");          push_i(via);
    push_s(" linked=");       push_i(linked);
    push_c((char)10); /* newline, written numerically on purpose */
}

/* A bananaport warp handed to a second player on the same pad (us.toml, routing hook at
 * 0x80641578). Logged for the first 32 per map only: while both players stand still it repeats
 * every frame. */
extern "C" void ss_log_padwarp_also(int32_t map, int32_t n_players, int32_t prop_id, int32_t player) {
    static int32_t seen_map = -1;
    static int n = 0;
    if (map != seen_map) { seen_map = map; n = 0; }
    if (n >= 32) return;
    n++;
    ss_push_s("[SS] t=0 m=");  ss_push_i(map);
    ss_push_s(" np=");         ss_push_i(n_players);
    ss_push_s(" p=");          ss_push_i(player);
    ss_push_s(" ev=padwarp_also prop="); ss_push_i(prop_id);
    ss_push_c((char)10);
}

/* Probe for the Troff 'n' Scoff hippo (us.toml entry hook on func_global_asm_806BE09C,
 * 2026-11-01). User: standing on the feeding pad does nothing. The log showed player 1 (DK)
 * locked to the pad on map 42 and no banana fed, but not whether the "feed" message (type 3,
 * value 1, read by func_global_asm_806BDD90) ever reached the hippo, nor what count it would
 * have fed from. Same rules as ss_log_padwarp: game thread, ring push only. */
extern "C" void ss_log_hippo(int32_t map, int32_t n_players, int32_t chosen, int32_t msgs,
                             int32_t type0, int32_t val0, int32_t count, int32_t state, int32_t calls) {
    ss_push_s("[SS] t=0 m=");   ss_push_i(map);
    ss_push_s(" np=");          ss_push_i(n_players);
    ss_push_s(" p=");           ss_push_i(chosen);
    ss_push_s(" ev=hippo msgs="); ss_push_i(msgs);
    ss_push_s(" type0=");       ss_push_i(type0);
    ss_push_s(" val0=");        ss_push_i(val0);
    ss_push_s(" cb=");          ss_push_i(count);
    ss_push_s(" state=");       ss_push_i(state);
    ss_push_s(" calls=");       ss_push_i(calls);
    ss_push_c((char)10);
}

extern "C" int32_t ss_adv_split(uint8_t* rdram);
extern "C" int32_t ss_player_index_of(uint8_t* rdram, gpr actor);
extern "C" void ss_tb_set(int32_t slot, uint32_t value);
extern "C" uint32_t ss_tb_get(int32_t slot);

/* Troff 'n' Scoff: which player feeds him this tick (us.toml entry hook on 806BE09C, which then
 * makes that player "player 1" for his tick). 2026-12-18.
 *
 * Until now this was the player NEAREST Scoff. The feed amount (806F8AD4(0, 0), player 0's
 * coloured-banana counter) and the Kong credited (current_character_index[0]) both come from
 * that player, so a Kong walking past him stole the feed. Measured by coop_scoff_feed_crowd, 2P:
 * DK locked on the pad 229 units from Scoff, Diddy standing 70 from him -> Scoff ate Diddy's 3
 * bananas, DK kept his; on Diddy's turn Diddy had none left and the pad never fired again. The
 * user's report "it still only works for player 1" (2026-11-01) fits.
 *
 * Now, in order:
 * 1. While Scoff is eating (control state 0x12) the feeder latched when the request arrived, so a
 *    feed cannot change hands half way (each banana is charged to "player 1" every 4 ticks).
 * 2. A player on the feeding pad - prop id 0, the room's only pad (type 301 at (601,100,785),
 *    from the 2026-12-18 map-42 script dump): locked to it, or in the feeding pose (0x6C) the
 *    pad puts them in. The pose unlocks the Kong, and the pad's feed request (execution 0x59,
 *    10 ticks after the pose) finds nobody locked: the first version of this test, lock only,
 *    fell through to "nearest" and failed coop_scoff_feed_crowd exactly as before. Preferring
 *    the first one whose
 *    counter (HUD block p, item 0: what Scoff will feed from) is non-zero. The pad's own "has
 *    bananas" test (the 8064F358 patch, patches_ui.c) applies the same rule, so the Kong the pad
 *    asked about is the Kong that pays.
 * 3. Otherwise the nearest, as before: outside a feed the choice only aims his idle behaviour.
 * The feeder is latched (slot 14 = player + 1) when the type-3 feed request is in his queue this
 * tick (count u8 0x807FBDC4, types s32[] 0x807FBDC8 - the drained D_global_asm_807FBB70). */
/* The player on pad `prop`: the first one locked to it (locked_to_pad, unk10C == prop - the
 * identity test condition 0x0D uses), or -1. With `hud` given, prefer the first such player whose
 * coloured-banana counter (HUD block p, item 0) is non-zero - Troff 'n' Scoff's feeding pad, where
 * the 8064F358 patch (patches_ui.c) asks about that same player. */
static int32_t ss_pad_occupant(uint8_t* rdram, int32_t prop, gpr hud) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    int32_t first = -1;
    if (arr == 0) return -1;
    if (n > 4) n = 4;
    for (int i = 0; i < n; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        if (MEM_BU(0x0, e) == 0 || pl == 0) continue;
        if (MEM_BU(0x110, pl) == 0 || MEM_H(0x10C, pl) != (int16_t)prop) continue;
        if (hud == 0) return i;
        if (first < 0) first = i;
        gpr item = (gpr)(int32_t)MEM_W(0x0, hud + (gpr)i * 0x2D0);
        if (item != 0 && MEM_HU(0x0, item) > 0) return i;
    }
    return first;
}

/* Prop-script execution 0x19 is setAction(args[0], NULL, 0): player index 0, hardcoded
 * (code_42630.c:1620; recompiled 0x80641084-0x80641090, the delay slot zeroes $a2). On Troff 'n'
 * Scoff's feeding pad it is the feeding pose, action 71 -> control state 0x6C, about 200 ticks
 * during which the Kong cannot move. Measured 2026-12-18, coop_scoff_feed 2P: on player 2's turn
 * player 1 - standing elsewhere - was frozen in 0x6C for 201 ticks, player 2 never posed.
 *
 * Same shape as the 0x49 pad-warp fix: the player is the one standing on the prop whose script
 * runs. The delay slot rules out changing $a2 at the call, so a marker hook on the jal
 * (0x8064108C) records the prop id here and setAction's entry hook re-addresses its player
 * index. Nobody on the prop, or outside Adventure co-op: index 0 stands, as in vanilla.
 * Slot 15 = 0x10000 | prop id while armed. */
extern "C" void ss_mark_prop_action(uint8_t* rdram, int32_t prop) {
    (void)rdram;
    ss_tb_set(15, 0x10000u | (uint16_t)prop);
}

/* A scripted door's arrival walk-out is everyone's (2026-12-19). Creepy Castle's entrance from its
 * lobby is a scripted door, prop 201, whose script (dumped by ev=propscript, boss_lose_castle 4P)
 * runs: state 1 + a player within 250 (condition 0x13) -> open, cutscene 29, setAction(90, NULL, 0)
 * -> control state 0x88, the walk out of the doorway (806F0700); state 2 -> timer -> state 3, armed;
 * state 3 + a PLAYER TOUCHING THE DOOR (condition 0x10, args 1,1: unk5C == 1 and the colliding
 * actor's class & 1) -> cutscene 30, setAction(89) -> 0x87 walk in; state 4 -> timer -> execution
 * 0x8D, which leaves the level (80600044 -> 805FF378(lobby, 1)) with no lockout test. Every co-op
 * player spawns inside the doorway, but the walk-out went to player index 0 only (execution 0x19
 * hardcodes it), so players 2-4 stood in the door until it armed, touched it, and took the whole
 * team to the Castle Lobby: ev=propexit at that moment had p1-p3 at the spawn (316,391,412), cs 12.
 * Measured three runs out of three; the 1P route through the same door passes. So action 90 from a
 * prop script is replicated to every other player, exactly as setAction(90, NULL, i) would store it
 * (code_EFDC0.c:35: action_initiated +0x29C only if higher, unk2A0 = NULL, unk2A8/AC/B0 =
 * D_807FD6F0[0..2]); each runs 806F0700 in its own tick. Other prop actions stay with the one player
 * on the prop - the Troff 'n' Scoff feeding pose must not pose everyone. Log: ev=propaction_also. */
/* The action alone is not enough. 806F0700 (code_EFDC0.c:1414) teleports the Kong to
 * PaaD->unk22C/230/234 and shrinks it, and the 0x88 handler (806DF280, code_D78D0.c) then moves it
 * by PaaD->unk220/228 each frame while it grows back. Those are written for player 1 only -
 * execution 0x78, for one, writes character_change_array->playerPointer->PaaD (code_42630.c:1170).
 * The first version replicated just the action: players 2-4 were put at (0,0,0), fell out of the
 * world and died (boss_lose_castle 4P, 2026-12-19: p=1 cs 136 at x=0 z=0, then cs 57, hp 0). So
 * player 1's walk-out block, PaaD +0x220..+0x234 (velocity x,y,z then start x,y,z; PaaD at Actor
 * +0x174), is copied to each player the action is handed to. */
/* setAction(action, NULL, i) for character_change_array record e, exactly as code_EFDC0.c:35
 * stores it: only if higher than what is pending; unk2A0 = NULL; unk2A8/AC/B0 = D_807FD6F0[0..2].
 * The player runs it in their own tick (806EB194). Returns 1 if stored. */
static int32_t ss_set_action_null(uint8_t* rdram, gpr e, int32_t action) {
    if (MEM_H(0x29C, e) >= (int16_t)action) return 0;
    MEM_H(0x29C, e) = (int16_t)action;
    MEM_W(0x2A0, e) = 0;
    MEM_W(0x2A8, e) = MEM_W(0x0, (int32_t)0x807FD6F0);
    MEM_W(0x2AC, e) = MEM_W(0x4, (int32_t)0x807FD6F0);
    MEM_W(0x2B0, e) = MEM_W(0x8, (int32_t)0x807FD6F0);
    return 1;
}

#define SS_ACTION_DOOR_WALK_OUT 90
static void ss_prop_action_also(uint8_t* rdram, int32_t action, int32_t prop) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    gpr p0, src;
    union { uint32_t u; float f; } sx, sy, sz;
    if (arr == 0) return;
    p0 = (gpr)(int32_t)MEM_W(0x4, arr);
    src = p0 != 0 ? (gpr)(int32_t)MEM_W(0x174, p0) : 0;
    if (src == 0) return;
    sx.u = (uint32_t)MEM_W(0x22C, src); sy.u = (uint32_t)MEM_W(0x230, src); sz.u = (uint32_t)MEM_W(0x234, src);
    if (n > 4) n = 4;
    for (int32_t i = 1; i < n; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        gpr dst = pl != 0 ? (gpr)(int32_t)MEM_W(0x174, pl) : 0;
        if (MEM_BU(0x0, e) == 0 || dst == 0) continue;
        if (MEM_H(0x29C, e) >= (int16_t)action) continue;
        for (int32_t off = 0x220; off <= 0x234; off += 4) {
            MEM_W(off, dst) = MEM_W(off, src);
        }
        ss_set_action_null(rdram, e, action);
        ss_push_s("[SS] t=0 m="); ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");        ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=");         ss_push_i(i);
        ss_push_s(" ev=propaction_also prop="); ss_push_i(prop);
        ss_push_s(" action=");    ss_push_i(action);
        ss_push_s(" from=");      ss_push_i((int32_t)sx.f); ss_push_c(',');
        ss_push_i((int32_t)sy.f); ss_push_c(','); ss_push_i((int32_t)sz.f);
        ss_push_c((char)10);
    }
}

extern "C" int32_t ss_prop_action_player(uint8_t* rdram, int32_t player, int32_t action) {
    uint32_t mark = ss_tb_get(15);
    int32_t prop, k;
    if (mark == 0) return player;
    ss_tb_set(15, 0);
    if ((player & 0xFF) != 0 || !ss_adv_split(rdram)) return player;
    prop = (int16_t)(mark & 0xFFFF);
    if ((int16_t)action == SS_ACTION_DOOR_WALK_OUT) {
        ss_prop_action_also(rdram, (int16_t)action, prop);
    }
    k = ss_pad_occupant(rdram, prop, MEM_W(0x0, (int32_t)0x8076A0A8) == 42
                                         ? (gpr)(int32_t)MEM_W(0x0, (int32_t)0x80754280) : 0);
    if (k > 0) {
        static int n_logged = 0;
        if (n_logged < 32) {
            n_logged++;
            ss_push_s("[SS] t=0 m="); ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
            ss_push_s(" np=");        ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
            ss_push_s(" p=");         ss_push_i(k);
            ss_push_s(" ev=propaction prop="); ss_push_i(prop);
            ss_push_c((char)10);
        }
        return k;
    }
    return player;
}

extern "C" int32_t ss_scoff_feeder(uint8_t* rdram, gpr self, gpr hud) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    uint8_t state = MEM_BU(0x154, self);
    int32_t latched = (int32_t)ss_tb_get(14) - 1;
    int32_t on_pad = -1, on_pad_fed = -1, nearest = -1, k, msgs, m, request = 0;
    float best_d = 0.0f;
    union { uint32_t u; float f; } a, b;
    if (arr == 0 || n < 1) return -1;
    if (n > 4) n = 4;
    if (state == 0x12 && latched >= 0 && latched < n && MEM_BU(0x0, arr + (gpr)latched * 0x2F0) != 0 &&
            MEM_W(0x4, arr + (gpr)latched * 0x2F0) != 0) {
        return latched;
    }
    for (int i = 0; i < n; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        float dx, dz, d;
        if (MEM_BU(0x0, e) == 0 || pl == 0) continue;
        /* On the pad: locked to it, or in the feeding pose it put them in (0x6C, which unlocks
         * them; the feed request reaches Scoff ~11 ticks later, when nobody is locked). */
        if (MEM_H(0x10C, pl) == 0 && (MEM_BU(0x110, pl) != 0 || MEM_BU(0x154, pl) == 0x6C)) {
            if (on_pad < 0) on_pad = i;
            if (on_pad_fed < 0 && hud != 0) {
                gpr item = (gpr)(int32_t)MEM_W(0x0, hud + (gpr)i * 0x2D0);
                if (item != 0 && MEM_HU(0x0, item) > 0) on_pad_fed = i;
            }
        }
        a.u = (uint32_t)MEM_W(0x7C, pl); b.u = (uint32_t)MEM_W(0x7C, self); dx = a.f - b.f;
        a.u = (uint32_t)MEM_W(0x84, pl); b.u = (uint32_t)MEM_W(0x84, self); dz = a.f - b.f;
        d = dx * dx + dz * dz;
        if (nearest < 0 || d < best_d) { nearest = i; best_d = d; }
    }
    k = (on_pad_fed >= 0) ? on_pad_fed : (on_pad >= 0) ? on_pad : nearest;
    msgs = MEM_BU(0x0, (int32_t)0x807FBDC4);
    for (m = 0; m < msgs && m < 8; m++) {
        if (MEM_W(0x0, (int32_t)0x807FBDC8 + m * 4) == 3) request = 1;
    }
    if (request) {
        ss_tb_set(14, (uint32_t)(k + 1));
    } else if (state != 0x12) {
        ss_tb_set(14, 0);
    }
    return k;
}

/* --- Players cannot hurt each other in Adventure co-op (us.toml entry hook on
 * func_global_asm_80679DC4, 2026-12-14) ---
 *
 * Symptom: autotest coop_arrival_health failed in 2P on every run (3/3 on 2026-12-13, 3/3 on
 * 2026-12-14): one tick after both Kongs spawn on DK Isles, stacked at the same point by
 * splitscreen_share_arrival_point, player 1 enters control state 0x31 and health drops 4 -> 3.
 * 1P never loses health there.
 *
 * Traced with three throwaway probes (setAction entry, the two jal setAction call sites, the
 * collision queue 80679200), since N64Recomp does not set $ra on a jal:
 *   1. In player 2's tick (gCurrentActorPointer = Diddy, cs 12, object_timer 2), the hitbox
 *      dispatcher 8067A1DC finds player 1 in Diddy's overlap list (D_807FBB70.unk204/unk244,
 *      filled by 80675810 from the per-type hitbox table D_8074C604) with hit kind 5, and kind 5
 *      queues collision type 8 on player 1 with Diddy as the source (0x8067A488).
 *   2. In player 1's next tick, 806794EC takes type 8 (jump-table case 7, L_8067984C) to
 *      80679DC4(self, source, 0), which issues setAction(0x2E, Diddy, 0)
 *      (logged: act=46 fn=806ee7f4 src_type=3 src_p=1 site=2).
 *   3. 806EE7F4 runs the damage handler 806EEAF8(1): one segment, knockback, cs 0x31.
 * This is Kong Battle's Kong-vs-Kong combat. Single player never meets it because there is no
 * other Kong.
 *
 * Fix: in Adventure co-op 80679DC4 returns at once when both the victim and the source are
 * player actors (interactable bit 0, the bit 80675810 and 806CF42C use to find a PaaD). Every
 * collision that reaches it with a player source ends in a hurt action: the Hunky-Chunky
 * branch needs a source with interactable & 2, an enemy. Its three callers in 806794EC are
 * type 8 (kind 5), type 4 (kind 0xF, setAction 0x30), and the post-hitbox priority 9/10 path,
 * where the player hurts itself on unk1FC. Those are the same two kinds that vanilla's own filter
 * in 80675810 drops for an invulnerable player (paad->unkD4 != 0). Returning before the prologue
 * also skips D_807FBB85 = 1 (0x80679DEC), as though no hit happened. Enemy hits are untouched,
 * since their source has no bit 0, and Kong Battle keeps vanilla PvP because ss_adv_split is 0
 * there (CLAUDE.md rule 6). Not covered: a co-op player's orange grenade. Its explosion
 * (code_A2F10.c, ~line 286) calls setAction directly with the orange as the source, and it hurts
 * every player but the thrower.
 *
 * Each drop is logged as ev=pvp_drop (capped at 32 per session), so a log shows the fix firing.
 *
 * --- Deliberate attacks still land (friendly fire, 2026-12-19) ---
 *
 * Design decision (2026-12-18): friendly fire is allowed; what must not happen is damage nobody
 * chose. Dropping every Kong-vs-Kong hit was too broad. Autotest coop_friendly_fire 2P measured
 * it: player 2 faces player 1 at a 30-unit gap and taps B, and player 1 kept 4/4 health while
 * three pvp_drop records named the punch (src_cs=38 vic_cs=12 a2=0). The only drop while the two
 * stood together was body contact (src_cs=12 idle, vic_cs=13 walk, a2=0). The hit kind and arg2
 * are identical for both (kind 5, a2=0), so the source's control state is what tells them apart.
 *
 * The per-state flag word in D_80750B50 has no "attacking" bit (dumped from the ROM: 0x26..0x29
 * all read 0x0000, as do plenty of passive states), and PaaD->unkC8, which every attack start
 * sets to 0x32, is the shockwave charge timer (code_CEAE0.c:276), not an attack window. So this is
 * a whitelist of the states the attack inputs enter, each traced in the decomp:
 *   0x1C  Simian Slam (806D5008: slam sound 0x96, simian_slam level)
 *   0x24  Primate Punch (action 0x26 -> 806ECA74; Chunky's Z+B, code_E4090.c:1475)
 *   0x26  ground attack, first hit (B standing, code_E4090.c:1391)
 *   0x27  ground attack, second hit (806D5834 combo, Lanky's branch)
 *   0x28  ground attack, final hit (806D5834 / 806D59E4 combo)
 *   0x29  running attack (B at speed, code_E4090.c:1384; Krusha's B, :1375)
 *   0x2A  aerial attack (806EB5C8: per-Kong hop, animation 0x43)
 *   0x2B  rolling attack (code_E4090.c:1458, animation 0x45)
 *   0x2E  Chimpy Charge (Diddy's Z+B, code_E4090.c:1485)
 *   0x2F  Krusha's charge (Z+B, code_E4090.c:1365 / :1495)
 * Left out on purpose: the shockwave (0x2D), whose damage comes from its projectile actor, which
 * has no interactable bit 0 and so never reaches this filter, and Lanky's Orangstand (0x46),
 * which is movement. Projectiles (oranges, ammo) are never filtered here, for the same reason. */
static int ss_pvp_is_attack_state(uint8_t cs) {
    switch (cs) {
        case 0x1C: case 0x24: case 0x26: case 0x27: case 0x28:
        case 0x29: case 0x2A: case 0x2B: case 0x2E: case 0x2F:
            return 1;
        default:
            return 0;
    }
}

extern "C" int32_t ss_drop_player_hit(uint8_t* rdram, gpr victim, gpr source, gpr arg2) {
    static int32_t s_drops = 0;
    static int32_t s_allows = 0;
    if (victim == 0 || source == 0 || victim == source) return 0;
    if (!(MEM_HU(0x5C, victim) & 1) || !(MEM_HU(0x5C, source) & 1)) return 0;
    if (!ss_adv_split(rdram)) return 0;
    if (ss_pvp_is_attack_state(MEM_BU(0x154, source))) {
        if (s_allows < 32) {
            int32_t vp = ss_player_index_of(rdram, victim);
            s_allows++;
            ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
            ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
            if (vp >= 0) { ss_push_s(" p="); ss_push_i(vp); } else { ss_push_s(" p=*"); }
            ss_push_s(" ev=pvp_allow src="); ss_push_i(ss_player_index_of(rdram, source));
            ss_push_s(" n=");          ss_push_i(s_allows);
            ss_push_s(" src_cs=");     ss_push_i(MEM_BU(0x154, source));
            ss_push_s(" vic_cs=");     ss_push_i(MEM_BU(0x154, victim));
            ss_push_c((char)10);
        }
        return 0;
    }
    if (s_drops < 32) {
        int32_t vp = ss_player_index_of(rdram, victim);
        s_drops++;
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        if (vp >= 0) { ss_push_s(" p="); ss_push_i(vp); } else { ss_push_s(" p=*"); }
        ss_push_s(" ev=pvp_drop src="); ss_push_i(ss_player_index_of(rdram, source));
        ss_push_s(" n=");          ss_push_i(s_drops);
        /* What kind of contact it was (2026-12-19, autotest coop_friendly_fire): the source's
         * control state (Actor+0x154) and type (+0x58), the victim's state, and 80679DC4's third
         * argument. Body contact while idle and a deliberate punch must be told apart here. */
        ss_push_s(" src_cs=");     ss_push_i(MEM_BU(0x154, source));
        ss_push_s(" src_type=");   ss_push_i(MEM_W(0x58, source));
        ss_push_s(" vic_cs=");     ss_push_i(MEM_BU(0x154, victim));
        ss_push_s(" a2=");         ss_push_i((int32_t)(arg2 & 0xFF));
        ss_push_c((char)10);
    }
    return 1;
}

/* --- Heap exhaustion probe (us.toml hook on _malloc's NULL return, 0x80611120; 2026-12-19) ---
 *
 * Two 4P-only crashes are write faults deep in the draw: Frantic Factory on arrival (8065E634, the
 * geometry cache in code_61AA0.c, under 80655410 <- 80653B80, the per-view chunk walk) and Japes
 * cutscene 8 (80715E94, sprites). 1P plays the same routes cleanly (boss_lose_factory 1P passed
 * through map 26; boss_lose_caves 1P passed). _malloc (0x80610FE8) best-fits arena 0
 * (806111F8); on failure it evicts geometry (8061116C -> 8065EA44, which shrinks the cache budget
 * D_807F9064 by a quarter) and retries, and once nothing more can be evicted it returns NULL at
 * L_80611120. A write through that NULL is, in the recompiled engine, a write outside RDRAM: an
 * access violation like both crash logs show. Four views keep the union of four visible chunk sets
 * loaded, and the display list is sized n * 12000 Gfx twice over, so 4P has much less headroom.
 * This logs every NULL return with the request size ($s0) and arena 0's free list at that moment
 * (D_807F0990 = arena 0's free-list head; block +4 size, +8 next), so the hypothesis is decided by
 * a record rather than by inference. Capped at 32 records per session. */
extern "C" void ss_malloc_fail(uint8_t* rdram, gpr size) {
    static int32_t s_fails = 0;
    uint32_t total = 0, largest = 0;
    int32_t blocks = 0;
    gpr b = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807F0990);
    s_fails++;
    if (s_fails > 32) return;
    while (b != 0 && blocks < 4096) {
        uint32_t sz = (uint32_t)MEM_W(0x4, b);
        total += sz;
        if (sz > largest) largest = sz;
        blocks++;
        b = (gpr)(int32_t)MEM_W(0x8, b);
    }
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
    ss_push_s(" p=* ev=malloc_fail n="); ss_push_i(s_fails);
    ss_push_s(" size=");       ss_push_i((int32_t)size);
    ss_push_s(" free=");       ss_push_i((int32_t)total);
    ss_push_s(" largest=");    ss_push_i((int32_t)largest);
    ss_push_s(" blocks=");     ss_push_i(blocks);
    ss_push_s(" geo_budget="); ss_push_i(MEM_W(0x0, (int32_t)0x807F9064));
    ss_push_s(" dlcap=");      ss_push_i(MEM_W(0x0, (int32_t)0x8076A058));
    ss_push_c((char)10);
}

/* Full-screen dialogue vs per-view buffers (2026-12-19).
 *
 * Symptom: 4P only, at the moment a full-screen cutscene hands back to the split.
 * cs_sweep_japes 4P crashed twice in func_global_asm_80715E94+0xE81 (the sprite draw), writing
 * through a garbage pointer (rdx 0x15DEBDAF, then 0x10003666), within 10 ticks of cutscene 8
 * ending and before the split was restored. boss_lose_caves 4P hung twice at the same moment
 * (Troff 'n' Scoff arrival cutscene ends, `dialogfs on=0 restored=1` is the last record): the
 * game thread sat in osRecvMesg inside func_global_asm_80610268, waiting for graphics task 0x4D2
 * that never completed.
 *
 * Cause. Full-screen dialogue (patches_ui.c, ss_fs_*) sets D_80750AB4 = 1 around the viewport
 * loop so that only view 0 is drawn. But two allocators size per-view buffers by that byte:
 *   - sprite creation, func_global_asm_80714D08 (code_119370.c:335): unk0[i].unk0/unk4 =
 *     malloc(0x200) for i < AB4, then unk20 = AB4;
 *   - prop creation, func_global_asm_806368F0 (code_36880.c:1683): unk14/unk18 = malloc(AB4 << 6).
 * A sprite spawned DURING the viewport loop (sparkles, shadows: things the draw itself spawns)
 * therefore gets one view's buffers. The sprite update (80715270) resets the view counter unk21
 * to 0 each frame and the draw (80715E94, 0x80715FEC) uses unk0[unk21][frame] and increments it
 * per view. Once the split is back, views 2..4 read unk0[1..3], which were never allocated: the
 * draw fills that "buffer" (the crash) and emits gSPDisplayList to it (0x80716014, the hang:
 * the RSP walks garbage and the task never signals).
 *
 * Fix. The patch tells the host the true view count while it holds AB4 at 1
 * (recomp_ss_set_fs_views, 0 otherwise); us.toml hooks after each of the four AB4 loads in those
 * two allocators replace the loaded value with max(loaded, true count). The draw loop still sees
 * 1. Over-allocating is harmless: with one view drawn, unk21 only ever reaches 1. Outside
 * full-screen the count is 0 and every load passes through unchanged, so Kong Battle and single
 * player are untouched. A second hook in the sprite draw (ss_sprite_view_guard) skips any view a
 * sprite has no buffer for rather than writing through garbage, and logs it.
 *
 * Rejected: hooking the viewport loop's own bound (8062BF24, 0x8062BFBC/0x8062C160) and leaving
 * AB4 at N. Every other in-loop reader would then see N during full-screen: the (AB4 >= 2) flag
 * passed to 8062D620 (code_2F550.c:833), the AB4 == 1 paths in 80636FFC, 8062133C and
 * patches_matrix.c, and the per-view loops in 8063B4C0/8065C240/code_42630. Full-screen dialogue
 * as it stands was verified by the user, so changing what those see is a larger risk than the two
 * allocators. */
static uint8_t s_ss_fs_views = 0;
extern "C" void recomp_ss_set_fs_views(uint8_t* rdram, recomp_context* ctx) {
    s_ss_fs_views = (uint8_t)_arg<0, uint32_t>(rdram, ctx);
}

/* site: 0 sprite, 1 prop. Returns the count the allocator should use. */
extern "C" gpr ss_fs_alloc_views(uint8_t* rdram, int32_t site, gpr loaded) {
    static int32_t s_n = 0;
    if (s_ss_fs_views <= (uint8_t)loaded) {
        return loaded;
    }
    s_n++;
    if (s_n <= 32) {
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=* ev=fs_alloc n="); ss_push_i(s_n);
        ss_push_s(" site=");       ss_push_s(site == 0 ? "sprite" : "prop");
        ss_push_s(" ab4=");        ss_push_i((int32_t)loaded);
        ss_push_s(" views=");      ss_push_i((int32_t)s_ss_fs_views);
        ss_push_c((char)10);
    }
    return (gpr)s_ss_fs_views;
}

/* Sound player spin probe (2026-12-19).
 *
 * Symptom: boss_lose_caves 4P hung three runs out of three, about 20 ticks after the Crystal Caves
 * intro cutscene ends (map 72, t=1221 in the third). The all-threads hang record shows every
 * renderer thread idle and the game thread in osRecvMesg (80610268, waiting for graphics task
 * 0x4D2), while the AUDIO thread is running, not waiting: func_global_asm_80735DBC+0x334 (host),
 * which disassembles to the head of _n_handleEvent's do-while (L_80735DE4), called from the event
 * pump 80735CF4 under n_alAudioFrame. The runtime runs one N64 thread at a time, so an audio
 * thread that never yields starves the scheduler and the frame's "task done" never arrives.
 *
 * Two loops can spin there: the handler walking state->node.next until a state with flag 01 (a
 * circular chain never ends), and the pump looping while the next event's delta is 0. These
 * counters tell them apart. Past a bound no legitimate frame reaches (a chain cannot be longer
 * than the state pool; a pump call handles one frame's due events), they log the evidence once
 * and break out, so the run continues instead of hanging:
 *   ev=snd_spin kind=chain ...  the handler (state chain, alloc/free list heads and lengths)
 *   ev=snd_spin kind=pump  ...  the pump (event type, delta)
 * State layout (0x48 bytes): node.next +0, node.prev +4, sound +8, bytes +0x40..+0x44 hold the
 * state/flags (80736FB8 tests +0x43 & 4). Lists: alloc head D_807563C0, tail D_807563C4 (walked by
 * prev), free D_807563C8. */
static int32_t s_snd_chain_iter = 0;
static int32_t s_snd_pump_iter = 0;
static int32_t s_snd_chain_bails = 0;
static int32_t s_snd_pump_bails = 0;

static int32_t ss_snd_list_len(uint8_t* rdram, gpr head, int32_t link_off) {
    int32_t n = 0;
    while (head != 0 && n < 1000) {
        head = (gpr)(int32_t)MEM_W(link_off, head);
        n++;
    }
    return n;  /* 1000 = did not end: circular */
}

/* Each hook logs ev=snd_probe once when it first runs, so a quiet log proves no spin rather than an
 * unwired hook (CLAUDE.md rule 4). */
static void ss_snd_armed(uint8_t* rdram, const char* which) {
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" p=* ev=snd_probe armed="); ss_push_s(which);
    ss_push_c((char)10);
}

extern "C" void ss_snd_chain_enter(uint8_t* rdram) {
    static bool s_armed = false;
    if (!s_armed) { s_armed = true; ss_snd_armed(rdram, "chain"); }
    s_snd_chain_iter = 0;
}

/* At L_80735DE4's body, state just loaded. Returns 1 to leave the handler. */
extern "C" int32_t ss_snd_chain_step(uint8_t* rdram, gpr event, gpr state) {
    if (++s_snd_chain_iter <= 512) {
        return 0;
    }
    s_snd_chain_bails++;
    if (s_snd_chain_bails <= 4 || (s_snd_chain_bails % 1000) == 0) {
        gpr st = state;
        int32_t k;
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=* ev=snd_spin kind=chain n="); ss_push_i(s_snd_chain_bails);
        ss_push_s(" evt=");        ss_push_i(MEM_HU(0x0, event));
        ss_push_s(" playing=");    ss_push_i(MEM_H(0x0, (int32_t)0x807563D0));
        ss_push_s(" alloc_len=");  ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C0), 0));
        ss_push_s(" tail_len=");   ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C4), 4));
        ss_push_s(" free_len=");   ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C8), 0));
        ss_push_s(" chain=");
        for (k = 0; k < 8 && st != 0; k++) {
            ss_push_i((int32_t)(st & 0xFFFFFF));
            ss_push_c(':');
            ss_push_i(MEM_BU(0x42, st)); ss_push_c('/');
            ss_push_i(MEM_BU(0x43, st)); ss_push_c('/');
            ss_push_i(MEM_BU(0x44, st)); ss_push_c(',');
            st = (gpr)(int32_t)MEM_W(0x0, st);
        }
        ss_push_c((char)10);
    }
    return 1;
}

extern "C" void ss_snd_pump_enter(uint8_t* rdram) {
    static bool s_armed = false;
    if (!s_armed) { s_armed = true; ss_snd_armed(rdram, "pump"); }
    s_snd_pump_iter = 0;
}

/* The sound player's event items (2026-12-19). patches_heap.c registers a static patch buffer of
 * SS_SND_EVENTS items before it calls func_global_asm_80735AA0, and the us.toml hook at 0x80735B48
 * (the store of the event allocation's result) hands that buffer out instead of the heap block:
 * the audio heap has no room for 0x100 x 0x1C bytes, and the first build that asked for them
 * crashed at boot in alEvtqNew on the NULL alHeapDBAlloc returned. */
static gpr s_snd_events = 0;
static int32_t s_snd_events_n = 0;
extern "C" void recomp_ss_set_snd_events(uint8_t* rdram, recomp_context* ctx) {
    s_snd_events = (gpr)(int32_t)(uint32_t)ctx->r4;
    s_snd_events_n = (int32_t)ctx->r5;
}

extern "C" gpr ss_snd_events_buf(uint8_t* rdram, gpr heap_block, int32_t count) {
    if (s_snd_events == 0 || count <= 0 || count > s_snd_events_n) {
        return heap_block;
    }
    ss_push_s("[SS] t=0 m=0 np=0 p=* ev=snd_events count="); ss_push_i(count);
    ss_push_s(" heap_block=");  ss_push_i((int32_t)(heap_block & 0xFFFFFF));
    ss_push_s(" buf=");         ss_push_i((int32_t)(s_snd_events & 0xFFFFFF));
    ss_push_c((char)10);
    return s_snd_events;
}

/* Re-arm (2026-12-19, after the probe above caught it: kind=pump evt=65535 delta=0, i.e. the queue
 * ran EMPTY - alEvtqNextEvent's type -1 - after an overflow dropped the frame tick). At the pump's
 * loop head (L_80735D08), an event of type -1 is turned into the tick (0x20), which the pump's own
 * first branch re-posts with frameTime: the invariant libultra relies on (one tick always queued)
 * is restored and the player runs on. The queue itself is now 0x100 items (patches_heap.c), so
 * this should be rare; ev=snd_rearm says when it happens. */
extern "C" void ss_snd_rearm(uint8_t* rdram, gpr sndp) {
    static int32_t s_n = 0;
    if (MEM_H(0x28, sndp) != -1) {
        return;
    }
    MEM_H(0x28, sndp) = 0x20;
    s_n++;
    if (s_n <= 8 || (s_n % 1000) == 0) {
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=* ev=snd_rearm n="); ss_push_i(s_n);
        ss_push_s(" playing=");    ss_push_i(MEM_H(0x0, (int32_t)0x807563D0));
        ss_push_s(" alloc_len=");  ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C0), 0));
        ss_push_s(" free_len=");   ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C8), 0));
        ss_push_c((char)10);
    }
}

/* In 80735CF4 before it reloads the next delta (0x80735D78). Returns 1 to force the loop out. */
extern "C" int32_t ss_snd_pump_step(uint8_t* rdram, gpr sndp) {
    if (++s_snd_pump_iter <= 4096) {
        return 0;
    }
    s_snd_pump_bails++;
    if (s_snd_pump_bails <= 4 || (s_snd_pump_bails % 1000) == 0) {
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=* ev=snd_spin kind=pump n="); ss_push_i(s_snd_pump_bails);
        ss_push_s(" evt=");        ss_push_i(MEM_HU(0x28, sndp));
        ss_push_s(" state=");      ss_push_i((int32_t)((gpr)(int32_t)MEM_W(0x2C, sndp) & 0xFFFFFF));
        ss_push_s(" delta=");      ss_push_i(MEM_W(0x4C, sndp));
        ss_push_s(" playing=");    ss_push_i(MEM_H(0x0, (int32_t)0x807563D0));
        ss_push_s(" alloc_len=");  ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C0), 0));
        ss_push_s(" free_len=");   ss_push_i(ss_snd_list_len(rdram, (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807563C8), 0));
        ss_push_c((char)10);
    }
    return 1;
}

/* Co-op beetle races (2026-12-19). The user asked for races to run as 4P splitscreen.
 *
 * The beetle race init, func_race_8002E2C8 (race/code_7BD0.c:891), is already multiplayer-aware:
 * it spawns one racer tracker per player (unk28 = player index) and sizes the racer table by
 * cc_number_of_players. What it does NOT do with 2+ players is spawn the AI beetle
 * (`if (cc_number_of_players == 1)`, tested at 0x8002E328), and only adds the beetle's slot to the
 * racer count for one player (`if (numRacers == 1) numRacers++`, 0x8002E304). Without the beetle a
 * beetle race cannot end: its own actor, func_race_80024690 (race/code_0.c), drives the whole
 * result - the poses, the result cutscene, the banana flag, and the exit (805FF544) or Try Again
 * (806ACC00). So in co-op the beetle is spawned too, with N + 1 racers.
 *
 * The end rule, func_race_8002D524, sorts the racers each frame, counts every one that has
 * finished (tracker +0x45, or +0x34 == 2 with lap +0x37 past the lap count RaaD +0x24) and ends
 * the race once that count reaches racers - 1 (L_8002D6E8). (An earlier note said "on the same
 * frame"; the asm counts already-finished racers too.) 1P vanilla is therefore "the first to the
 * bottom ends it". With N + 1 racers the same rule would run until all but one had finished, so
 * in co-op the race ends at the FIRST finisher, which is the 1P rule generalised: the team wins if
 * a Kong is first and the team has the coins (the coin counter D_80750AC4 is already one shared
 * total; the decider func_race_80024634 reads the beetle's position unk36 != 0, the flag, and
 * that counter). Controller state 3 goes straight to 4 on both beetle maps (0x8002D8A8-0x8002D8C8),
 * so the no-AI soft-lock (state 6) never applies here; state 4 freezes every human racer by its
 * player index (0x8002D970-0x8002D9F8).
 *
 * Gated on a beetle race map with cc_number_of_players >= 2: vanilla single player is untouched,
 * and Kong Battle has no races. Logs ev=race_init once per race and ev=race_end when it forces the
 * end. */
static int ss_race_is_beetle(uint8_t* rdram) {
    int32_t m = MEM_W(0x0, (int32_t)0x8076A0A8);  /* current_map */
    return (m == 0x0E) || (m == 0x52);            /* MAP_AZTEC_BEETLE_RACE, MAP_CAVES_BEETLE_RACE */
}

/* At L_8002E310: $s4 = numRacers as vanilla computed it. */
extern "C" gpr ss_race_racers(uint8_t* rdram, gpr racers) {
    uint8_t np = MEM_BU(0x0, (int32_t)0x807FC928);
    if (np < 2 || !ss_race_is_beetle(rdram)) {
        return racers;
    }
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");         ss_push_i(np);
    ss_push_s(" p=* ev=race_init racers="); ss_push_i(np + 1);
    ss_push_s(" vanilla=");    ss_push_i((int32_t)racers);
    ss_push_s(" ai=1");
    ss_push_c((char)10);
    return (gpr)(np + 1);
}

/* At 0x8002E328: $t7 = cc_number_of_players, compared with 1 to decide whether to spawn the
 * beetle. Returns the value to compare: 1 in co-op on a beetle map, so the beetle is spawned. */
extern "C" gpr ss_race_ai_test(uint8_t* rdram, gpr np) {
    if ((uint8_t)np >= 2 && ss_race_is_beetle(rdram)) {
        return 1;
    }
    return np;
}

/* At L_8002D6E8: $s4 = racers finished, $v0 = racer count. Returns the finished count to use:
 * the racer count once anyone has finished, in co-op on a beetle map. */
extern "C" gpr ss_race_end(uint8_t* rdram, gpr finished, gpr racers) {
    uint8_t np = MEM_BU(0x0, (int32_t)0x807FC928);
    if (np < 2 || !ss_race_is_beetle(rdram) || (uint8_t)finished == 0
            || (int32_t)(uint8_t)finished >= (int32_t)racers - 1) {
        return finished;
    }
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");         ss_push_i(np);
    ss_push_s(" p=* ev=race_end finished="); ss_push_i((int32_t)(uint8_t)finished);
    ss_push_s(" racers=");     ss_push_i((int32_t)racers);
    ss_push_s(" coins=");      ss_push_i(MEM_H(0x0, (int32_t)0x80750AC4));
    ss_push_c((char)10);
    return racers;
}

/* Map-change request probe: us.toml hook at 0x805FF37C, the second instruction of
 * func_global_asm_805FF378 (the map-change request every exit goes through; $a0 map, $a1 exit
 * still live). Added 2026-12-19 for boss_lose_castle 4P: the team was sent to the Castle Lobby
 * (193, exit 1) during cutscene 30 with the loading-zone lockout 0x400 HELD (probe2 lockout=1
 * pending=1) and without the lockout-exempt lobby zone (loading-zone message 0xB, which logs
 * ev=lobby_exit) firing - so some caller outside the loading-zone controller asked for it. The
 * N64 $ra is useless here (a recompiled jal is a C call and never writes ctx->r31), so the line
 * carries the NATIVE frames (dk64_log_caller_stack, main.cpp), which the .map names, plus the
 * type (unk58) of the actor ticking when it was asked. 2+ players only, first 24 per session.
 * Log: ev=mapreq n map exit actor cut stack= DK64Recompiled.exe+0x... */
extern "C" void dk64_log_caller_stack(int max_frames);
extern "C" void ss_mapreq_probe(uint8_t* rdram, gpr map, gpr exit) {
    static int32_t s_n = 0;
    uint8_t np = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr actor;
    if (np < 2 || s_n >= 24) {
        return;
    }
    s_n++;
    actor = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FBB40);  /* gCurrentActorPointer */
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");         ss_push_i(np);
    ss_push_s(" p=* ev=mapreq n="); ss_push_i(s_n);
    ss_push_s(" map=");        ss_push_i((int32_t)(uint16_t)map);
    ss_push_s(" exit=");       ss_push_i((int32_t)exit);
    ss_push_s(" actor=");      ss_push_i(actor != 0 ? (int32_t)MEM_W(0x58, actor) : -1);
    ss_push_s(" cut=");        ss_push_i(MEM_BU(0x0, (int32_t)0x807444EC));
    ss_push_s(" stack=");
    dk64_log_caller_stack(10);
    ss_push_c((char)10);
}

/* Prop-script "leave the level" probe: us.toml hook at 0x8063FA5C in the prop-script interpreter
 * func_global_asm_8063FA48 (code_42630.c:997), before it loads the instruction. ev=mapreq showed
 * the 4P Castle -> Castle Lobby trip is execution 0x8D (code_42630.c:1392), which calls
 * func_global_asm_80600044 -> 805FF378(D_80744734[level], 1) with no lockout test. For 0x8D in 2+
 * players this logs the prop index, the conditions of the script block that is executing (found by
 * walking Prop_ScriptData->unkA0 for the block whose executions hold `instr`; block layout from
 * structs.h:1828, 0x50 bytes: count +0, conditions[5] +2, execution_count +0x2A, executions[4]
 * +0x2C, next +0x4C, 8-byte {s16 op; s16 args[3]}) and every player's position and control state.
 * First 8 per session. Log: ev=propexit prop cond=op:a0:a1:a2,... then pN=x,y,z,cs. */
extern "C" void ss_propexit_probe(uint8_t* rdram, gpr instr, gpr script, gpr prop) {
    static int32_t s_n = 0;
    uint8_t np = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr block, arr;
    int32_t guard = 0;
    if (np < 2 || s_n >= 8 || (MEM_HU(0x0, instr) & 0x7FFF) != 0x8D) {
        return;
    }
    s_n++;
    ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");         ss_push_i(np);
    ss_push_s(" p=* ev=propexit n="); ss_push_i(s_n);
    ss_push_s(" prop=");       ss_push_i((int32_t)(int16_t)prop);
    ss_push_s(" cut=");        ss_push_i(MEM_BU(0x0, (int32_t)0x807444EC));
    ss_push_s(" cond=");
    block = (gpr)(int32_t)MEM_W(0xA0, script);
    while (block != 0 && guard++ < 64) {
        uint8_t ec = MEM_BU(0x2A, block);
        int32_t lo = (int32_t)block + 0x2C, hi = lo + 8 * (ec > 4 ? 4 : ec);
        if ((int32_t)instr >= lo && (int32_t)instr < hi) {
            uint8_t cc = MEM_BU(0x0, block);
            for (uint8_t i = 0; i < cc && i < 5; i++) {
                gpr c = block + 2 + 8 * i;
                if (i) ss_push_c(',');
                ss_push_i(MEM_HU(0x0, c)); ss_push_c(':');
                ss_push_i(MEM_H(0x2, c));  ss_push_c(':');
                ss_push_i(MEM_H(0x4, c));  ss_push_c(':');
                ss_push_i(MEM_H(0x6, c));
            }
            break;
        }
        block = (gpr)(int32_t)MEM_W(0x4C, block);
    }
    arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);  /* character_change_array */
    for (uint8_t i = 0; i < np && i < 4 && arr != 0; i++) {
        gpr pl = (gpr)(int32_t)MEM_W(0x4, arr + 0x2F0 * i);
        union { uint32_t u; float f; } x, y, z;
        if (pl == 0) continue;
        x.u = (uint32_t)MEM_W(0x7C, pl); y.u = (uint32_t)MEM_W(0x80, pl); z.u = (uint32_t)MEM_W(0x84, pl);
        ss_push_s(" p"); ss_push_i(i); ss_push_c('=');
        ss_push_i((int32_t)x.f); ss_push_c(','); ss_push_i((int32_t)y.f); ss_push_c(',');
        ss_push_i((int32_t)z.f); ss_push_c(','); ss_push_i(MEM_BU(0x154, pl));
    }
    ss_push_c((char)10);
    /* The whole script, once: one line per block, conditions then executions. */
    if (s_n == 1) {
        int32_t bi = 0;
        block = (gpr)(int32_t)MEM_W(0xA0, script);
        guard = 0;
        while (block != 0 && guard++ < 64) {
            uint8_t cc = MEM_BU(0x0, block), ec = MEM_BU(0x2A, block);
            ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
            ss_push_s(" np=");         ss_push_i(np);
            ss_push_s(" p=* ev=propscript prop="); ss_push_i((int32_t)(int16_t)prop);
            ss_push_s(" block=");      ss_push_i(bi++);
            ss_push_s(" if=");
            for (uint8_t i = 0; i < cc && i < 5; i++) {
                gpr c = block + 2 + 8 * i;
                if (i) ss_push_c(',');
                ss_push_i(MEM_HU(0x0, c)); ss_push_c(':'); ss_push_i(MEM_H(0x2, c)); ss_push_c(':');
                ss_push_i(MEM_H(0x4, c));  ss_push_c(':'); ss_push_i(MEM_H(0x6, c));
            }
            ss_push_s(" do=");
            for (uint8_t i = 0; i < ec && i < 4; i++) {
                gpr c = block + 0x2C + 8 * i;
                if (i) ss_push_c(',');
                ss_push_i(MEM_HU(0x0, c)); ss_push_c(':'); ss_push_i(MEM_H(0x2, c)); ss_push_c(':');
                ss_push_i(MEM_H(0x4, c));  ss_push_c(':'); ss_push_i(MEM_H(0x6, c));
            }
            ss_push_c((char)10);
            block = (gpr)(int32_t)MEM_W(0x4C, block);
        }
    }
}

/* The AI beetle's bump (func_race_80024690, race/code_0.c: `if (aaD && a178->unk34 < 3 &&
 * D_807FBD70 == 4) setAction(0x33, beetle, 0)`) knocks back player 0 whoever it touched. In co-op
 * the player it collided with is D_807FBD6C (the colliding actor, as code_BA790.c:76 reads it);
 * this returns that player's index for the call at 0x800248FC, or the vanilla 0 if it is not a
 * player. ev=race_bump logs the first remaps. */
extern "C" gpr ss_race_bump_player(uint8_t* rdram, gpr player) {
    static int32_t s_n = 0;
    uint8_t np = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr hit, arr;
    uint8_t i;
    if (np < 2 || !ss_race_is_beetle(rdram)) {
        return player;
    }
    hit = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FBD6C);
    arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);  /* character_change_array */
    if (hit == 0 || arr == 0) {
        return player;
    }
    for (i = 0; i < np && i < 4; i++) {
        if ((gpr)(int32_t)MEM_W(0x4, arr + (gpr)i * 0x2F0) == hit) {
            if (++s_n <= 16) {
                ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
                ss_push_s(" np=");         ss_push_i(np);
                ss_push_s(" p=");          ss_push_i(i);
                ss_push_s(" ev=race_bump n="); ss_push_i(s_n);
                ss_push_c((char)10);
            }
            return (gpr)i;
        }
    }
    return player;
}

/* --- Co-op minecart rides (2026-12-20) -------------------------------------------------------
 *
 * The Jungle Japes ride (map 6) already spawns one cart PER PLAYER: the per-player spawn hook
 * func_global_asm_806C8984 calls func_global_asm_806C7B50(ACTOR_MINECART, 0, gCurrentPlayer) for every
 * player of the map load (code_CC800.c:387). But the 0 is the cart's rider INDEX (aaD->unk8,
 * code_CC800.c:66), which the cart's boarding passes to setAction(0x45, cart, unk8)
 * (minecart/code_0.c, func_minecart_8002430C case 0) - so every cart put player 1 in it. And the
 * ride itself, func_minecart_80024890 -> 8002430C / 800253C0 / 80024768, reads player 1 throughout:
 * character_change_array->playerPointer->PaaD for the camera it attaches (0x80024314), the junction
 * choice from extra_player_info_pointer->unk1FC applied only if gPlayerPointer is the rider
 * (0x80025C78, 0x80025CCC), the headlight from extra_player_info_pointer->unk1F0 (0x8002476C).
 *
 * ss_minecart_begin/end bracket each cart's tick (us.toml hooks at 0x80024898 and 0x80024904, its
 * single exit). Begin first fixes the rider index: aaD->unk4, the player the cart was spawned at,
 * is right for every cart, so the index is looked up from it and written to aaD->unk8 (ev=cart_rider)
 * before the cart's case 0 boards it. Not at the spawn: a hook on the unk8 store (0x806C7B98) found
 * character_change_array[i].playerPointer still NULL for the player being spawned (2P probe,
 * 2026-12-20: pp0=0 on player 1's call, pp1=0 on player 2's), and with both carts boarding index 0
 * player 2 was never put in a cart - its vehicle stayed NULL and func_minecart_80027E04 crashed
 * reading vehicle->unkB8. Then the tick runs under ss_as_player1_begin(rider, 1|4|32):
 * gPlayerPointer and the player context become the rider's - flag 32 because the cart ticks in
 * ACTOR context, where the player context is whoever ticked last. NOT flag 16 (character_change_array
 * rebased to the rider): the cart boards with setAction(0x45, cart, unk8), which indexes the array,
 * so under the rebase index 1 landed on player 3's record and player 2 still never boarded (2P,
 * 2026-12-20, cart_rider p=1 but rider_cs 30). The one character_change_array[0] read that matters,
 * the PaaD whose camera the ride attaches (0x80024338 `lw $t7, 0x4($t6)` -> 0x80024348), is
 * redirected to the cart's own player instead (ss_minecart_paad_player, hook at 0x8002433C). Japes
 * only for now: Fungi's and Castle's carts are setup-placed, one per map. */
#define SS_MAP_JAPES_MINECART 6
extern "C" void ss_as_player1_begin(uint8_t* rdram, int32_t p, uint32_t flags);
extern "C" void ss_as_player1_end(uint8_t* rdram);

extern "C" void ss_minecart_begin(uint8_t* rdram) {
    gpr actor = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FBB40);  /* gCurrentActorPointer: the cart */
    int32_t rider = -1;
    if (actor != 0 && MEM_W(0x0, (int32_t)0x8076A0A8) == SS_MAP_JAPES_MINECART) {
        gpr aad = (gpr)(int32_t)MEM_W(0x174, actor);
        static int32_t s_n = 0;
        if (aad != 0 && ss_adv_split(rdram)) {
            gpr pl0 = (gpr)(int32_t)MEM_W(0x4, aad);
            gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
            int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
            for (int32_t i = 0; i < n && i < 4 && arr != 0 && pl0 != 0; i++) {
                if ((gpr)(int32_t)MEM_W(0x4, arr + (gpr)i * 0x2F0) == pl0) {
                    if (MEM_BU(0x8, aad) != (uint8_t)i) {
                        MEM_B(0x8, aad) = (int8_t)i;
                        ss_push_s("[SS] t=0 m=");  ss_push_i(SS_MAP_JAPES_MINECART);
                        ss_push_s(" np=");         ss_push_i(n);
                        ss_push_s(" p=");          ss_push_i(i);
                        ss_push_s(" ev=cart_rider cart_cs="); ss_push_i(MEM_BU(0x154, actor));
                        ss_push_c((char)10);
                    }
                    break;
                }
            }
        }
        if (aad != 0) {
            rider = MEM_BU(0x8, aad);
            /* Probe: the first ticks of the ride, every cart - its rider, state, and where the
             * rider stands relative to it (boarding needs < 20 units, minecart/code_0.c case 0). */
            if (s_n < 24 && MEM_BU(0x0, (int32_t)0x807FC928) >= 2) {
                gpr pl = (gpr)(int32_t)MEM_W(0x4, aad);
                union { uint32_t u; float f; } ax, az, px, pz;
                s_n++;
                ax.u = (uint32_t)MEM_W(0x7C, actor); az.u = (uint32_t)MEM_W(0x84, actor);
                px.u = pl ? (uint32_t)MEM_W(0x7C, pl) : 0; pz.u = pl ? (uint32_t)MEM_W(0x84, pl) : 0;
                ss_push_s("[SS] t=0 m=");  ss_push_i(SS_MAP_JAPES_MINECART);
                ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
                ss_push_s(" p=");          ss_push_i(rider);
                ss_push_s(" ev=cart_tick n="); ss_push_i(s_n);
                ss_push_s(" cart=");       ss_push_i((int32_t)actor);
                ss_push_s(" cs=");         ss_push_i(MEM_BU(0x154, actor));
                ss_push_s(" unk4=");       ss_push_i((int32_t)pl);
                ss_push_s(" cart_xz=");    ss_push_i((int32_t)ax.f); ss_push_c(','); ss_push_i((int32_t)az.f);
                ss_push_s(" rider_xz=");   ss_push_i((int32_t)px.f); ss_push_c(','); ss_push_i((int32_t)pz.f);
                ss_push_s(" rider_cs=");   ss_push_i(pl ? MEM_BU(0x154, pl) : -1);
                ss_push_c((char)10);
            }
        }
    }
    ss_as_player1_begin(rdram, rider, 1u | 4u | 32u);
}

/* func_minecart_8002430C at 0x8002433C: $t7 holds character_change_array[0].playerPointer, whose
 * PaaD (0x174) the ride takes for its camera. In Adventure co-op on the Japes ride it becomes the
 * cart's own player, aaD->unk4. */
extern "C" gpr ss_minecart_paad_player(uint8_t* rdram, gpr vanilla) {
    gpr actor, aad, pl;
    if (!ss_adv_split(rdram) || MEM_W(0x0, (int32_t)0x8076A0A8) != SS_MAP_JAPES_MINECART) {
        return vanilla;
    }
    actor = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FBB40);
    aad = actor != 0 ? (gpr)(int32_t)MEM_W(0x174, actor) : 0;
    pl = aad != 0 ? (gpr)(int32_t)MEM_W(0x4, aad) : 0;
    return pl != 0 ? pl : vanilla;
}

/* The end of the ride is everyone's. Squawks at the end of the track (func_global_asm_806C4414,
 * done/code_C8C10.c:99, the END branch) stops character_change_array[0]'s cart (vehicle->unk168 = 0)
 * and poses player index 0 (setAction(0x46, NULL, 0)), then judges the team's coins. In co-op the
 * other carts rode on: 2P, 2026-12-20, player 1's cart halted at x=3647 while player 2's carried on
 * into the loading zone past the end (8068AD7C message 5 -> 805FF628, Japes exit 14) and took the
 * team out before Squawks could judge. us.toml hook at 0x806C455C, right after that setAction
 * returns and only on the END branch: every other player's cart is stopped and posed the same way.
 * Player 1's cart is still stopped by the vanilla store at 0x806C45F0. Log: ev=cart_end. */
extern "C" void ss_minecart_end_all(uint8_t* rdram) {
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    if (!ss_adv_split(rdram) || arr == 0) {
        return;
    }
    for (int32_t i = 1; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        gpr paad = pl != 0 ? (gpr)(int32_t)MEM_W(0x174, pl) : 0;
        gpr veh = paad != 0 ? (gpr)(int32_t)MEM_W(0x88, paad) : 0;
        int32_t posed;
        if (MEM_BU(0x0, e) == 0 || pl == 0) {
            continue;
        }
        if (veh != 0) {
            MEM_H(0x168, veh) = 0;
        }
        posed = ss_set_action_null(rdram, e, 0x46);
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(n);
        ss_push_s(" p=");          ss_push_i(i);
        ss_push_s(" ev=cart_end stopped="); ss_push_i(veh != 0);
        ss_push_s(" posed=");      ss_push_i(posed);
        ss_push_s(" coins=");      ss_push_i(MEM_H(0x0, (int32_t)0x80750AC4));
        ss_push_c((char)10);
    }
}

extern "C" void ss_minecart_end(uint8_t* rdram) {
    ss_as_player1_end(rdram);
}

/* Sprite draw (80715E94) at 0x80715FE8: returns 1 when this view has no buffer (unk21 >= unk20),
 * in which case the hook takes the function's own early-out (b L_80716EE0, v0 = dl). */
extern "C" int32_t ss_sprite_view_guard(uint8_t* rdram, gpr sprite) {
    static int32_t s_n = 0;
    uint8_t views = MEM_BU(0x20, sprite);
    uint8_t idx = MEM_BU(0x21, sprite);
    if (idx < views) {
        return 0;
    }
    s_n++;
    if (s_n <= 32) {
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=* ev=sprite_view_skip n="); ss_push_i(s_n);
        ss_push_s(" idx=");        ss_push_i(idx);
        ss_push_s(" views=");      ss_push_i(views);
        ss_push_s(" ab4=");        ss_push_i(MEM_BU(0x0, (int32_t)0x80750AB4));
        ss_push_c((char)10);
    }
    return 1;
}

/* Scratch slots for the Tag Barrel player-context switch (us.toml hooks on
 * func_global_asm_806836D0): the entry hook saves the previous current player and every
 * player's unk2C1 here, the exit hook restores them. Two hooks in one recompiled function
 * cannot share C locals, hence this. Game thread only; slot 0 = switch active.
 * Slots 0-5: Tag Barrel (806836D0). Slots 8-11: Troff 'n' Scoff hippo (806BE09C, 2026-11-01).
 * Slots 12-13: hippo probe. Slots 16-18: hurt-impact handler 80676D00 (2026-11-25).
 * Batch 2 (2026-11-27): 19-31 small items, 32-35 cutscene input, 36-43 barrels, 44-51 pads and
 * pickups, 52-59 NPCs and puzzles, 60-63 respawn voids. Slot 54: Mad Jack's latched co-op target
 * (func_boss_80033AF0 hook, 2026-12-09). */
static uint32_t s_ss_tb[64];
extern "C" void ss_tb_set(int32_t slot, uint32_t value) {
    if (slot >= 0 && slot < 64) s_ss_tb[slot] = value;
}
extern "C" uint32_t ss_tb_get(int32_t slot) {
    return (slot >= 0 && slot < 64) ? s_ss_tb[slot] : 0;
}

/* Tag Barrel 6th (Krusha) slot, Adventure co-op (2026-11-27).
 *
 * Vanilla keeps the five slot actors in YaaD->unk8[0..4] (+0x08..+0x18) and the spotlight in
 * YaaD->unk1C (+0x1C) (code_80150.c Struct80682E38_arg0). Every consumer indexes the slots as
 * YaaD + 8 + 4*unk6 (806836D0 0x80683734/0x80683774/0x80683814, 80683A80 via the overlay
 * 80683AD8, 80682AB4 0x80682C00), so slot 5 IS +0x1C. Krusha's slot actor is therefore stored
 * there and the spotlight it displaces is held here instead, keyed by the barrel's YaaD address.
 * The spotlight's only other use is its deletion in 806836D0 (0x80683958, lw $a0,0x1C($s1)), which
 * now deletes Krusha's slot; the hook at 0x80683960 deletes the spotlight from here.
 * An entry existing for a YaaD == "this barrel has 6 slots": 80682E38 puts (6-slot co-op) or takes
 * (otherwise) on every entry, so a stale key from an earlier barrel at the same address is
 * always overwritten before 80682AB4 / 806836D0 look. Game thread only. 8 entries: at most one
 * barrel per player is in selection at a time.
 *
 * Eviction is least-recently-PUT (review 2026-11-28, tagbarrel-registry-stale-evicts-live). The only
 * take in co-op is on the accept path, so a selection that ends some other way - a map change or
 * reload, e.g. a partner's loading zone - leaves its entry behind. The first version evicted
 * round-robin when all 8 were used, which could drop a LIVE barrel's entry: that barrel then laid
 * out 5 slots, Krusha became unreachable, and the relocated spotlight was never deleted. Only a
 * map load can strand an entry, so every stale entry was put before the current load and every
 * live one after it. Evicting the oldest put therefore never evicts a live barrel while a stale
 * entry exists, and 8 > 4 live + 1 new, so one always does. */
static uint32_t s_ss_tbspot_key[8];
static uint32_t s_ss_tbspot_val[8];
static uint32_t s_ss_tbspot_seq[8];
static uint32_t s_ss_tbspot_clock;
extern "C" void ss_tbspot_put(uint32_t key, uint32_t spot) {
    int i, slot = -1, oldest = 0;
    s_ss_tbspot_clock++;
    for (i = 0; i < 8; i++) {
        if (s_ss_tbspot_key[i] == key) {
            s_ss_tbspot_val[i] = spot;
            s_ss_tbspot_seq[i] = s_ss_tbspot_clock;
            return;
        }
        if (slot < 0 && s_ss_tbspot_key[i] == 0) slot = i;
        if (s_ss_tbspot_seq[i] < s_ss_tbspot_seq[oldest]) oldest = i;
    }
    if (slot < 0) slot = oldest;
    s_ss_tbspot_key[slot] = key;
    s_ss_tbspot_val[slot] = spot;
    s_ss_tbspot_seq[slot] = s_ss_tbspot_clock;
}
extern "C" uint32_t ss_tbspot_get(uint32_t key) {
    int i;
    if (key == 0) return 0;
    for (i = 0; i < 8; i++) {
        if (s_ss_tbspot_key[i] == key) return s_ss_tbspot_val[i];
    }
    return 0;
}
extern "C" uint32_t ss_tbspot_take(uint32_t key) {
    int i;
    if (key == 0) return 0;
    for (i = 0; i < 8; i++) {
        if (s_ss_tbspot_key[i] == key) {
            uint32_t v = s_ss_tbspot_val[i];
            s_ss_tbspot_key[i] = 0;
            s_ss_tbspot_val[i] = 0;
            return v;
        }
    }
    return 0;
}

/* Krusha is Chunky's double (2026-11-27): never in play together with a Chunky, and a single
 * Krusha (two Krushas would share Chunky's progress AND colour slot - splitscreen_assign_kong_colours
 * skips kong >= 5). Consumed by the Tag Barrel spawn hook (80682E38 before 0x80682F48).
 * "Unlocked" = GLOBALFLAG_KRUSHA_MENU (0x21, FLAG_TYPE_GLOBAL; set by code_135D30.c:299 at 15
 * fairies), published by the mod once per frame through recomp_ss_set_krusha_unlocked, because a
 * hook cannot call isFlagSet mid-function without saving the register context.
 * occ = the barrel's occupant Actor (YaaD->unk0); the occupant is excluded, since it leaves its
 * current character when it picks the slot. current_character_index (0x8074E77C) is used raw:
 * 6/7 (Rambi/Enguarde) only ever wrap DK/Lanky, so they are never Chunky or Krusha. */
static int32_t s_ss_krusha_unlocked;
extern "C" void recomp_ss_set_krusha_unlocked(uint8_t* rdram, recomp_context* ctx) {
    s_ss_krusha_unlocked = (_arg<0, int32_t>(rdram, ctx) != 0) ? 1 : 0;
}
static int ss_other_player_is_kong(uint8_t* rdram, uint32_t occ, int ka, int kb) {
    uint8_t n = MEM_BU(0x0, (int32_t)0x807FC928);              /* cc_number_of_players */
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);   /* character_change_array */
    int i;
    if (arr == 0) return 0;
    for (i = 0; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        uint8_t k;
        if (MEM_BU(0x0, e) == 0) continue;                       /* does_player_exist */
        if ((uint32_t)MEM_W(0x4, e) == occ) continue;            /* playerPointer == occupant */
        k = MEM_BU(0x0, (int32_t)(0x8074E77C + i));             /* current_character_index[i] */
        if (k == ka || k == kb) return 1;
    }
    return 0;
}
/* Krusha's slot (index 5) is selectable iff the occupant already is Krusha, or Krusha is unlocked
 * and nobody else is Chunky (4) or Krusha (5). Consumed at spawn (80682E38 0x80682F48) and on every
 * selection tick (806836D0 0x80683750), so a conflict created after the barrel opened - another
 * player accepting Chunky or Krusha in a second barrel - locks the slot from the next tick. */
extern "C" int32_t ss_krusha_slot_open(uint8_t* rdram, uint32_t occ) {
    if (occ != 0 && MEM_H(0x5A, (gpr)(int32_t)occ) == 7) return 1;   /* ACTOR_KRUSHA */
    if (!s_ss_krusha_unlocked) return 0;
    return ss_other_player_is_kong(rdram, occ, 4, 5) ? 0 : 1;
}
/* Chunky's slot (index 4) additionally locks while someone else is Krusha.
 *
 * An occupant who already is Chunky always keeps Chunky's slot open (review 2026-11-28,
 * tagbarrel-own-slot-locked-softlock, confirmed). The barrel opens with the cursor on the occupant's
 * own slot (806833DC), and vanilla guarantees that slot is open by setFlag-ing its unlock flag first
 * (0x80683638). If it spawned LOCKED, the selection tick saw a non-selectable cursor slot, skipped
 * the stick read (0x806837A0) and stepped by the stored direction unk20 - which is 0 on a barrel
 * that has never turned (zero-filled at spawn; only the stick path at 0x806837B8/BC writes it). The
 * cursor never moved, accept needs a selectable slot, and the 9001-frame timeout takes the same
 * path: the player was stuck in the barrel for good. Mirrors ss_krusha_slot_open's own-slot early
 * return. */
extern "C" int32_t ss_chunky_slot_open(uint8_t* rdram, uint32_t occ) {
    if (occ != 0 && MEM_H(0x5A, (gpr)(int32_t)occ) == 6) return 1;   /* ACTOR_CHUNKY: own slot */
    return ss_other_player_is_kong(rdram, occ, 5, 5) ? 0 : 1;
}

/* Is this frame Adventure splitscreen: 2+ players, Adventure mode, not a Kong Battle arena?
 *
 * The us.toml hooks that put single-player rules back in Adventure co-op (2026-11-25) all gate
 * on this. To get 2-4 players the mod forces cc_number_of_players >= 2 and ORs the Kong Battle
 * arena bit 0x04000000 into D_global_asm_807FBB64, and vanilla reads both as "this is a versus
 * match": no post-hit invulnerability, battle camera, homing onto opponents, battle ammo caps,
 * moves granted before they are learnt, silent ammo pickups, and so on. Each hook makes one such
 * site see the single-player value; Kong Battle keeps the vanilla multiplayer rules, because it
 * is the working baseline.
 *
 * This mirrors ss_adventure_splitscreen() in patches/patches_ui.c field for field. A hook cannot
 * call that one without saving and restoring the whole register context around it:
 *   cc_number_of_players >= 2                   0x807FC928 (u8)
 *   game_mode or game_mode_copy == ADVENTURE (6) 0x80755318 / 0x80755314 (u8)
 *   character_change_array != NULL              0x807FC924
 *   current_map not a Kong Battle arena         0x8076A0A8: 107, 109, 190, 192 (enums.h) */
extern "C" int32_t ss_adv_split(uint8_t* rdram) {
    if (MEM_BU(0x0, (int32_t)0x807FC928) < 2) {
        return 0;
    }
    if (MEM_BU(0x0, (int32_t)0x80755318) != 6 && MEM_BU(0x0, (int32_t)0x80755314) != 6) {
        return 0;
    }
    if (MEM_W(0x0, (int32_t)0x807FC924) == 0) {
        return 0;
    }
    switch (MEM_W(0x0, (int32_t)0x8076A0A8)) {
        case 107: case 109: case 190: case 192:
            return 0;
        default:
            return 1;
    }
}

/* Climbs stall when another player jumps (us.toml hook in func_global_asm_8072F120 at
 * 0x8072F188, 2026-12-20). Returns 1 to skip player `i` in that function's loop.
 *
 * User: "climbing trees sometimes stalls partway through climbing". 8072F120 (code_133A90.c:127)
 * runs 8072F230 - "is this player at a tree or vine? then grab it" - for EVERY player, but it is
 * called from inside ONE player's tick (code_CEAE0.c:418), gated on THAT player: its state has
 * flag 0x80 (u16 at +4 of the state table D_80750B50, read from the ROM: the airborne states 23,
 * 25-32, 34, 42, 62, 81, 88, 90, 142) and its unk100 is 0. The tree-climb handler 806DD24C
 * re-arms unk100 every frame, which is what stops single player re-grabbing the tree it is on.
 * In co-op the other player's jump runs the check for the climber too, ignoring that guard:
 * setAction(0xB) -> 806ECC48 (action_initiation_function_list[0xB], from the ROM) puts the
 * climber back to cs 0x59 progress 0, the grab animation, with the stick ignored. Measured in the
 * user's session: DK Isles t=3835-3870, 35 ticks stuck at y=643 while player 2 was in cs 62; and
 * by coop_tree_climb before this hook: a re-grab on each of player 2's two jumps, 14 units
 * climbed in 70 ticks against ~1.5 a tick undisturbed.
 *
 * Fix: in Adventure co-op only the player whose tick this is (cc_player_index 0x807FC929, set by
 * 8067B100 at that player's pre-update) is checked - which is exactly single player's behaviour,
 * per player. Kong Battle keeps the vanilla loop (the working baseline; ss_adv_split).
 * Log: ev=climbskip, at most once a second per player, when the player skipped is on a climbable
 * (cs 0x59 tree, 0x57 vine) - the case the vanilla loop would have re-grabbed. */
extern "C" int32_t ss_climb_skip_other(uint8_t* rdram, gpr i) {
    static int32_t s_last_log[4] = { -1000, -1000, -1000, -1000 };
    int32_t p = (int32_t)(i & 0xFF);
    int32_t cur = MEM_BU(0x0, (int32_t)0x807FC929);
    if (p == cur || !ss_adv_split(rdram)) {
        return 0;
    }
    if (p < 4) {
        gpr e = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924) + (gpr)p * 0x2F0;
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        int32_t now = MEM_W(0x0, (int32_t)0x8076A064);
        if (((uint32_t)pl - 0x80000000u) < 0x00800000u) {
            int32_t cs = MEM_BU(0x154, pl);
            if ((cs == 0x59 || cs == 0x57) && (now - s_last_log[p] >= 60 || now < s_last_log[p])) {
                s_last_log[p] = now;
                ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
                ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
                ss_push_s(" p=");          ss_push_i(p);
                ss_push_s(" ev=climbskip by="); ss_push_i(cur);
                ss_push_s(" cs=");         ss_push_i(cs);
                ss_push_s(" csp=");        ss_push_i(MEM_BU(0x155, pl));
                ss_push_c((char)10);
            }
        }
    }
    return 1;
}

/* Bananaport pads armed for each other (us.toml entry hook on func_global_asm_8063EA14, the
 * prop-script condition evaluator, 2026-12-18). Returns 1 to force condition 0x01(1,0,*) TRUE.
 *
 * The pad scripts, dumped whole on DK Isles (map 34, all ten pads 15-24 identical apart from
 * their ids, flags and partner slot; state = Prop_ScriptData unk48[0] at +0x48):
 *   blk1  state 0                                    -> state 1
 *   blk2  state 1, 0x0D(2) a player locked here, flag(own) clear -> set flag(own)  (activate)
 *   blk3  0x0D(2), state 1, flag(own), flag(partner), 0x38
 *                                                    -> 0x05(partner slot, 20, 0): partner's
 *                                                       state := 20, written DIRECTLY into its
 *                                                       unk48 (func_global_asm_806418E8), and
 *                                                       0x54(partner slot, 1)
 *   blk6  state 20                                   -> 0x49(5): warp message to "player 1"
 *                                                       (re-addressed by the 0x80641578 hook),
 *                                                       next_state := 0
 * So a player standing on pad A re-arms partner B with 20 every frame, and B mails that player
 * the warp, which the Z press takes (func_global_asm_806E4D84 -> 806E56EC case 5).
 *
 * The deadlock (coop_bananaport_stacked, 2P, 2026-12-18): P1 arrived on pad 19 and stayed; P2
 * stood on its partner 21 and pressed Z, and crouched. 21 ticks before 19, so 21 started every
 * run in state 20 (written by 19 the frame before), ran blk6, dropped to 0 - and 19 wrote 20
 * again. 21 never reached state 1, so its blk3 never armed 19 for P2: measured ev=bpstate
 * prop=21 s=20 at every poll while P1 stood on 19, and no prop=19 emission ever.
 *
 * Fix: in Adventure co-op, a pad that is armed (20) still counts as idle (1) for the block
 * that arms its partner, so both pads of a pair can be armed at once, each for the player
 * standing on the other. Identified by its execution, not its condition: the block must write
 * 20 into another object's state[0] with 0x05, so no other script's state-1 test is touched.
 * The rest of blk3's conditions (a player locked here, both flags, 0x38) still apply, so a pad
 * nobody stands on arms nothing; with one player the pair behaves exactly as before. */
extern "C" int32_t ss_bp_arm_override(uint8_t* rdram, gpr ins, gpr scr, gpr blk) {
    static int32_t log_map = -1;
    static int n_logged = 0;
    int ne, e, found = 0;
    if (MEM_H(0x2, ins) != 1 || MEM_H(0x4, ins) != 0) return 0;      /* "my state[0] == 1" */
    if (scr == 0 || blk == 0) return 0;
    if (MEM_BU(0x48, scr) != 20) return 0;                          /* armed by its partner */
    if (!ss_adv_split(rdram)) return 0;
    ne = MEM_BU(0x2A, blk);
    for (e = 0; e < ne && e < 4; e++) {
        gpr x = blk + 0x2C + (gpr)e * 8;
        if (MEM_HU(0x0, x) == 0x05 && MEM_H(0x4, x) == 20 && MEM_H(0x6, x) == 0) { found = 1; break; }
    }
    if (!found) return 0;
    {
        int32_t map = MEM_W(0x0, (int32_t)0x8076A0A8);
        if (map != log_map) { log_map = map; n_logged = 0; }
        if (n_logged < 16) {
            n_logged++;
            ss_push_s("[SS] t=0 m="); ss_push_i(map);
            ss_push_s(" np=");        ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
            ss_push_s(" p=* ev=bparm slot="); ss_push_i(MEM_H(0x2, blk + 0x2C + (gpr)e * 8));
            ss_push_c((char)10);
        }
    }
    return 1;
}

/* Does a Tag Barrel opening now get the 6th (Krusha) slot? Adventure co-op AND Krusha unlocked
 * (GLOBALFLAG_KRUSHA_MENU, published once per frame by the mod). Before the unlock the barrel stays
 * exactly vanilla - 5 slots on the 72-degree ring - rather than showing a 6th, locked slot that
 * wears Chunky's locked face (review 2026-11-28, baseline-tb6-without-krusha). Read once per
 * barrel, at spawn (80682E38 0x80682E8C); every other TB6 hook follows the registry entry that
 * decision creates. */
extern "C" int32_t ss_tb_six_slots(uint8_t* rdram) {
    return (ss_adv_split(rdram) && s_ss_krusha_unlocked) ? 1 : 0;
}

/* Krusha as Chunky's double (Adventure co-op, 2026-11-27).
 *
 * Krusha is current_character_index 5 and actor type 7 (ACTOR_KRUSHA); Chunky is 4 / 6. In Adventure
 * splitscreen Krusha uses Chunky's progress and passes every Chunky-only content check, so the
 * us.toml hooks that ask 'which Kong is this' for progress, flags or Kong-specific content pass
 * their register through one of these. Everything about Krusha's BODY (model, animations, physics
 * class D_807FD584 = 5, behaviour 806C9F44, model-part swaps keyed on unk58) must NOT be routed
 * through here. Gated on ss_adv_split so Kong Battle keeps vanilla Krusha. Values other than 5 / 7
 * pass through unchanged, so a hook at a compare against DK/Diddy/Lanky/Tiny is inert. */
extern "C" gpr ss_krusha_kong(uint8_t* rdram, gpr kong) {
    if ((int32_t)kong == 5 && ss_adv_split(rdram)) {
        return 4;
    }
    return kong;
}

extern "C" gpr ss_krusha_actor(uint8_t* rdram, gpr type) {
    if ((int32_t)type == 7 && ss_adv_split(rdram)) {
        return 6;
    }
    return type;
}

/* Krusha (current_character_index 5) as Chunky (4) at a load site whose table has no Krusha
 * entry (Krusha feature, runtime key, 2026-11-27). Krusha is Chunky's double, so Chunky's entry is
 * also the right DATA, not just an in-bounds one. Gated on Adventure only (game_mode or
 * game_mode_copy == 6, not a Kong Battle arena - the same tests as ss_adv_split) but NOT on the
 * player count: single-player detours (shops, bonus barrels, boss doors) run with one player, and
 * vanilla Adventure never produces index 5, so this is an identity there. Kong Battle keeps its
 * own Krusha handling. Stack-trivial: called from hooks on the game thread. */
extern "C" uint32_t ss_krusha_as_chunky(uint8_t* rdram, uint32_t kong) {
    if (kong != 5) {
        return kong;
    }
    if (MEM_BU(0x0, (int32_t)0x80755318) != 6 && MEM_BU(0x0, (int32_t)0x80755314) != 6) {
        return kong;
    }
    switch (MEM_W(0x0, (int32_t)0x8076A0A8)) {
        case 107: case 109: case 190: case 192:
            return kong;
        default:
            return 4;
    }
}

/* Cutscene input freeze, scoped to the viewport that is actually in the shot (batch 2, 2026-11-27).
 *
 * The input poll func_global_asm_8060AC7C zeroes every port's buttons (except START), stick and
 * newly-pressed bits while (D_global_asm_8076A0B1 & 0x11) && is_autowalking == 0
 * (code_F600.c:231-239; RecompiledFuncs: 0x8060AFF0 lbu $t9 = the flag byte, 0x8060AFF8 andi
 * $t7,$t9,0x11, 0x8060AFFC beql, zeroing 0x8060B004-0x8060B014). One global flag, applied to all
 * four pads. Bit 0x01 is the map transition (code_450.c:290/1132). Bit 0x10 is "cutscene", set by:
 *   - playCutscene unless arg2 & 8 (code_201B0.c:567; fork copy patches_interpolation.c),
 *   - the camera focus shots func_global_asm_8061C518 / 8061C600 (code_201B0.c:333/345),
 *   - autowalk 806F386C (code_F56F0.c:932; it also sets is_autowalking = 3, which skips the
 *     zeroing for every port anyway),
 *   - the K. Rool fight (KRoolGeneric.c:213).
 * Cleared by the cutscene end 8061D4E4 (code_201B0.c:768) and on map load (code_450.c:1003).
 *
 * Which of these belong to ONE viewport in Adventure co-op:
 *   - playCutscene: none. Every ACTOR_CAMERA ticks `switch (is_cutscene_active)`, a global test,
 *     so every viewport runs the cutscene bank (ss_cs_cam comment, patches_interpolation.c). A
 *     player whose view has been taken over cannot steer, so the freeze stays global. The Tag
 *     Barrel, the one cutscene the fork scopes to its occupant, passes arg2 = 0xC
 *     (code_80150.c:1249): bit 8 is set, so it never set 0x10 and never froze anyone.
 *   - Camera focus shots: personal. They retarget ONE camera (arg0: its CaaD->unkF3 = 4,
 *     code_201B0.c:299-319, recompiled `sb 0xF3` at 0x8061C4FC) and leave is_cutscene_active
 *     alone, so every other viewport keeps following its own Kong. Callers (all pass mode 4):
 *     the Troff 'n' Scoff hippo 806BDEC8 (0x806BDFB4) and 806BE09C (0x806BE1DC, 0x806BE3B0),
 *     and the NPC 806C3F10 (0x806C3FCC, code_C8C10.c:12).
 * So a port is exempt from the freeze only when all of these hold: Adventure splitscreen; bit 0x10
 * set and bit 0x01 clear; is_cutscene_active == 0; no text bubble has ticked in the last 2 frames
 * (a bubble switches to full-screen, patches_ui.c ss_fs_update, so nobody can see their own Kong,
 * and a free player's B would also skip it through ss_pad_or_newly); at least one player's camera
 * is in a focus shot; and this port's own camera is not. If no camera is in a shot (K. Rool, or
 * the flag still set after a shot released), everyone stays frozen, as in vanilla.
 * port == player index: the Adventure compaction is the identity (see ss_pad_snapshot).
 * Nothing else the flag does stops a free player: 8061CB50 (is_cutscene_active == 1 || 0x10)
 * makes enemies and bosses passive and 8060E980 refuses the pause menu; player physics are not
 * gated on it. Game thread only. */
static uint32_t s_ss_cs_bubble_frame = 0;
static uint8_t s_ss_cs_bubble_valid = 0;
static int32_t s_ss_cs_last[4] = { -1, -1, -1, -1 };

/* us.toml hook at the entry of func_global_asm_806A5868, the text bubble's behaviour, which runs
 * every frame a bubble actor exists (code_A8400.c:350; reached only through the behaviour
 * table, no direct jal). object_timer is the u32 frame counter at 0x8076A064; a map load zeroes
 * it (code_450.c:997), which makes the unsigned difference below huge, i.e. "no bubble". */
extern "C" void ss_cs_bubble_tick(uint8_t* rdram) {
    s_ss_cs_bubble_frame = (uint32_t)MEM_W(0x0, (int32_t)0x8076A064);
    s_ss_cs_bubble_valid = 1;
}

static int ss_cs_kseg0(gpr p) {
    return ((uint32_t)p - 0x80000000u) < 0x00800000u;
}

/* Called from the us.toml hook at 0x8060AFF8 with the flag byte the poll just loaded ($t9).
 * Returns it unchanged, or with 0x10 cleared when this port is exempt (see above).
 * why: 0 not Adventure splitscreen, 1 map transition, 2 playCutscene (global), 3 text bubble,
 * 4 no camera in a shot, 5 this port's camera is in the shot (stays frozen), 6 exempt. */
extern "C" uint32_t ss_cs_input_flags(uint8_t* rdram, int32_t port, uint32_t flags) {
    int32_t why;
    uint32_t shot_mask = 0;
    flags &= 0xFF;
    if (port < 0 || port > 3) {
        return flags;
    }
    if (!(flags & 0x10)) {
        s_ss_cs_last[port] = -1;
        return flags;
    }
    if (!ss_adv_split(rdram)) {
        why = 0;
    } else if (flags & 0x01) {
        why = 1;
    } else if (MEM_BU(0x0, (int32_t)0x807444EC) != 0) {          /* is_cutscene_active */
        /* != 0, not == 1 (review fix code-3, 2026-11-27): the zipper transition 807094D0 sets it
         * to 6 (code_10E1D0.c:12), and arcade/Jetpac use 3/4. A focus shot leaves it at 0. */
        why = 2;
    } else if (s_ss_cs_bubble_valid &&
               ((uint32_t)MEM_W(0x0, (int32_t)0x8076A064) - s_ss_cs_bubble_frame) <= 2u) {
        why = 3;
    } else {
        int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);             /* cc_number_of_players */
        gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);  /* character_change_array */
        for (int32_t i = 0; i < n && i < 4; i++) {
            gpr e = arr + (gpr)i * 0x2F0;
            if (MEM_BU(0x0, e) == 0) continue;                    /* does_player_exist */
            gpr pl = (gpr)(int32_t)MEM_W(0x4, e);                 /* playerPointer */
            if (!ss_cs_kseg0(pl)) continue;
            gpr paad = (gpr)(int32_t)MEM_W(0x174, pl);            /* PaaD */
            if (!ss_cs_kseg0(paad)) continue;
            gpr cam = (gpr)(int32_t)MEM_W(0x104, paad);           /* PaaD->unk104: own camera */
            if (!ss_cs_kseg0(cam)) continue;
            gpr caad = (gpr)(int32_t)MEM_W(0x174, cam);           /* CaaD */
            if (!ss_cs_kseg0(caad)) continue;
            if (MEM_BU(0xF3, caad) == 4) {                        /* focus-shot mode */
                shot_mask |= 1u << i;
            }
        }
        why = (shot_mask == 0) ? 4 : ((shot_mask & (1u << port)) ? 5 : 6);
    }
    if (why != s_ss_cs_last[port]) {
        s_ss_cs_last[port] = why;
        ss_push_s("[SS] t=0 m=");     ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");            ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=");             ss_push_i(port);
        ss_push_s(" ev=cs_input flags="); ss_push_i((int32_t)flags);
        ss_push_s(" why=");           ss_push_i(why);
        ss_push_s(" shot=");          ss_push_i((int32_t)shot_mask);
        ss_push_c((char)10);
    }
    return (why == 6) ? (flags & ~0x10u) : flags;
}

/* Every player's buttons as the controller reports them, cutscenes included (2026-11-25).
 *
 * While D_global_asm_8076A0B1 & 0x11 (a cutscene), the input poll func_global_asm_8060AC7C
 * zeroes every port's buttons, sticks and newly-pressed bits (code_F600.c:233-239). Only
 * player 1's copy survives: D_global_asm_807ECD58 and newly_pressed_input_copy are taken from
 * pad 0 BEFORE that loop, which is how player 1 can skip a text bubble mid-cutscene. The held
 * history D_global_asm_807ECD40[j] is also written with the raw buttons before the zeroing
 * (code_F600.c:228-230), so a hook at the poll's single exit (us.toml, 0x8060B108) records it
 * here every frame and derives each player's own newly-pressed edge. j is the compacted pad
 * index, which equals the player index: the connected mask stays 0x0F (D_global_asm_807ECD09 is
 * frozen at boot, splitscreen_main.c), so the Adventure compaction is the identity.
 * Game thread only. */
static uint16_t s_ss_pad_held[4];
static uint16_t s_ss_pad_newly[4];
static void ss_as_player1_unwind_leaks(uint8_t* rdram);

/* Input recorder (2026-12-18): `ev=input`, one record whenever a player's buttons change or the
 * stick moves to another coarse bucket. Purpose: learn from a human session which inputs produce
 * which moves (button -> the control_state that follows, in the `ev=state` records), so autotest
 * scenarios can drive real moves instead of guessed ones. Fields:
 *   btn   held buttons as names (A B Z S=start du dd dl dr L R cu cd cl cr), `-` for none; from
 *         D_807ECD40[j], the raw copy the poll keeps even while a cutscene zeroes the pad
 *   stick 8-way direction (N = up) and magnitude (1 below 56, 2 above), or `0` inside the
 *         16-unit dead zone; sx/sy are the raw values (OSContPad D_807ECD10[j], stride 6:
 *         +2 stick_x, +3 stick_y, zeroed by the poll during a cutscene)
 *   cs/csp that player's control_state / progress at the start of this frame (Actor +0x154/+0x155),
 *         -1 with no Kong; gm game_mode_copy (0x80755314); ot object_timer (0x8076A064, zeroed by
 *         every map load)
 * Ports 0..n-1, n = cc_number_of_players (at least 1). j is the player index in Adventure (the
 * compaction is the identity, see above). Game thread, ring push only. */
static uint16_t s_ss_rec_btn[4];
static int8_t s_ss_rec_bucket[4] = { -1, -1, -1, -1 };

static int32_t ss_stick_bucket(int32_t x, int32_t y) {
    int32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    int32_t mag = ax > ay ? ax : ay;
    int32_t dir;
    if (mag < 16) return 0;
    if (ax > 2 * ay)      dir = x > 0 ? 2 : 6;                       /* E / W */
    else if (ay > 2 * ax) dir = y > 0 ? 0 : 4;                       /* N / S */
    else if (y > 0)       dir = x > 0 ? 1 : 7;                       /* NE / NW */
    else                  dir = x > 0 ? 3 : 5;                       /* SE / SW */
    return 1 + dir * 2 + (mag < 56 ? 0 : 1);                         /* 1..16 */
}

static void ss_record_inputs(uint8_t* rdram) {
    static const char* const btn_names[16] = {
        "cr", "cl", "cd", "cu", "R", "L", "?", "?", "dr", "dl", "dd", "du", "S", "Z", "B", "A" };
    static const char* const dir_names[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    if (n < 1) n = 1;
    if (n > 4) n = 4;
    for (int32_t j = 0; j < n; j++) {
        uint16_t btn = (uint16_t)MEM_HU(0x0, (int32_t)(0x807ECD40 + 2 * j));
        int32_t sx = (int8_t)MEM_B(0x2, (int32_t)(0x807ECD10 + 6 * j));
        int32_t sy = (int8_t)MEM_B(0x3, (int32_t)(0x807ECD10 + 6 * j));
        int32_t bucket = ss_stick_bucket(sx, sy);
        int32_t cs = -1, csp = -1;
        bool first = true;
        if (btn == s_ss_rec_btn[j] && bucket == s_ss_rec_bucket[j]) continue;
        s_ss_rec_btn[j] = btn;
        s_ss_rec_bucket[j] = (int8_t)bucket;
        if (arr != 0) {
            gpr e = arr + (gpr)j * 0x2F0;
            gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
            if (MEM_BU(0x0, e) != 0 && ((uint32_t)pl - 0x80000000u) < 0x00800000u) {
                cs = MEM_BU(0x154, pl);
                csp = MEM_BU(0x155, pl);
            }
        }
        ss_push_s("[SS] t=0 m=");  ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
        ss_push_s(" np=");         ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
        ss_push_s(" p=");          ss_push_i(j);
        ss_push_s(" ev=input btn=");
        for (int32_t k = 15; k >= 0; k--) {
            if (btn & (1u << k)) {
                if (!first) ss_push_c(',');
                ss_push_s(btn_names[k]);
                first = false;
            }
        }
        if (first) ss_push_c('-');
        ss_push_s(" stick=");
        if (bucket == 0) {
            ss_push_c('0');
        } else {
            ss_push_s(dir_names[(bucket - 1) / 2]);
            ss_push_i(((bucket - 1) & 1) + 1);
        }
        ss_push_s(" sx=");         ss_push_i(sx);
        ss_push_s(" sy=");         ss_push_i(sy);
        ss_push_s(" cs=");         ss_push_i(cs);
        ss_push_s(" csp=");        ss_push_i(csp);
        ss_push_s(" gm=");         ss_push_i(MEM_BU(0x0, (int32_t)0x80755314));
        ss_push_s(" ot=");         ss_push_i(MEM_W(0x0, (int32_t)0x8076A064));
        ss_push_c((char)10);
    }
}

static uint32_t ss_pad_active_now(uint8_t* rdram);
/* Players who were in play (not paused, not knocked out) when this frame's input was polled.
 * See ss_pad_active_mask. */
static uint32_t s_ss_pad_active_at_poll = 0;

extern "C" void ss_pad_snapshot(uint8_t* rdram) {
    /* Runs once per frame at the poll's exit, before any actor ticks: also the safety net for
     * the player-1 swap stack (see ss_as_player1_unwind_leaks below). */
    ss_as_player1_unwind_leaks(rdram);
    for (int i = 0; i < 4; i++) {
        uint16_t cur = (uint16_t)MEM_HU(0x0, (int32_t)(0x807ECD40 + 2 * i));
        s_ss_pad_newly[i] = (uint16_t)(cur & (uint16_t)~s_ss_pad_held[i]);
        s_ss_pad_held[i] = cur;
    }
    s_ss_pad_active_at_poll = ss_pad_active_now(rdram);
    ss_record_inputs(rdram);
}
/* Which of players 2..n may act on a shared prompt such as a text bubble: in play, not
 * knocked out and not in their personal pause menu. Both of those set SS_PAUSE_FREEZE_BIT
 * (0x20) in PaaD->unk1F4, an s32 at Actor->PaaD (+0x174) + 0x1F4 (patches_ui.c ss_pause_*,
 * ss_coop_death). Without this, B pressed to close a pause menu, or mashed by a knocked-out
 * player, skipped player 1's bubble (review finding, 2026-11-25). Bit i = player i. Player 1 is
 * left out: the vanilla code being hooked already reads player 1 through
 * D_global_asm_807ECD58 / newly_pressed_input_copy. */
static uint32_t ss_pad_active_now(uint8_t* rdram) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);           /* cc_number_of_players */
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924); /* character_change_array */
    uint32_t mask = 0;
    if (arr == 0) {
        return 0;
    }
    for (int i = 1; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr actor, paad;
        if (MEM_BU(0x0, e) == 0) {
            continue;                                   /* does_player_exist */
        }
        actor = (gpr)(int32_t)MEM_W(0x4, e);            /* playerPointer */
        if (actor == 0) {
            continue;
        }
        paad = (gpr)(int32_t)MEM_W(0x174, actor);       /* PaaD */
        if (paad != 0 && (MEM_W(0x1F4, paad) & 0x20)) {
            continue;                                   /* SS_PAUSE_FREEZE_BIT */
        }
        mask |= 1u << i;
    }
    return mask;
}
/* In play now AND when this frame's input was polled (2026-12-19). A paused player's B closes
 * their pause menu in ss_pause_update; the measurement below shows the bubble then saw that B
 * with the freeze bit already gone (which of the two ticks first was not pinned down - this holds
 * either way), and the same B press - meant for the menu - closed player 1's
 * text bubble (autotest cs_text_any_player, 4P: paused_player_cannot_close failed, bubble gone 4
 * ticks after the press, right after "ev=pause on=0 why=resume"). A press belongs to whatever
 * the player was doing when it was polled, so the mask at the poll counts as well. */
static uint32_t ss_pad_active_mask(uint8_t* rdram) {
    return ss_pad_active_now(rdram) & s_ss_pad_active_at_poll;
}
/* OR of the newly pressed / held buttons of the players in ss_pad_active_mask. */
extern "C" uint32_t ss_pad_or_newly(uint8_t* rdram) {
    uint32_t mask = ss_pad_active_mask(rdram);
    uint32_t bits = 0;
    for (int i = 1; i < 4; i++) {
        if (mask & (1u << i)) {
            bits |= s_ss_pad_newly[i];
        }
    }
    return bits;
}
extern "C" uint32_t ss_pad_or_held(uint8_t* rdram) {
    uint32_t mask = ss_pad_active_mask(rdram);
    uint32_t bits = 0;
    for (int i = 1; i < 4; i++) {
        if (mask & (1u << i)) {
            bits |= s_ss_pad_held[i];
        }
    }
    return bits;
}
/* Player p's own newly-pressed buttons this frame, from the snapshot, so it survives the
 * cutscene zeroing of ports 1-3 (batch 2, 2026-11-27). Returns 0 for player 1 (the hooked
 * vanilla code already reads player 1's pad), for a player not in ss_pad_active_mask (knocked out
 * or in their pause menu, so menu presses cannot answer an NPC), and for p out of range. Used by
 * the B. Locker, Rareware-room NPC and Ice Tomato hooks, which hand one specific player's presses
 * to code that reads newly_pressed_input[0] / D_global_asm_807ECD58. Game thread only. */
extern "C" uint32_t ss_pad_newly_of(uint8_t* rdram, int32_t p) {
    if (p < 1 || p > 3) {
        return 0;
    }
    if (!(ss_pad_active_mask(rdram) & (1u << p))) {
        return 0;
    }
    return s_ss_pad_newly[p];
}
/* OR of the newly pressed buttons of players 2-4 who exist and have an Actor, frozen or not
 * (2026-12-19). For a prompt that only comes up once every player is out of the game - the
 * "Try Again?" dialog after a lost bonus game (us.toml hook at 0x806ACDCC) - where
 * ss_pad_active_mask would exclude everyone, since every one of them is knocked out and frozen.
 * Personal pause menus are closed while that dialog is up (patches_ui.c ss_try_again_up), so
 * the freeze bit can only mean "knocked out" there. Game thread only. */
extern "C" uint32_t ss_pad_or_newly_present(uint8_t* rdram) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);           /* cc_number_of_players */
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924); /* character_change_array */
    uint32_t bits = 0;
    if (arr == 0) {
        return 0;
    }
    for (int i = 1; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        if (MEM_BU(0x0, e) == 0 || MEM_W(0x4, e) == 0) {
            continue;                                   /* does_player_exist, playerPointer */
        }
        bits |= s_ss_pad_newly[i];
    }
    return bits;
}
/* Does one of the players in ss_pad_active_mask hold exactly `buttons` and nothing else? */
extern "C" int32_t ss_pad_any_exact(uint8_t* rdram, uint32_t buttons) {
    uint32_t mask = ss_pad_active_mask(rdram);
    for (int i = 1; i < 4; i++) {
        if ((mask & (1u << i)) && s_ss_pad_held[i] == (uint16_t)buttons) {
            return 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------
 * Player lookups and the "player p acts as player 1" swap for us.toml hooks (batch 2,
 * 2026-11-27).
 *
 * Many object behaviours were written for one player: they read gPlayerPointer (always player 1),
 * current_character_index[0], player 1's pad and HUD, or player-context globals that are stale
 * in an actor tick. The fork's proven fix (Tag Barrel 806836D0, Troff 'n' Scoff 806BE09C) is to
 * make the right player "player 1" for the duration of that object's tick and put everything back
 * at its single exit. These helpers do that in one place, so each object needs only an entry
 * hook (ss_as_player1_begin) and an exit hook (ss_as_player1_end).
 *
 * Layout used (character_change_array record, stride 0x2F0): +0x0 does_player_exist (u8),
 * +0x4 playerPointer (Actor*), +0x294 that player's OSContPad* (what func_global_asm_8067B100
 * stores to D_global_asm_807ECDEC). Actor: +0x7C/+0x80/+0x84 position, +0x174 PaaD. */
static float ss_f32_at(uint8_t* rdram, gpr base, int32_t offset) {
    union { int32_t i; float f; } u;
    u.i = MEM_W(offset, base);
    return u.f;
}

/* i (0..n-1) whose Kong is `actor`, else -1. */
extern "C" int32_t ss_player_index_of(uint8_t* rdram, gpr actor) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    if (actor == 0 || arr == 0) {
        return -1;
    }
    for (int i = 0; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        if (MEM_BU(0x0, e) != 0 && (gpr)(int32_t)MEM_W(0x4, e) == actor) {
            return i;
        }
    }
    return -1;
}

/* The in-use player whose Kong is nearest `actor` (3D), else -1.
 *
 * Prefers ACTIVE players (2026-11-28): a player who is knocked out or in their personal pause menu
 * (SS_PAUSE_FREEZE_BIT, 0x20 in PaaD->unk1F4, the same test ss_pad_active_mask uses) is frozen and
 * cannot act. So a sequence or chase that picks "the nearest player" through this helper could
 * pick a frozen player and stall. Its users are 17 calls in 16 us.toml hooks; the Fairy Queen, the
 * Ice Tomato, chase targets and sound owners are among them. sm64coopdx makes the same split:
 * nearest_mario_state_to_object versus nearest_possible_/nearest_interacting_mario_state_to_object
 * (web-coop-nearest-player-ignores-frozen). If every candidate is frozen, the plain nearest is
 * returned, as before.
 * NOT for proximity-driven NPCs or physical feedback: use ss_nearest_player_any below. Pausing next
 * to B. Locker made a far player "nearest", his d > 110 reset ran, and on unpausing his cutscene
 * replayed. The explosion rumble would buzz a far player's pad (2026-11-28 fix review,
 * gameplay-blocker-retrigger-on-pause / gameplay-explosion-rumble-far-player). */
static int32_t ss_nearest_impl(uint8_t* rdram, gpr actor, int skip_frozen);
extern "C" int32_t ss_nearest_player(uint8_t* rdram, gpr actor) {
    return ss_nearest_impl(rdram, actor, 1);
}
/* Distance only, frozen or not: the pre-2026-11-28 behaviour. For proximity triggers (B. Locker,
 * the Rareware-room NPC, the mermaid) and the explosion rumble. */
extern "C" int32_t ss_nearest_player_any(uint8_t* rdram, gpr actor) {
    return ss_nearest_impl(rdram, actor, 0);
}
static int32_t ss_nearest_impl(uint8_t* rdram, gpr actor, int skip_frozen) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    int32_t best = -1, best_any = -1;
    float best_d = 0.0f, best_any_d = 0.0f;
    if (actor == 0 || arr == 0) {
        return -1;
    }
    float ax = ss_f32_at(rdram, actor, 0x7C);
    float ay = ss_f32_at(rdram, actor, 0x80);
    float az = ss_f32_at(rdram, actor, 0x84);
    for (int i = 0; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl, paad;
        if (MEM_BU(0x0, e) == 0) {
            continue;
        }
        pl = (gpr)(int32_t)MEM_W(0x4, e);
        if (pl == 0) {
            continue;
        }
        float dx = ss_f32_at(rdram, pl, 0x7C) - ax;
        float dy = ss_f32_at(rdram, pl, 0x80) - ay;
        float dz = ss_f32_at(rdram, pl, 0x84) - az;
        float d = dx * dx + dy * dy + dz * dz;
        if (best_any < 0 || d < best_any_d) {
            best_any = i;
            best_any_d = d;
        }
        paad = (gpr)(int32_t)MEM_W(0x174, pl);
        if (skip_frozen && paad != 0 && (MEM_W(0x1F4, paad) & 0x20)) {
            continue;                                   /* SS_PAUSE_FREEZE_BIT: frozen */
        }
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return (best >= 0) ? best : best_any;
}

/* Bit i set for each in-use player (does_player_exist, playerPointer set) whose Kong is within
 * `radius` (3D) of `actor`. Used by the explosion rumble hook (func_global_asm_8067DCC0): the
 * nearest player always rumbles, and these others too. */
extern "C" uint32_t ss_players_near_mask(uint8_t* rdram, gpr actor, float radius) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    uint32_t mask = 0;
    if (actor == 0 || arr == 0) {
        return 0;
    }
    float ax = ss_f32_at(rdram, actor, 0x7C);
    float ay = ss_f32_at(rdram, actor, 0x80);
    float az = ss_f32_at(rdram, actor, 0x84);
    float r2 = radius * radius;
    for (int i = 0; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        if (MEM_BU(0x0, e) == 0) {
            continue;
        }
        gpr pl = (gpr)(int32_t)MEM_W(0x4, e);
        if (pl == 0) {
            continue;
        }
        float dx = ss_f32_at(rdram, pl, 0x7C) - ax;
        float dy = ss_f32_at(rdram, pl, 0x80) - ay;
        float dz = ss_f32_at(rdram, pl, 0x84) - az;
        if (dx * dx + dy * dy + dz * dz <= r2) {
            mask |= 1u << i;
        }
    }
    return mask;
}

/* Co-op Baboon Blast: should this cannon barrel hold its shot? (2026-12-20)
 *
 * A cannon barrel (ACTOR_CANNON_BARREL, behaviour 8067FB6C) holds one Kong: it takes its occupant
 * from a collision while idle (cs 0) and then turns itself non-solid (noclip_byte 1), so a Kong
 * fired into a barrel someone else is in flies through it and falls - measured, autotest
 * blast_probe experiment 3. With several players on one course that would knock out whoever is
 * faster than the player ahead. So in co-op on a course a shot waits while the barrel it aims at is
 * busy (not idle: occupied, or still returning from firing) or another Kong is still flying the
 * same line towards it. Manual and automatic barrels both pass the one test at 0x806801C8
 * (us.toml), so both wait; the press is simply not taken yet.
 *
 * The target is the nearest other cannon barrel ahead along the barrel's heading (yaw +0xE6,
 * 4096 to a turn; x follows sin, z follows cos), inside a corridor that widens with distance. A
 * barrel with nothing ahead (the last one, aimed at the Golden Banana) never waits. Courses only:
 * the seven Baboon Blast maps. Log: ev=blast what=hold (when a hold starts) / what=release. */
extern "C" int32_t ss_blast_fire_blocked(uint8_t* rdram, gpr barrel) {
    static gpr s_held = 0;
    int32_t m = MEM_W(0x0, (int32_t)0x8076A0A8);   /* current_map */
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);  /* cc_number_of_players */
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    if (barrel == 0 || arr == 0 || n < 2 || !ss_adv_split(rdram)) {
        return 0;
    }
    if (!(m == 0x25 || m == 0x29 || m == 0x36 || m == 0x6E || m == 0xBA || m == 0xBB || m == 0xBC)) {
        return 0;
    }
    const float bx = ss_f32_at(rdram, barrel, 0x7C);
    const float bz = ss_f32_at(rdram, barrel, 0x84);
    const int32_t yaw = MEM_HU(0xE6, barrel) & 0xFFF;
    const float ang = (float)yaw * (6.2831853f / 4096.0f);
    const float hx = std::sin(ang);
    const float hz = std::cos(ang);
    gpr aad = (gpr)(int32_t)MEM_W(0x174, barrel);
    gpr occ = aad ? (gpr)(int32_t)MEM_W(0x0, aad) : 0;

    /* The target: nearest barrel ahead, within the corridor. */
    gpr target = 0;
    float target_along = 0.0f;
    int32_t count = MEM_HU(0x0, (int32_t)0x807FBB34);
    for (int32_t i = 0; i < count; i++) {
        gpr a = (gpr)(int32_t)MEM_W(0x0, (int32_t)(0x807FB930 + i * 8));
        if (a == 0 || a == barrel || MEM_W(0x58, a) != 0x11) {   /* ACTOR_CANNON_BARREL */
            continue;
        }
        float vx = ss_f32_at(rdram, a, 0x7C) - bx;
        float vz = ss_f32_at(rdram, a, 0x84) - bz;
        float along = vx * hx + vz * hz;
        float perp = std::fabs(vx * hz - vz * hx);
        if (along > 60.0f && perp < 120.0f + along * 0.15f && (target == 0 || along < target_along)) {
            target = a;
            target_along = along;
        }
    }
    const char* why = nullptr;
    if (target != 0 && MEM_BU(0x154, target) != 0) {
        why = "busy";
    }
    for (int i = 0; target != 0 && why == nullptr && i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        gpr pl = MEM_BU(0x0, e) ? (gpr)(int32_t)MEM_W(0x4, e) : 0;
        if (pl == 0 || pl == occ || MEM_BU(0x154, pl) != 0x44) {           /* flying */
            continue;
        }
        float vx = ss_f32_at(rdram, pl, 0x7C) - bx;
        float vz = ss_f32_at(rdram, pl, 0x84) - bz;
        float along = vx * hx + vz * hz;
        float perp = std::fabs(vx * hz - vz * hx);
        if (along > -60.0f && along < target_along + 150.0f && perp < 200.0f + along * 0.15f) {
            why = "flyer";
        }
    }
    if (why != nullptr && s_held != barrel) {
        s_held = barrel;
        ss_push_s("[SS] t=0 m="); ss_push_i(m);
        ss_push_s(" np=");        ss_push_i(n);
        ss_push_s(" p=");         ss_push_i(ss_player_index_of(rdram, occ));
        ss_push_s(" ev=blast what=hold why="); ss_push_s(why);
        ss_push_s(" yaw=");       ss_push_i(yaw);
        ss_push_s(" from=");      ss_push_i((int32_t)bx); ss_push_c(','); ss_push_i((int32_t)bz);
        ss_push_s(" target=");    ss_push_i((int32_t)ss_f32_at(rdram, target, 0x7C)); ss_push_c(',');
        ss_push_i((int32_t)ss_f32_at(rdram, target, 0x84));
        ss_push_c((char)10);
    } else if (why == nullptr && s_held == barrel) {
        s_held = 0;
        ss_push_s("[SS] t=0 m="); ss_push_i(m);
        ss_push_s(" np=");        ss_push_i(n);
        ss_push_s(" p=");         ss_push_i(ss_player_index_of(rdram, occ));
        ss_push_s(" ev=blast what=release");
        ss_push_c((char)10);
    }
    return why != nullptr;
}

/* A manual barrel's shot is a newly-pressed A|B|Z (D_807FD610[p].unk2C), one frame long, so a shot
 * held by ss_blast_fire_blocked would be dropped and the player would have to press again once
 * the way is clear - a barrel that seems to ignore them. The press is remembered instead, per
 * barrel and occupant, and re-presented every frame (the 0x806801A0 hook) until the shot goes.
 * The occupant, the map and the barrel's occupied state (cs 1) must still match, so a pending shot
 * never outlives its Kong's stay in the barrel. */
struct SsBlastPending { gpr barrel; gpr occ; int32_t map; };
static SsBlastPending s_blast_pending[4];

static gpr ss_blast_occupant(uint8_t* rdram, gpr barrel) {
    gpr aad = (gpr)(int32_t)MEM_W(0x174, barrel);
    return aad ? (gpr)(int32_t)MEM_W(0x0, aad) : 0;
}

/* From the 0x806801C8 hook: held = 1 when a press was just held back, 0 when the shot goes. */
extern "C" void ss_blast_note_press(uint8_t* rdram, gpr barrel, int32_t held) {
    int32_t m = MEM_W(0x0, (int32_t)0x8076A0A8);
    gpr occ = ss_blast_occupant(rdram, barrel);
    int free_slot = -1;
    for (int i = 0; i < 4; i++) {
        if (s_blast_pending[i].barrel == barrel) {
            if (!held) {
                s_blast_pending[i].barrel = 0;
            } else {
                s_blast_pending[i].occ = occ;
                s_blast_pending[i].map = m;
            }
            return;
        }
        if (s_blast_pending[i].barrel == 0 && free_slot < 0) {
            free_slot = i;
        }
    }
    if (held && free_slot >= 0) {
        s_blast_pending[free_slot] = { barrel, occ, m };
    }
}

/* From the 0x806801A0 hook: the button bits to add to this frame's press, 0 if none pending. */
extern "C" uint32_t ss_blast_pending_press(uint8_t* rdram, gpr barrel) {
    int32_t m = MEM_W(0x0, (int32_t)0x8076A0A8);
    for (int i = 0; i < 4; i++) {
        if (s_blast_pending[i].barrel != barrel) {
            continue;
        }
        if (s_blast_pending[i].map != m || MEM_BU(0x154, barrel) != 1 ||
            ss_blast_occupant(rdram, barrel) != s_blast_pending[i].occ) {
            s_blast_pending[i].barrel = 0;
            return 0;
        }
        return 0x8000; /* A */
    }
    return 0;
}

/* The in-use player (does_player_exist) whose CAMERA eye, character_change_array[i].look_at_eye
 * at +0x210/+0x214/+0x218, is nearest (x, y, z), else -1. Host twin of ss_nearest_listener
 * (patches_ui.c), used by the single-voice path func_global_asm_8060956C. */
extern "C" int32_t ss_nearest_camera(uint8_t* rdram, float x, float y, float z) {
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    int32_t best = -1;
    float best_d = 0.0f;
    if (arr == 0) {
        return -1;
    }
    for (int i = 0; i < n && i < 4; i++) {
        gpr e = arr + (gpr)i * 0x2F0;
        if (MEM_BU(0x0, e) == 0) {
            continue;
        }
        float dx = ss_f32_at(rdram, e, 0x210) - x;
        float dy = ss_f32_at(rdram, e, 0x214) - y;
        float dz = ss_f32_at(rdram, e, 0x218) - z;
        float d = dx * dx + dy * dy + dz * dz;
        if (best < 0 || d < best_d) {
            best = i;
            best_d = d;
        }
    }
    return best;
}

struct SsP1Frame {
    bool active;
    uint32_t flags;
    int32_t g_player_pointer;     /* 0x807FBB4C */
    uint8_t cci0;                 /* current_character_index[0], 0x8074E77C */
    uint8_t cc_player_index;      /* 0x807FC929 */
    int32_t g_current_player;     /* 0x807FBB48 */
    int32_t extra_player_info;    /* 0x807FD580 */
    int32_t cur_pad;              /* D_global_asm_807ECDEC */
    int32_t hud_base;             /* D_global_asm_80754280 */
    int32_t cc_array;             /* 0x807FC924 */
};
static SsP1Frame s_ss_p1_stack[4];
static int s_ss_p1_depth = 0;

static void ss_p1_restore(uint8_t* rdram, const SsP1Frame& f) {
    if (!f.active) {
        return;
    }
    if (f.flags & 16) MEM_W(0x0, (int32_t)0x807FC924) = f.cc_array;
    if (f.flags & 8)  MEM_W(0x0, (int32_t)0x80754280) = f.hud_base;
    if (f.flags & 4) {
        MEM_W(0x0, (int32_t)0x807ECDEC) = f.cur_pad;
        MEM_W(0x0, (int32_t)0x807FD580) = f.extra_player_info;
        MEM_W(0x0, (int32_t)0x807FBB48) = f.g_current_player;
        MEM_B(0x0, (int32_t)0x807FC929) = (int8_t)f.cc_player_index;
    }
    if (f.flags & 2)  MEM_B(0x0, (int32_t)0x8074E77C) = (int8_t)f.cci0;
    if (f.flags & 1)  MEM_W(0x0, (int32_t)0x807FBB4C) = f.g_player_pointer;
}

/* Push a frame; if this is Adventure splitscreen and 0 < p < n, make player p "player 1" for
 * the parts selected by flags (see the spec in the batch-2 us.toml section):
 *   1  gPlayerPointer = player p's Kong
 *   2  current_character_index[0] = current_character_index[p]
 *   4  player context: cc_player_index = p, gCurrentPlayer, extra_player_info_pointer and the
 *      current pad pointer D_global_asm_807ECDEC all set to player p's
 *   8  HUD array base D_global_asm_80754280 moved to player p's block (+p * 0x2D0)
 *   16 character_change_array base -> player p's record (only for code that never indexes it
 *      beyond [0])
 *   32 apply the frame when p == 0 as well. For callers in ACTOR context (barrels, batch 2):
 *      there gCurrentPlayer, cc_player_index, extra_player_info_pointer and D_807ECDEC are left
 *      over from whichever player ticked last, so even player 1 needs flag 4 written. gPlayerPointer
 *      and current_character_index[0] are already player 1's, so flags 1/2 are identities for p == 0.
 * Otherwise a no-op frame is pushed, so every begin pairs with exactly one end. */
extern "C" void ss_as_player1_begin(uint8_t* rdram, int32_t p, uint32_t flags) {
    if (s_ss_p1_depth >= 4) {
        s_ss_p1_depth++;            /* too deep: count it so the matching end still balances */
        return;
    }
    SsP1Frame& f = s_ss_p1_stack[s_ss_p1_depth++];
    f.active = false;
    f.flags = flags;
    int32_t n = MEM_BU(0x0, (int32_t)0x807FC928);
    gpr arr = (gpr)(int32_t)MEM_W(0x0, (int32_t)0x807FC924);
    if (!ss_adv_split(rdram) || p < 0 || (p == 0 && !(flags & 32)) || p >= n || p > 3 || arr == 0) {
        return;
    }
    gpr e = arr + (gpr)p * 0x2F0;
    if (MEM_BU(0x0, e) == 0) {
        return;
    }
    gpr actor = (gpr)(int32_t)MEM_W(0x4, e);
    if (actor == 0) {
        return;
    }
    f.active = true;
    if (flags & 1) {
        f.g_player_pointer = MEM_W(0x0, (int32_t)0x807FBB4C);
        MEM_W(0x0, (int32_t)0x807FBB4C) = (int32_t)actor;
    }
    if (flags & 2) {
        f.cci0 = MEM_BU(0x0, (int32_t)0x8074E77C);
        MEM_B(0x0, (int32_t)0x8074E77C) = (int8_t)MEM_BU(0x0, (int32_t)(0x8074E77C + p));
    }
    if (flags & 4) {
        f.cc_player_index = MEM_BU(0x0, (int32_t)0x807FC929);
        f.g_current_player = MEM_W(0x0, (int32_t)0x807FBB48);
        f.extra_player_info = MEM_W(0x0, (int32_t)0x807FD580);
        f.cur_pad = MEM_W(0x0, (int32_t)0x807ECDEC);
        MEM_B(0x0, (int32_t)0x807FC929) = (int8_t)p;
        MEM_W(0x0, (int32_t)0x807FBB48) = (int32_t)actor;
        MEM_W(0x0, (int32_t)0x807FD580) = MEM_W(0x174, actor);
        MEM_W(0x0, (int32_t)0x807ECDEC) = MEM_W(0x294, e);
    }
    if (flags & 8) {
        f.hud_base = MEM_W(0x0, (int32_t)0x80754280);
        if (f.hud_base != 0) {
            MEM_W(0x0, (int32_t)0x80754280) = f.hud_base + p * 0x2D0;
        }
    }
    if (flags & 16) {
        f.cc_array = (int32_t)arr;
        MEM_W(0x0, (int32_t)0x807FC924) = (int32_t)e;
    }
}

/* Pop the frame pushed by the matching ss_as_player1_begin and put everything back. */
extern "C" void ss_as_player1_end(uint8_t* rdram) {
    if (s_ss_p1_depth <= 0) {
        return;
    }
    s_ss_p1_depth--;
    if (s_ss_p1_depth >= 4) {
        return;                     /* an over-deep frame that saved nothing */
    }
    ss_p1_restore(rdram, s_ss_p1_stack[s_ss_p1_depth]);
    s_ss_p1_stack[s_ss_p1_depth].active = false;
}

/* Respawn void from prop-script op 0x5B (us.toml hook in func_global_asm_8063FA48 at 0x806400F0):
 * which player was respawned and how they were picked. how: 1 lock (on this prop with the pad
 * lock engaged), 2 id (prop id alone), 3 near (nearest the prop), 0 none (nobody resolved; the
 * vanilla target, the last player ticked, stands). Game thread, ring push only. */
extern "C" void ss_log_void(uint8_t* rdram, int32_t p, int32_t how, int32_t prop, int32_t exit) {
    static const char* const hows[4] = { "none", "lock", "id", "near" };
    ss_push_s("[SS] t=0 m=");
    ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");
    ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
    ss_push_s(" p=");
    ss_push_i(p);
    ss_push_s(" ev=void src=prop how=");
    ss_push_s(hows[(how >= 0 && how < 4) ? how : 0]);
    ss_push_s(" prop=");
    ss_push_i(prop);
    ss_push_s(" exit=");
    ss_push_i(exit);
    ss_push_c((char)10);
}

/* Safety net, run once per frame from the input poll's exit (ss_pad_snapshot). Every begin is
 * placed so that its end runs at the same function's single exit, but if one ever did not, the
 * swapped globals would stay swapped for the rest of the session. Unwind whatever is left and
 * log it, so the leak is visible in ss_logcheck rather than showing up as "player 1 is
 * suddenly player 2". */
static void ss_as_player1_unwind_leaks(uint8_t* rdram) {
    if (s_ss_p1_depth == 0) {
        return;
    }
    int32_t leaked = s_ss_p1_depth;
    while (s_ss_p1_depth > 0) {
        ss_as_player1_end(rdram);
    }
    ss_push_s("[SS] t=0 m=");
    ss_push_i(MEM_W(0x0, (int32_t)0x8076A0A8));
    ss_push_s(" np=");
    ss_push_i(MEM_BU(0x0, (int32_t)0x807FC928));
    ss_push_s(" p=* ev=p1swapleak depth=");
    ss_push_i(leaked);
    ss_push_c((char)10);
}

/* The conditions gating a pad-warp (0x49) execution block, so the trigger chain is read off the
 * log instead of guessed. Static per map, so logged once per (map, object) - the emitter runs
 * every frame a player stands on the pad and would otherwise flood the 64KB ring. words holds
 * n_cond groups of {op, args[0], args[1], args[2]}; op keeps its 0x8000 negate bit. */
extern "C" void ss_log_propblock(int32_t map, int32_t n_players, int32_t prop_id, int32_t n_cond, const int16_t* words) {
    static int32_t seen_map = -1;
    static int16_t seen[32];
    static int n_seen = 0;
    if (map != seen_map) { seen_map = map; n_seen = 0; }
    for (int i = 0; i < n_seen; i++) {
        if (seen[i] == prop_id) return;
    }
    if (n_seen < 32) seen[n_seen++] = (int16_t)prop_id;

    ss_push_s("[SS] t=0 m=");   ss_push_i(map);
    ss_push_s(" np=");          ss_push_i(n_players);
    ss_push_s(" p=* ev=propblock prop="); ss_push_i(prop_id);
    ss_push_s(" n=");           ss_push_i(n_cond);
    for (int c = 0; c < n_cond && c < 5; c++) {
        char k[4] = { 'c', (char)('0' + c), 0, 0 };
        ss_push_c(' '); ss_push_s(k); ss_push_s("op="); ss_push_i((uint16_t)words[c * 4 + 0]);
        ss_push_c(' '); ss_push_s(k); ss_push_s("a=");
        ss_push_i(words[c * 4 + 1]); ss_push_c(',');
        ss_push_i(words[c * 4 + 2]); ss_push_c(',');
        ss_push_i(words[c * 4 + 3]);
    }
    ss_push_c((char)10);
}

/* Probe for the Troff 'n' Scoff feeding pad (us.toml hook on func_global_asm_8063EA14 at
 * 0x8063FA1C, 2026-11-01). The hippo never receives its type-3 feed message (ev=hippo msgs=0
 * throughout), no trigger zone fires on map 42, and the only type-3 senders that pass the type
 * through are prop-script executions - so the feed pad is a prop script, and one of its
 * conditions is false in splitscreen. Several condition opcodes read player 1 only
 * (code_42630.c:511-: 0x19/0x30/0x35/0x39 gPlayerPointer, 0x26/0x27/0x1A/0x1B
 * character_change_array[0], 0x38 current_character_index[0]).
 *
 * One record per (prop, instruction) whenever its raw result or the set of players on that prop
 * changes, so a steady state costs nothing; plus a heartbeat every 2000 evaluations so silence
 * means the hook is not running. raw is before the 0x8000 negate bit is applied; neg says
 * whether it is set. onpad = bitmask of players with unk10C == prop (lock byte in lock=). */
extern "C" void ss_log_propcond(int32_t map, int32_t n_players, int32_t prop_id, uint32_t ins,
                                int32_t op, int32_t a0, int32_t a1, int32_t a2, int32_t raw,
                                int32_t onpad, int32_t locks) {
    static int32_t seen_map = -1;
    static uint32_t key_ins[128];
    static int32_t key_val[128];
    static int n_keys = 0;
    static uint32_t calls = 0;
    int32_t val = (raw & 1) | (onpad << 1) | (locks << 8);
    int slot = -1;
    if (map != seen_map) { seen_map = map; n_keys = 0; calls = 0; }
    calls++;
    for (int i = 0; i < n_keys; i++) {
        if (key_ins[i] == ins) { slot = i; break; }
    }
    if (slot >= 0 && key_val[slot] == val && (calls % 2000) != 0) return;
    if (slot < 0) {
        if (n_keys >= 128) { if ((calls % 2000) != 0) return; }
        else { slot = n_keys++; key_ins[slot] = ins; }
    }
    if (slot >= 0) key_val[slot] = val;
    ss_push_s("[SS] t=0 m=");   ss_push_i(map);
    ss_push_s(" np=");          ss_push_i(n_players);
    ss_push_s(" p=* ev=propcond prop="); ss_push_i(prop_id);
    ss_push_s(" ins=");         ss_push_i((int32_t)(ins & 0xFFFFFF));
    ss_push_s(" op=");          ss_push_i(op & 0x7FFF);
    ss_push_s(" neg=");         ss_push_i((op & 0x8000) ? 1 : 0);
    ss_push_s(" a=");           ss_push_i(a0); ss_push_c(','); ss_push_i(a1); ss_push_c(','); ss_push_i(a2);
    ss_push_s(" raw=");         ss_push_i(raw);
    ss_push_s(" onpad=");       ss_push_i(onpad);
    ss_push_s(" lock=");        ss_push_i(locks);
    ss_push_s(" calls=");       ss_push_i((int32_t)calls);
    ss_push_c((char)10);
}

extern "C" void recomp_exit(uint8_t* rdram, recomp_context* ctx) {
    ultramodern::quit();
}

extern "C" void recomp_error(uint8_t* rdram, recomp_context* ctx) {
    std::string str{};
    PTR(u8) str_ptr = _arg<0, PTR(u8)>(rdram, ctx);

    for (size_t i = 0; MEM_B(str_ptr, i) != '\x00'; i++) {
        str += (char)MEM_B(str_ptr, i);
    }

    recompui::message_box(str.c_str());
    assert(false);
    ultramodern::error_handling::quick_exit(__FILE__, __LINE__, __FUNCTION__);
}

extern "C" void recomp_get_gyro_deltas(uint8_t* rdram, recomp_context* ctx) {
    float* x_out = _arg<0, float*>(rdram, ctx);
    float* y_out = _arg<1, float*>(rdram, ctx);

    // TODO: use controller number
    recompinput::get_gyro_deltas(0, x_out, y_out);
}

/* Splitscreen (2026-11-25): the gyro of one host slot / N64 port. The first-person patch
 * (func_global_asm_806EA628) passes the aiming player's port, so each player aims with their own
 * controller's gyro. recomp_get_gyro_deltas above always read controller 0, so players 2-4 could
 * not gyro-aim and player 1 tilting their pad turned whoever else was in first person. It keeps
 * its old two-argument signature because it is a registered base export that other mods may
 * import; changing its arguments in place would make an old caller's output pointer be read as
 * the player (review finding, 2026-11-25). In single-player merge mode get_gyro_deltas sums every
 * controller whatever the number, so 1P is unchanged. Clamped like the right stick:
 * players::get_player does no range check. */
extern "C" void recomp_get_gyro_deltas_for_player(uint8_t* rdram, recomp_context* ctx) {
    int32_t player = _arg<0, int32_t>(rdram, ctx);
    float* x_out = _arg<1, float*>(rdram, ctx);
    float* y_out = _arg<2, float*>(rdram, ctx);

    if (player < 0 || player > 3) {
        player = 0;
    }
    recompinput::get_gyro_deltas(player, x_out, y_out);
}

extern "C" void recomp_get_mouse_deltas(uint8_t* rdram, recomp_context* ctx) {
    float* x_out = _arg<0, float*>(rdram, ctx);
    float* y_out = _arg<1, float*>(rdram, ctx);

    recompinput::get_mouse_deltas(x_out, y_out);
}

extern "C" void recomp_powf(uint8_t* rdram, recomp_context* ctx) {
    float a = _arg<0, float>(rdram, ctx);
    float b = ctx->f14.fl; //_arg<1, float>(rdram, ctx);

    _return(ctx, std::pow(a, b));
}

extern "C" void recomp_get_target_framerate(uint8_t* rdram, recomp_context* ctx) {
    int frame_divisor = _arg<0, u32>(rdram, ctx);

    _return(ctx, ultramodern::get_target_framerate(60 / frame_divisor));
}

extern "C" void recomp_get_window_resolution(uint8_t* rdram, recomp_context* ctx) {
    int width, height;
    recompui::get_window_size(width, height);

    gpr width_out = _arg<0, PTR(u32)>(rdram, ctx);
    gpr height_out = _arg<1, PTR(u32)>(rdram, ctx);

    MEM_W(0, width_out) = (u32)width;
    MEM_W(0, height_out) = (u32)height;
}

extern "C" void recomp_get_target_aspect_ratio(uint8_t* rdram, recomp_context* ctx) {
    ultramodern::renderer::GraphicsConfig graphics_config = ultramodern::renderer::get_graphics_config();
    float original = _arg<0, float>(rdram, ctx);
    int width, height;
    recompui::get_window_size(width, height);

    switch (graphics_config.ar_option) {
        case ultramodern::renderer::AspectRatio::Original:
        default:
            _return(ctx, original);
            return;
        case ultramodern::renderer::AspectRatio::Expand:
            _return(ctx, std::max(static_cast<float>(width) / height, original));
            return;
    }
}

extern "C" void recomp_get_bgm_volume(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, dk64::get_bgm_volume() / 2.5f);
}

extern "C" void recomp_get_sfx_volume(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, dk64::get_sfx_volume() / 2.5f);
}

extern "C" void recomp_get_draw_distance(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, dk64::get_draw_distance() * 50.0f);
}

extern "C" void recomp_get_story_skip(uint8_t* rdram, recomp_context* ctx) {
    switch (dk64::get_story_skip()) {
        case dk64::StorySkipMode::Off:
            _return(ctx, 0);
            return;
        case dk64::StorySkipMode::IntroStory:
            _return(ctx, 1);
            return;
        case dk64::StorySkipMode::VanillaOn:
            _return(ctx, 2);
            return;
    }
}

extern "C" void recomp_get_camera_type(uint8_t* rdram, recomp_context* ctx) {
    switch (dk64::get_camera_type()) {
        case dk64::CameraTypeMode::Free:
            _return(ctx, 0);
            return;
        case dk64::CameraTypeMode::Follow:
            _return(ctx, 1);
            return;
        case dk64::CameraTypeMode::BetterFree:
            _return(ctx, 2);
            return;
        case dk64::CameraTypeMode::Analog:
            _return(ctx, 3);
            return;
    }
}

extern "C" void recomp_get_lightning_intensity(uint8_t* rdram, recomp_context* ctx) {
    switch (dk64::get_lightning_flash()) {
        case dk64::LightningFlashMode::Off:
            _return(ctx, 0);
            return;
        case dk64::LightningFlashMode::Reduced:
            _return(ctx, 0.6f);
            return;
        case dk64::LightningFlashMode::Vanilla:
            _return(ctx, 1.0f);
            return;
    }
}

extern "C" void recomp_get_cutscene_bordering(uint8_t* rdram, recomp_context* ctx) {
    switch (dk64::get_cutscene_borders()) {
        case dk64::CutsceneBordersMode::Off:
            _return(ctx, 0);
            return;
        case dk64::CutsceneBordersMode::On:
            _return(ctx, 40);
            return;
    }
}

/* Lets mods (and the base game) request that the first `count` currently
 * connected physical controllers be assigned one-per-splitscreen-player,
 * bypassing the interactive "Assign Players" modal. Without this, the host
 * input layer stays in single-player mode (recompinput::players::
 * is_single_player_mode()), which merges every connected controller's
 * input into player 0 regardless of what the recompiled game logic (e.g.
 * current_character_index[]/cc_number_of_players) does - see
 * recompinput/src/input_state.cpp controller_button_state/
 * controller_axis_state. */
extern "C" void recomp_set_splitscreen_player_count(uint8_t* rdram, recomp_context* ctx) {
    int32_t count = _arg<0, int32_t>(rdram, ctx);
    /* Automated play-test: the virtual pads already answer every port (src/game/autotest.cpp),
     * and binding a real pad the player happens to have plugged in would only add noise. */
    if (dk64::autotest::active()) {
        return;
    }
    recompinput::players::auto_assign_first_n_controllers((size_t)count);
}

/* A controller came or went while a splitscreen map is live (2026-11-25). The mod used to
 * re-run recomp_set_splitscreen_player_count(remaining) here, which goes wrong both ways:
 * with one pad left, count 1 switches the host back to single-player merge mode, so the
 * remaining pad drives EVERY Kong until the next map load; with 3-4 players, a fresh
 * assignment hands the surviving pads to slots 0..n-1 in detection order, so a player can
 * suddenly be steering someone else's Kong. This keeps every surviving pad on its own slot
 * instead: a slot whose pad has gone stays assigned but idle (that Kong stands still), and
 * a newly connected pad fills the first idle slot below `count`. The player count itself
 * still changes only at the next map load (splitscreen_main.c explains why). */
extern "C" void recomp_splitscreen_refresh_controllers(uint8_t* rdram, recomp_context* ctx) {
    int32_t count = _arg<0, int32_t>(rdram, ctx);
    if (count < 1) {
        count = 1;
    }
    if (dk64::autotest::active()) {
        return;
    }
    recompinput::players::refresh_assignment_in_place((size_t)count);
}

/* A player left a running Adventure splitscreen session from their personal pause
 * menu (patches_ui.c, ss_pause_*). Their controller is benched in the host input
 * layer (recompinput::players::bench_player): removed from its slot now, skipped by
 * every later auto-assignment, and not counted by get_effective_player_count - so
 * the reload that follows (and every later map load) spawns one player fewer, with
 * the remaining controllers on slots 0..n-1. The slot index is remembered so the
 * mod can drop that player's Kong and saved position from its own per-slot tables
 * on that reload (recomp_splitscreen_take_left_slot). Returns 1 on success. */
static int32_t splitscreen_last_left_slot = -1;

extern "C" void recomp_splitscreen_leave(uint8_t* rdram, recomp_context* ctx) {
    int32_t slot = _arg<0, int32_t>(rdram, ctx);
    bool ok = recompinput::players::bench_player((int)slot);
    if (ok) {
        splitscreen_last_left_slot = slot;
    }
    _return(ctx, (s32)(ok ? 1 : 0));
}

/* Peek: has a player left whose reload the mod has not consumed yet? */
extern "C" void recomp_splitscreen_left_pending(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, (s32)(splitscreen_last_left_slot >= 0 ? 1 : 0));
}

/* Consume: the slot that left (or -1), cleared by the read. */
extern "C" void recomp_splitscreen_take_left_slot(uint8_t* rdram, recomp_context* ctx) {
    int32_t slot = splitscreen_last_left_slot;
    splitscreen_last_left_slot = -1;
    _return(ctx, (s32)slot);
}

/* The session is over (main menu): every benched controller is back in play, and the next
 * session takes its own seats (2026-12-20, recompinput/seats.h). Seats are taken by the first
 * co-op auto-assignment after this: for Adventure, the first splitscreen area after a save file is
 * started, so whichever controllers are on when Adventure is chosen keep their player numbers
 * until the main menu. Before seats, every map load re-derived players 1-4 from SDL's detection
 * order, and the user saw player 1 change hands after an area change. */
extern "C" void recomp_splitscreen_clear_left(uint8_t* rdram, recomp_context* ctx) {
    recompinput::players::clear_benched_players();
    recompinput::players::release_seats();
    splitscreen_last_left_slot = -1;
}

extern "C" void recomp_get_mp_enabled(uint8_t* rdram, recomp_context* ctx) {
    switch (dk64::get_multiplayer_enabled()) {
        case dk64::MultiplayerEnabled::Off:
            _return(ctx, 0);
            return;
        case dk64::MultiplayerEnabled::On:
            _return(ctx, 1);
            return;
    }
}

/* Number of physical controllers SDL currently sees. The splitscreen mod uses
 * this to cap the player count: spawning more players than there are
 * controllers leaves the extra players with no input device at all (once
 * single-player mode is off, get_connected_device_info in main.cpp reports
 * Device::None for any unassigned slot). */
/* How many players the host is actually set up to drive. This is what a game
 * should scale itself to, rather than the raw controller count: if the player
 * has committed an assignment through the Assign Players UI, that assignment is
 * authoritative and auto-assignment stops overriding it (see
 * players::is_manually_assigned). Otherwise it is simply the number of
 * connected controllers, which is the startup case. */
extern "C" void recomp_get_effective_player_count(uint8_t* rdram, recomp_context* ctx) {
    /* Automated play-test: as many players as virtual controllers (src/game/autotest.cpp). */
    if (dk64::autotest::active()) {
        _return(ctx, (s32)dk64::autotest::players());
        return;
    }
    _return(ctx, (s32)recompinput::players::get_effective_player_count());
}

extern "C" void recomp_get_connected_controller_count(uint8_t* rdram, recomp_context* ctx) {
    if (dk64::autotest::active()) {
        _return(ctx, (s32)dk64::autotest::players());
        return;
    }
    _return(ctx, (s32)recompinput::get_all_detected_controllers().size());
}

extern "C" void recomp_get_ui_bounds(uint8_t* rdram, recomp_context* ctx) {
    ultramodern::renderer::GraphicsConfig graphics_config = ultramodern::renderer::get_graphics_config();
    int width, height;
    recompui::get_window_size(width, height);
    switch (graphics_config.ar_option) {
        case ultramodern::renderer::AspectRatio::Original:
        default:
            width = 320;
            break;
        case ultramodern::renderer::AspectRatio::Expand:
            width = (width * 240) / height;
            if (width < 320) {
                width = 320;
            }
            break;
    }
    s32* x_out = _arg<0, s32*>(rdram, ctx);
    s32* y_out = _arg<1, s32*>(rdram, ctx);
    *x_out = width;
    *y_out = 240;
    return;
}

extern "C" void recomp_get_ui_pillar(uint8_t* rdram, recomp_context* ctx) {
    ultramodern::renderer::GraphicsConfig graphics_config = ultramodern::renderer::get_graphics_config();
    int width, height, delta;
    recompui::get_window_size(width, height);
    switch (graphics_config.ar_option) {
        case ultramodern::renderer::AspectRatio::Original:
        default:
            width = 320;
            break;
        case ultramodern::renderer::AspectRatio::Expand:
            width = (width * 240) / height;
            if (width < 320) {
                width = 320;
            }
            break;
    }
    delta = 0;
    switch (graphics_config.hr_option) {
        default:
        case ultramodern::renderer::HUDRatioMode::Original:
            delta = (width - 320) / 2;
            break;
        case ultramodern::renderer::HUDRatioMode::Clamp16x9:
            delta = (width - 426) / 2;
            break;
        case ultramodern::renderer::HUDRatioMode::Full:
            delta = 0;
            break;
    }
    if (delta < 0) {
        delta = 0;
    }
    _return(ctx, delta);
    return;
}

extern "C" void recomp_get_analog_cam_sensitivity(uint8_t* rdram, recomp_context* ctx) {
    _return<uint32_t>(ctx, dk64::get_analog_cam_sensitivity());
}


extern "C" void recomp_time_us(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, static_cast<u32>(std::chrono::duration_cast<std::chrono::microseconds>(ultramodern::time_since_start()).count()));
}

extern "C" void recomp_load_overlays(uint8_t * rdram, recomp_context * ctx) {
    u32 rom = _arg<0, u32>(rdram, ctx);
    PTR(void) ram = _arg<1, PTR(void)>(rdram, ctx);
    u32 size = _arg<2, u32>(rdram, ctx);

    load_overlays(rom, ram, size);
}

extern "C" void recomp_high_precision_fb_enabled(uint8_t * rdram, recomp_context * ctx) {
    _return(ctx, static_cast<s32>(recompui::renderer::RT64HighPrecisionFBEnabled()));
}

extern "C" void recomp_get_resolution_scale(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, ultramodern::get_resolution_scale());
}

extern "C" void recomp_get_inverted_axes(uint8_t* rdram, recomp_context* ctx) {
    s32* x_out = _arg<0, s32*>(rdram, ctx);
    s32* y_out = _arg<1, s32*>(rdram, ctx);

    dk64::CameraInvertMode mode = dk64::get_camera_invert_mode();

    *x_out = (mode == dk64::CameraInvertMode::InvertX || mode == dk64::CameraInvertMode::InvertBoth);
    *y_out = (mode == dk64::CameraInvertMode::InvertY || mode == dk64::CameraInvertMode::InvertBoth);
}

extern "C" void recomp_get_analog_inverted_axes(uint8_t* rdram, recomp_context* ctx) {
    s32* x_out = _arg<0, s32*>(rdram, ctx);
    s32* y_out = _arg<1, s32*>(rdram, ctx);

    dk64::CameraInvertMode mode = dk64::get_third_person_camera_mode();

    *x_out = (mode == dk64::CameraInvertMode::InvertX || mode == dk64::CameraInvertMode::InvertBoth);
    *y_out = (mode == dk64::CameraInvertMode::InvertY || mode == dk64::CameraInvertMode::InvertBoth);
}

extern "C" void recomp_get_swimming_inverted_axes(uint8_t* rdram, recomp_context* ctx) {
    s32* x_out = _arg<0, s32*>(rdram, ctx);
    s32* y_out = _arg<1, s32*>(rdram, ctx);

    dk64::CameraInvertMode mode = dk64::get_swimming_invert_mode();

    *x_out = (mode == dk64::CameraInvertMode::InvertX || mode == dk64::CameraInvertMode::InvertBoth);
    *y_out = (mode == dk64::CameraInvertMode::InvertY || mode == dk64::CameraInvertMode::InvertBoth);
}

extern "C" void recomp_get_first_person_inverted_axes(uint8_t* rdram, recomp_context* ctx) {
    s32* x_out = _arg<0, s32*>(rdram, ctx);
    s32* y_out = _arg<1, s32*>(rdram, ctx);

    dk64::CameraInvertMode mode = dk64::get_first_person_invert_mode();

    *x_out = (mode == dk64::CameraInvertMode::InvertX || mode == dk64::CameraInvertMode::InvertBoth);
    *y_out = (mode == dk64::CameraInvertMode::InvertY || mode == dk64::CameraInvertMode::InvertBoth);
}

extern "C" void recomp_get_right_analog_inputs(uint8_t* rdram, recomp_context* ctx) {
    int32_t player = _arg<0, int32_t>(rdram, ctx);
    float* x_out = _arg<1, float*>(rdram, ctx);
    float* y_out = _arg<2, float*>(rdram, ctx);

    // Don't return right analog inputs while game input is disabled.
    if (recompinput::game_input_disabled()) {
        *x_out = 0.0f;
        *y_out = 0.0f;
        return;
    }

    /* The caller now passes cc_player_index, so each splitscreen player's
     * analog camera follows its own right stick. This was hardcoded to
     * controller 0 (with a TODO saying so), which meant every player's camera
     * followed player 1's stick and players 2..N could not turn their view at
     * all. Nothing below here needed changing: get_right_analog already takes
     * a controller number and hands it to controller_axis_state, which honours
     * the per-player controller binding once single-player merge mode is off.
     *
     * Clamped because get_right_analog -> controller_axis_state ->
     * players::get_player does no range checking of its own. */
    if (player < 0 || player > 3) {
        player = 0;
    }
    recompinput::get_right_analog(player, x_out, y_out);
}

extern "C" void recomp_set_right_analog_suppressed(uint8_t* rdram, recomp_context* ctx) {
    s32 suppressed = _arg<0, s32>(rdram, ctx);

    recompinput::set_right_analog_suppressed(suppressed);
}

constexpr uint32_t k1_to_phys(uint32_t addr) {
    return addr & 0x1FFFFFFF;
}

extern "C" void osPiReadIo_recomp(RDRAM_ARG recomp_context * ctx) {
    uint32_t devAddr = recomp::rom_base | ctx->r4;
    gpr dramAddr = ctx->r5;
    uint32_t physical_addr = k1_to_phys(devAddr);

    if (physical_addr > recomp::rom_base) {
        // cart rom
        recomp::do_rom_pio(PASS_RDRAM dramAddr, physical_addr);
    } else {
        // sram
        assert(false && "SRAM ReadIo unimplemented");
    }

    ctx->r2 = 0;
}

extern "C" void osPfsInit_recomp(uint8_t * rdram, recomp_context* ctx) {
    ctx->r2 = 11; // PFS_ERR_DEVICE
}

// u32 rom_addr, void *ram_addr, u32 size
extern "C" void recomp_load_overlays_by_rom(uint8_t* rdram, recomp_context* ctx) {
    u32 rom_addr = _arg<0, u32>(rdram, ctx);
    PTR(void) ram_addr = _arg<1, PTR(void)>(rdram, ctx);
    u32 size = _arg<2, u32>(rdram, ctx);

    load_overlays(rom_addr, ram_addr, size);
}

extern "C" void recomp_abort(uint8_t* rdram, recomp_context* ctx) {
    std::string msg = _arg_string<0>(rdram, ctx);
    recompui::message_box(msg.c_str());
    assert(false);
    ultramodern::error_handling::quick_exit(__FILE__, __LINE__, __FUNCTION__);
}

extern "C" void recomp_xxh3(uint8_t* rdram, recomp_context* ctx) {
    PTR(void) data = _arg<0, PTR(void)>(rdram, ctx);
    u32 size = _arg<1, u32>(rdram, ctx);
    XXH3_state_t xxh3;
    XXH3_64bits_reset(&xxh3);

    // Hash 1 byte at a time to account for byteswapping.
    for (size_t i = 0; i < size; i++) {
        XXH3_64bits_update(&xxh3, TO_PTR(u8, data + i), 1);
    }

    uint64_t ret = XXH3_64bits_digest(&xxh3);
    
    ctx->r2 = (int32_t)(ret >> 32);
    ctx->r3 = (int32_t)(ret >> 0);
}

//map compressed rom address -> decompressed rom address, then load the overlay
extern "C" void load_dk64_overlay(uint32_t compressed_rom, int32_t ram_addr, uint32_t size) {
    uint32_t decompressed_rom = 0;
    switch (compressed_rom) {
        case 0x113F0: //global_asm
            decompressed_rom = 0x2000000;
            ram_addr = 0x805FB300;
            size = 0x165D50;
            break;
        case 0xCBE70: //menu
            decompressed_rom = 0x2165D50;
            ram_addr = 0x80024000;
            size = 0xFF10;
            break;
        case 0xD4B00: //multiplayer
            decompressed_rom = 0x2175C60;
            ram_addr = 0x80024000;
            size = 0x3100;
            break;
        case 0xD6B00: //minecart
            decompressed_rom = 0x2178D60;
            ram_addr = 0x80024000;
            size = 0x4E10;
            break;
        case 0xD9A40: //bonus
            decompressed_rom = 0x217DB70;
            ram_addr = 0x80024000;
            size = 0x9EF0;
            break;
        case 0xDF600: //race
            decompressed_rom = 0x2187A60;
            ram_addr = 0x80024000;
            size = 0xC160;
            break;
        case 0xE6780: //critter
            decompressed_rom = 0x2193BC0;
            ram_addr = 0x80024000;
            size = 0x61B0;
            break;
        case 0xEA0B0: //boss
            decompressed_rom = 0x2199D70;
            ram_addr = 0x80024000;
            size = 0x12DC0;
            break;
        case 0xF41A0: //arcade
            decompressed_rom = 0x21ACB30;
            ram_addr = 0x80024000;
            size = 0x26C00;
            break;
        case 0xFD2F0: //jetpac
            decompressed_rom = 0x21D3730;
            ram_addr = 0x80024000;
            size = 0xAC30;
            break;
    }
    if (decompressed_rom != 0) {
        load_overlays(decompressed_rom, ram_addr, size);
    }
}

extern "C" void boot_osPiRawStartDma(uint8_t* rdram, recomp_context* ctx) {
    uint32_t direction = ctx->r4;
    uint32_t device_address = ctx->r5;
    gpr rdram_address = ctx->r6;
    uint32_t size = ctx->r7;

    assert(direction == 0); // Only reads

    printf("boot_osPiRawStartDma: Rom %08X, Ram %08X, Size: %08X\n", device_address, rdram_address, size);

    // Complete the DMA synchronously (the game immediately waits until it's done anyways)
    recomp::do_rom_read(rdram, rdram_address, device_address + recomp::rom_base, size);
}

extern "C" void __f_to_ull_recomp(uint8_t * rdram, recomp_context * ctx) {
    uint64_t ret = (uint64_t)ctx->f12.fl;
    ctx->r2 = (int32_t)(ret >> 32);
    ctx->r3 = (int32_t)(ret >> 0);
}

extern "C" void __osSpSetStatus_recomp(RDRAM_ARG recomp_context * ctx) {
    //assert(false && "SRAM ReadIo unimplemented");
}

extern "C" void osViGetCurrentMode_recomp(uint8_t* rdram, recomp_context* ctx) {
    constexpr gpr os_vi_curr_ptr_addr = 0xFFFFFFFF80010190ull;
    const gpr vi_curr_ctx = (gpr)(int32_t)MEM_W(0, os_vi_curr_ptr_addr);

    if (vi_curr_ctx == 0) {
        ctx->r2 = 0;
        return;
    }

    const gpr modep = (gpr)(int32_t)MEM_W(0x8, vi_curr_ctx);
    if (modep == 0) {
        ctx->r2 = 0;
        return;
    }

    ctx->r2 = MEM_BU(0x3, modep);
}