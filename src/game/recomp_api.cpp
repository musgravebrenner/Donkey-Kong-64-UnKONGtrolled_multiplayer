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

/* Scratch slots for the Tag Barrel player-context switch (us.toml hooks on
 * func_global_asm_806836D0): the entry hook saves the previous current player and every
 * player's unk2C1 here, the exit hook restores them. Two hooks in one recompiled function
 * cannot share C locals, hence this. Game thread only; slot 0 = switch active.
 * Slots 0-5: Tag Barrel (806836D0). Slots 8-11: Troff 'n' Scoff hippo (806BE09C, 2026-11-01). */
static uint32_t s_ss_tb[16];
extern "C" void ss_tb_set(int32_t slot, uint32_t value) {
    if (slot >= 0 && slot < 16) s_ss_tb[slot] = value;
}
extern "C" uint32_t ss_tb_get(int32_t slot) {
    return (slot >= 0 && slot < 16) ? s_ss_tb[slot] : 0;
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
    recompinput::players::auto_assign_first_n_controllers((size_t)count);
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

/* The session is over (main menu): every benched controller is back in play. */
extern "C" void recomp_splitscreen_clear_left(uint8_t* rdram, recomp_context* ctx) {
    recompinput::players::clear_benched_players();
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
    _return(ctx, (s32)recompinput::players::get_effective_player_count());
}

extern "C" void recomp_get_connected_controller_count(uint8_t* rdram, recomp_context* ctx) {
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