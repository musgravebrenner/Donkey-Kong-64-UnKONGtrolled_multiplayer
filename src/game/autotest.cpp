/* Automated play-testing (2026-12-13).
 *
 * WHY THIS EXISTS
 *
 * Every fix in this fork used to cost one manual play-test cycle: build, ask the user to play the
 * exact situation, read the log. About twenty fixes were sitting "awaiting play-test" when this
 * was written. This mode lets a scenario written in the mod (mods/.../src/ss_autotest.c) play the
 * situation itself and report PASS or FAIL, and lets the agent run it without a human.
 *
 * HOW A RUN WORKS
 *
 * tools/ss_autotest.py builds a throwaway app folder (saves, config, ROM, the freshly built .nrm),
 * then starts the exe with the repo root as working directory (assets load relative to it) and:
 *
 *   APP_FOLDER_PATH         the throwaway folder (honoured on Windows by the RecompFrontend patch)
 *   DK64_INPUT_LOG          the run's own debug log
 *   DK64_CRASH_LOG          the run's own crash log (main.cpp)
 *   DK64_AUTOTEST           scenario name; its presence is what turns this mode on
 *   DK64_AUTOTEST_PLAYERS   virtual controllers to present, 1-4 (default 2)
 *   DK64_AUTOTEST_TIMEOUT   seconds before the run is declared TIMEOUT (default 600)
 *   DK64_AUTOTEST_RESULT    where to write the result file
 *   --game dk64             librecomp's own switch: start the game, skip the launcher
 *
 * The mod's scenario drives the virtual pads, checks game state and calls
 * recomp_autotest_finish(failed_checks). A watchdog thread here turns that into a result file
 * and ends the process, and covers the cases where the mod never gets that far.
 *
 * RESULTS (result file `result=` and process exit code)
 *
 *   PASS     0  the scenario finished with no failed checks
 *   FAIL     1  it finished with failed checks (count in `failed=`; details are ev=test records)
 *   TIMEOUT  3  the scenario was still running at DK64_AUTOTEST_TIMEOUT
 *   NO_MOD   4  the mod never ticked: the game did not start, or the mod did not load
 *   HANG     5  the mod ticked, then stopped for HANG_LIMIT_S: the game thread is stuck
 *   ERROR    6  the runtime raised an error dialog (its text is in `message=`)
 *   (a crash ends the process with its exception code, and the crash recorder's entry)
 *
 * NO_MOD and HANG exist because of the rule this project learned the hard way: silence must
 * never be read as a result. A scenario that never reports is named, not left to look like a
 * pass or a generic timeout.
 *
 * THREADING
 *
 * The recomp_autotest_* exports run on the recompiled game thread, whose stack is sized from the
 * N64 osCreateThread call: they only do atomic loads and stores. All file I/O, including the
 * final log flush, happens on the watchdog thread, which has an ordinary host stack.
 */

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#ifdef _WIN32
#include <Windows.h>
#endif

#include "recomp.h"
#include "librecomp/overlays.hpp"
#include "librecomp/helpers.hpp"
#include "recompinput/recompinput.h"
#include "recompinput/input_state.h"
#include "dk64_autotest.h"

#ifdef _WIN32
void dk64_crash_record_hang(void* thread);   /* src/main/main.cpp */
#endif

namespace {
    constexpr int max_pads = 4;
    /* Seconds without a tick, once ticking has started, before the run is declared HANG. Map
     * loads take well under a second here; 30 s leaves a wide margin for a slow machine. */
    constexpr int HANG_LIMIT_S = 30;
    /* Seconds from launch to the mod's first tick before the run is declared NO_MOD. Boot to the
     * first per-frame callback measured at a few seconds; shader compilation on a cold cache can
     * add more, hence the margin. */
    constexpr int BOOT_LIMIT_S = 120;

    bool s_active = false;
    char s_scenario[64] = {};
    int s_players = 2;
    int s_timeout_s = 600;
    char s_result_path[1024] = {};
    std::chrono::steady_clock::time_point s_start;

    struct VirtualPad {
        std::atomic<uint32_t> buttons{ 0 };
        std::atomic<int32_t> x_pct{ 0 };
        std::atomic<int32_t> y_pct{ 0 };
    };
    VirtualPad s_pads[max_pads];

    std::atomic<int32_t> s_finish_failed{ -1 };   /* -1 = the mod has not finished */
    std::atomic<uint32_t> s_ticks{ 0 };
    std::atomic<int32_t> s_phase{ 0 };
    std::atomic<int64_t> s_last_tick_ms{ 0 };
    std::atomic<bool> s_error{ false };
    std::atomic<bool> s_exiting{ false };
    char s_error_msg[512] = {};
    /* The game thread, captured on its first tick, so a HANG can record where it is stuck
     * (dk64_crash_record_hang, src/main/main.cpp). */
    std::atomic<void*> s_game_thread{ nullptr };

