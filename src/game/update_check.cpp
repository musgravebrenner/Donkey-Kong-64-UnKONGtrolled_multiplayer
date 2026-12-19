/* Update checker (2026-12-19).
 *
 * Flow:
 *   1. main() calls start() right after dk64::init_config(), so the setting is loaded and the
 *      request is in flight while the window and launcher come up.
 *   2. A detached thread GETs https://api.github.com/repos/<repo>/releases (one unauthenticated
 *      request per launch; GitHub allows 60 an hour per address) and picks the newest
 *      splitscreen-v* release newer than current_version (update_check_logic.cpp).
 *   3. The launcher's update callback calls poll_and_prompt() every UI frame. Once a newer
 *      release is known and no other prompt is open, it shows one choice prompt; "Open Download
 *      Page" opens the release page in the browser. Nothing is downloaded or replaced here.
 *
 * The prompt is opened from the launcher callback, not from the check thread, because recompui
 * builds prompts on the UI thread (every existing caller is a UI event or frame callback). It is
 * held back while another prompt is open: open_choice_prompt runs the open prompt's cancel action
 * to replace it, which would silently dismiss, say, a mod-overwrite question. A player who starts
 * the game before the reply arrives sees nothing until the next launch; the launcher is the only
 * place a prompt cannot interrupt play.
 *
 * Off when:
 *   - the "Check for Updates" setting (General tab) is Off;
 *   - DK64_UPDATE_CHECK is 0 or off;
 *   - an autotest run is active (DK64_AUTOTEST), so scenarios never depend on the network.
 * Testing overrides, read once at start():
 *   DK64_UPDATE_CHECK=force        run even in an autotest run or with the setting Off
 *   DK64_UPDATE_CHECK_VERSION=x    pretend this build is version x (e.g. 0.9.0-alpha shows the
 *                                  prompt for the current release)
 *   DK64_UPDATE_CHECK_URL=url      fetch the release list from url instead of the GitHub API
 * Every decision is logged as an "[update]" line in the debug log (dk64_input_debug.log). */

#include "dk64_update_check.h"

#include <cstdlib>
#include <mutex>
#include <thread>

#include <curl/curl.h>

#define SDL_MAIN_HANDLED
#ifdef _WIN32
#include "SDL.h"
#else
#include "SDL2/SDL.h"
#endif

#include "dk64_autotest.h"
#include "donk_config.h"
#include "recompinput/input_state.h"
#include "recompui/recompui.h"

namespace {
    constexpr size_t max_reply_bytes = 4u << 20;

    struct State {
        std::mutex mutex;
        bool started = false;
        bool done = false;
        bool prompted = false;
        std::string current;
        std::optional<dk64::update_check::Release> newer;
    };

    /* Never destroyed: the check thread is detached and can still be running when main()
     * returns, and a static State's destructor would free the mutex under it. */
    State& state() {
        static State* s = new State();
        return *s;
    }

    std::string env_string(const char* name) {
        const char* v = std::getenv(name);
        return v != nullptr ? std::string(v) : std::string();
    }

    size_t append_reply(char* data, size_t size, size_t count, void* user) {
        std::string* out = static_cast<std::string*>(user);
        size_t bytes = size * count;
        if (out->size() + bytes > max_reply_bytes) {
            return 0;   // aborts the transfer with CURLE_WRITE_ERROR
        }
        out->append(data, bytes);
        return bytes;
    }

    void run_check(std::string url, std::string current) {
        std::string body;
        long http = 0;
        CURLcode rc = CURLE_FAILED_INIT;

        CURL* handle = curl_easy_init();
        if (handle != nullptr) {
            curl_slist* headers = nullptr;
            headers = curl_slist_append(headers, "Accept: application/vnd.github+json");
            headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
            curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
            curl_easy_setopt(handle, CURLOPT_HTTPHEADER, headers);
            /* GitHub's API refuses requests without a User-Agent. Generic on purpose. */
            curl_easy_setopt(handle, CURLOPT_USERAGENT, "DK64Recompiled-update-check");
            curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
            curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
            curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(handle, CURLOPT_TIMEOUT, 20L);
            curl_easy_setopt(handle, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, append_reply);
            curl_easy_setopt(handle, CURLOPT_WRITEDATA, &body);
            rc = curl_easy_perform(handle);
            curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &http);
            curl_slist_free_all(headers);
            curl_easy_cleanup(handle);
        }

