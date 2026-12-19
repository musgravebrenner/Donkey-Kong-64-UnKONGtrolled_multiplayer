#ifndef DK64_AUTOTEST_H
#define DK64_AUTOTEST_H

#include <cstdint>

/* Automated play-testing (2026-12-13). See src/game/autotest.cpp for the design and
 * mods/dk64_splitscreen_main_game/tools/ss_autotest.py for the runner that drives it.
 *
 * Off unless the DK64_AUTOTEST environment variable names a scenario, so an ordinary launch
 * never takes any of these paths. */
namespace dk64::autotest {
    /* Reads the environment. Call first thing in main(), before SDL or the renderer start, so a
     * failure in either is still caught by the watchdog and reported instead of hanging the
     * runner. */
    void init_from_env();

    bool active();

    /* Virtual pads: stand in for recompinput's controller layer while active. The mod sets
     * them each frame (recomp_autotest_set_pad); real controllers and the keyboard are ignored,
     * so nobody touching the PC can disturb a run. */
    bool get_input(int controller, uint16_t* buttons, float* x, float* y);
    bool controller_connected(int controller);
    int players();

    /* Error dialogs block an unattended run, so while active they are logged and turned into a
     * FAIL result instead. Returns true when it handled the message. */
    bool handle_message_box(const char* msg);

    void register_exports();
}

#endif