    int64_t elapsed_ms() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - s_start).count();
    }

    int env_int(const char* name, int fallback, int lo, int hi) {
        const char* v = getenv(name);
        if (v == nullptr || v[0] == '\0') {
            return fallback;
        }
        int n = atoi(v);
        if (n < lo) n = lo;
        if (n > hi) n = hi;
        return n;
    }

    /* Copies `src` into a result-file value: no spaces or newlines, so `key=value` lines stay
     * parseable (the same rule as the [SS] records). */
    void sanitise(char* dst, size_t cap, const char* src) {
        size_t i = 0;
        for (; src != nullptr && src[i] != '\0' && i + 1 < cap; i++) {
            char c = src[i];
            dst[i] = (c == ' ' || c == '\n' || c == '\r' || c == '\t') ? '_' : c;
        }
        dst[i] = '\0';
    }

    [[noreturn]] void finish(const char* result, int exit_code) {
        if (s_exiting.exchange(true)) {
            for (;;) std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        const int64_t ms = elapsed_ms();
        const int failed = s_finish_failed.load();
        char msg[512];
        sanitise(msg, sizeof(msg), s_error_msg);

        if (s_result_path[0] != '\0') {
            FILE* f = fopen(s_result_path, "w");
            if (f != nullptr) {
                fprintf(f, "result=%s\nexit=%d\nscenario=%s\nplayers=%d\nfailed=%d\nticks=%u\nphase=%d\nelapsed_ms=%lld\nmessage=%s\n",
                    result, exit_code, s_scenario, s_players, failed, s_ticks.load(), s_phase.load(),
                    (long long)ms, msg);
                fclose(f);
            }
        }

        /* Give the game thread's last records a moment to land in the ring, drain it, and put
         * the verdict last so it is the final line of the log. */
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        recompinput::dbg_flush();
        recompinput::dbg_log("[autotest] result=%s exit=%d scenario=%s players=%d failed=%d ticks=%u phase=%d elapsed_ms=%lld\n",
            result, exit_code, s_scenario, s_players, failed, s_ticks.load(), s_phase.load(), (long long)ms);
        fflush(stdout);
        fflush(stderr);

#ifdef _WIN32
        /* Not exit(): RT64, audio and the game thread are all still running, and orderly
         * teardown with them alive can deadlock. Nothing in a throwaway app folder needs it. */
        TerminateProcess(GetCurrentProcess(), (UINT)exit_code);
#endif
        std::_Exit(exit_code);
    }

    void watchdog() {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const int64_t ms = elapsed_ms();
            const uint32_t ticks = s_ticks.load();

            if (s_error.load()) {
                finish("ERROR", 6);
            }
            const int32_t failed = s_finish_failed.load();
            if (failed >= 0) {
                finish(failed == 0 ? "PASS" : "FAIL", failed == 0 ? 0 : 1);
            }
            if (ticks == 0 && ms > (int64_t)BOOT_LIMIT_S * 1000) {
                finish("NO_MOD", 4);
            }
            if (ticks != 0 && ms - s_last_tick_ms.load() > (int64_t)HANG_LIMIT_S * 1000) {
#ifdef _WIN32
                dk64_crash_record_hang(s_game_thread.load());
#endif
                finish("HANG", 5);
            }
            if (ms > (int64_t)s_timeout_s * 1000) {
                finish("TIMEOUT", 3);
            }
        }
    }
}

void dk64::autotest::init_from_env() {
    const char* scenario = getenv("DK64_AUTOTEST");
    if (scenario == nullptr || scenario[0] == '\0') {
        return;
    }
    s_active = true;
    s_start = std::chrono::steady_clock::now();
    sanitise(s_scenario, sizeof(s_scenario), scenario);
    s_players = env_int("DK64_AUTOTEST_PLAYERS", 2, 1, max_pads);
    s_timeout_s = env_int("DK64_AUTOTEST_TIMEOUT", 600, 10, 24 * 3600);
    const char* result = getenv("DK64_AUTOTEST_RESULT");
    if (result != nullptr) {
        strncpy(s_result_path, result, sizeof(s_result_path) - 1);
    }

#ifdef _WIN32
    /* A crash must end the process, not park it behind a Windows Error Reporting dialog that
     * nobody is there to close: the runner would only see it as a TIMEOUT. */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif

    std::thread{ watchdog }.detach();
    fprintf(stdout, "[autotest] scenario=%s players=%d timeout=%ds\n", s_scenario, s_players, s_timeout_s);
}

bool dk64::autotest::active() {
    return s_active;
}

int dk64::autotest::players() {
    return s_players;
}

bool dk64::autotest::controller_connected(int controller) {
    return s_active && controller >= 0 && controller < s_players;
}

bool dk64::autotest::get_input(int controller, uint16_t* buttons, float* x, float* y) {
    if (!controller_connected(controller)) {
        return false;
    }
    const VirtualPad& pad = s_pads[controller];
    *buttons = (uint16_t)pad.buttons.load(std::memory_order_relaxed);
    *x = (float)pad.x_pct.load(std::memory_order_relaxed) / 100.0f;
    *y = (float)pad.y_pct.load(std::memory_order_relaxed) / 100.0f;
    return true;
}