        std::optional<dk64::update_check::Release> newer;
        if (rc != CURLE_OK) {
            recompinput::dbg_log("[update] request failed: %s\n", curl_easy_strerror(rc));
        }
        else {
            std::string error;
            newer = dk64::update_check::find_newer_release(body, current, error);
            /* 0 is a file:// URL (DK64_UPDATE_CHECK_URL); anything but 200 from GitHub is an error
             * reply, whose message find_newer_release has put in `error`. */
            if (http != 200 && http != 0) {
                newer.reset();
                recompinput::dbg_log("[update] http %ld: %s\n", http, error.empty() ? "no release list" : error.c_str());
            }
            else if (!error.empty()) {
                recompinput::dbg_log("[update] unusable reply (%zu bytes): %s\n", body.size(), error.c_str());
            }
            else if (newer) {
                recompinput::dbg_log("[update] newer release: %s (%s), current %s\n",
                                     newer->tag.c_str(), newer->name.c_str(), current.c_str());
            }
            else {
                recompinput::dbg_log("[update] up to date: no splitscreen release newer than %s\n", current.c_str());
            }
        }

        State& s = state();
        std::lock_guard lock{ s.mutex };
        s.newer = newer;
        s.done = true;
    }
}

void dk64::update_check::start() {
    State& s = state();
    {
        std::lock_guard lock{ s.mutex };
        if (s.started) {
            return;
        }
        s.started = true;
    }

    std::string mode = env_string("DK64_UPDATE_CHECK");
    bool forced = mode == "force";
    if (mode == "0" || mode == "off") {
        recompinput::dbg_log("[update] off: DK64_UPDATE_CHECK=%s\n", mode.c_str());
        return;
    }
    if (!forced && dk64::autotest::active()) {
        recompinput::dbg_log("[update] off: autotest run\n");
        return;
    }
    if (!forced && dk64::get_update_check_mode() == dk64::UpdateCheckMode::Off) {
        recompinput::dbg_log("[update] off: Check for Updates is Off in settings\n");
        return;
    }

    std::string current = env_string("DK64_UPDATE_CHECK_VERSION");
    if (current.empty()) {
        current = current_version;
    }
    std::string url = env_string("DK64_UPDATE_CHECK_URL");
    if (url.empty()) {
        url = std::string("https://api.github.com/repos/") + repo + "/releases?per_page=100";
    }
    {
        std::lock_guard lock{ s.mutex };
        s.current = current;
    }

    recompinput::dbg_log("[update] checking %s, current %s%s\n", url.c_str(), current.c_str(), forced ? " (forced)" : "");
    /* Here on the main thread: curl_global_init is not thread-safe in every libcurl build, and
     * curl_easy_init would otherwise run it implicitly on the check thread. */
    curl_global_init(CURL_GLOBAL_DEFAULT);
    std::thread(run_check, url, current).detach();
}

void dk64::update_check::poll_and_prompt() {
    State& s = state();
    std::optional<Release> release;
    std::string current;
    {
        std::unique_lock lock{ s.mutex, std::try_to_lock };
        if (!lock.owns_lock() || !s.done || s.prompted || !s.newer) {
            return;
        }
        if (recompui::is_prompt_open()) {
            return;
        }
        s.prompted = true;
        release = s.newer;
        current = s.current;
    }

    std::string url = release_page_url(release->tag);
    std::string text =
        "A newer version of the splitscreen co-op build is available.\n\n"
        "Installed: " + current + "\n"
        "Latest: " + release->version + "\n\n"
        "Open the release page to download it? The update checker can be turned off under "
        "Settings > General > Check for Updates.";

    recompui::open_choice_prompt(
        "Update Available",
        text,
        "Open Download Page",
        "Not Now",
        [url]() {
            if (SDL_OpenURL(url.c_str()) != 0) {
                recompinput::dbg_log("[update] could not open %s: %s\n", url.c_str(), SDL_GetError());
            }
            else {
                recompinput::dbg_log("[update] opened %s\n", url.c_str());
            }
        },
        []() {
            recompinput::dbg_log("[update] prompt dismissed\n");
        },
        recompui::ButtonStyle::Success,
        recompui::ButtonStyle::Tertiary,
        true
    );
    recompinput::dbg_log("[update] prompt shown for %s\n", release->tag.c_str());
}