bool dk64::autotest::handle_message_box(const char* msg) {
    if (!s_active) {
        return false;
    }
    /* May be called from the game thread: copy, flag, and park. The watchdog writes the result
     * and ends the process, so the caller never resumes into whatever went wrong. */
    if (msg != nullptr) {
        strncpy(s_error_msg, msg, sizeof(s_error_msg) - 1);
    }
    s_error.store(true);
    for (;;) {
#ifdef _WIN32
        Sleep(1000);
#else
        std::this_thread::sleep_for(std::chrono::seconds(1));
#endif
    }
}

/* ---- exports to the mod (game thread: atomics only) ------------------------------------ */

/* int recomp_autotest_active(void): 1 while an autotest run is in progress. */
extern "C" void recomp_autotest_active(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, (s32)(s_active ? 1 : 0));
}

/* int recomp_autotest_players(void): the virtual controller count, or 0 outside autotest. */
extern "C" void recomp_autotest_players(uint8_t* rdram, recomp_context* ctx) {
    _return(ctx, (s32)(s_active ? s_players : 0));
}

/* int recomp_autotest_scenario_is(const char* name): 1 if `name` is the scenario this run was
 * started for. Compared byte by byte from RDRAM rather than through _arg_string, which would
 * allocate a std::string on the game thread. */
extern "C" void recomp_autotest_scenario_is(uint8_t* rdram, recomp_context* ctx) {
    if (!s_active) {
        _return(ctx, (s32)0);
        return;
    }
    PTR(char) name = _arg<0, PTR(char)>(rdram, ctx);
    size_t i = 0;
    for (; i < sizeof(s_scenario); i++) {
        char c = (char)MEM_B(i, (gpr)name);
        if (c != s_scenario[i]) {
            _return(ctx, (s32)0);
            return;
        }
        if (c == '\0') {
            _return(ctx, (s32)1);
            return;
        }
    }
    _return(ctx, (s32)0);
}

/* void recomp_autotest_set_pad(int pad, u32 buttons, int x_pct, int y_pct): what virtual
 * controller `pad` reports from the next poll on. Stick values are percent of full tilt. */
extern "C" void recomp_autotest_set_pad(uint8_t* rdram, recomp_context* ctx) {
    int32_t pad = _arg<0, int32_t>(rdram, ctx);
    uint32_t buttons = _arg<1, uint32_t>(rdram, ctx);
    int32_t x = _arg<2, int32_t>(rdram, ctx);
    int32_t y = _arg<3, int32_t>(rdram, ctx);
    if (pad < 0 || pad >= max_pads) {
        return;
    }
    if (x < -100) x = -100;
    if (x > 100) x = 100;
    if (y < -100) y = -100;
    if (y > 100) y = 100;
    s_pads[pad].buttons.store(buttons & 0xFFFF, std::memory_order_relaxed);
    s_pads[pad].x_pct.store(x, std::memory_order_relaxed);
    s_pads[pad].y_pct.store(y, std::memory_order_relaxed);
}

/* void recomp_autotest_tick(int phase): the mod's per-frame proof of life, with the scenario's
 * current phase so a HANG or TIMEOUT result says where it stopped. */
extern "C" void recomp_autotest_tick(uint8_t* rdram, recomp_context* ctx) {
    if (!s_active) {
        return;
    }
    s_phase.store(_arg<0, int32_t>(rdram, ctx), std::memory_order_relaxed);
#ifdef _WIN32
    if (s_game_thread.load(std::memory_order_relaxed) == nullptr) {
        HANDLE h = nullptr;
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &h,
                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
            s_game_thread.store(h);
        }
    }
#endif
    s_ticks.fetch_add(1, std::memory_order_relaxed);
    s_last_tick_ms.store(elapsed_ms(), std::memory_order_relaxed);
}

/* void recomp_autotest_finish(int failed_checks): the scenario is over. The watchdog writes the
 * result and ends the process within ~0.5 s; the game keeps running until then. */
extern "C" void recomp_autotest_finish(uint8_t* rdram, recomp_context* ctx) {
    if (!s_active) {
        return;
    }
    int32_t failed = _arg<0, int32_t>(rdram, ctx);
    if (failed < 0) {
        failed = 1;
    }
    int32_t expected = -1;
    s_finish_failed.compare_exchange_strong(expected, failed);
}

#define AUTOTEST_EXPORT(name) recomp::overlays::register_base_export(#name, name)

void dk64::autotest::register_exports() {
    AUTOTEST_EXPORT(recomp_autotest_active);
    AUTOTEST_EXPORT(recomp_autotest_players);
    AUTOTEST_EXPORT(recomp_autotest_scenario_is);
    AUTOTEST_EXPORT(recomp_autotest_set_pad);
    AUTOTEST_EXPORT(recomp_autotest_tick);
    AUTOTEST_EXPORT(recomp_autotest_finish);
}
