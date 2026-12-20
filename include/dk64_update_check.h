#ifndef DK64_UPDATE_CHECK_H
#define DK64_UPDATE_CHECK_H

#include <optional>
#include <string>
#include <vector>

#include "dk64_version.h"

/* Update checker (2026-12-19). At startup a background thread asks the GitHub API for the fork's
 * releases; if one is newer than this build, the launcher offers to open its release page.
 * src/game/update_check.cpp has the flow and the environment overrides; the pure version and
 * release-selection logic is in src/game/update_check_logic.cpp so it can be tested on its own. */
namespace dk64::update_check {
    /* This build's version, without tag_prefix. Releases are tagged tag_prefix + current_version.
     * Bump it BEFORE building a release: a build that still carries the previous version offers
     * its own release as an update to everyone who installs it. Semver precedence applies, so
     * 1.0.0-alpha < 1.0.0-alpha.2 < 1.0.0-beta < 1.0.0. A stable version like this one is offered
     * only stable releases (1.0.1, 1.1.0, ...); prereleases reach only prerelease builds.
     * Also shown on the launcher as "Splitscreen Co-op v<current_version>" (main.cpp), and in the
     * exe's version resource (icons/app.rc). Set in dk64_version.h, the one place to bump it. */
    inline constexpr const char* current_version = DK64_SS_VERSION_STR;
    inline constexpr const char* repo = "musgravebrenner/Donkey-Kong-64-UnKONGtrolled_multiplayer";
    inline constexpr const char* tag_prefix = "splitscreen-v";

    /* Starts the background check, unless the "Check for Updates" setting is off,
     * DK64_UPDATE_CHECK is 0/off, or this is an autotest run. Call once, after the configs are
     * loaded (dk64::init_config). */
    void start();

    /* UI thread, from the launcher's update callback: opens the update prompt once, when the
     * check has found a newer release and no other prompt is open. */
    void poll_and_prompt();

    /* ---- Pure logic: no UI, no network. ---- */

    struct Version {
        int major = 0;
        int minor = 0;
        int patch = 0;
        std::vector<std::string> pre;   // prerelease identifiers ("alpha", "2"); empty = release
    };

    /* Semver 2.0.0 MAJOR.MINOR.PATCH[-PRERELEASE][+BUILD]. A leading 'v' is accepted; build
     * metadata is dropped, since it has no precedence. */
    bool parse_version(const std::string& text, Version& out);

    /* Semver precedence: <0, 0 or >0. */
    int compare_versions(const Version& a, const Version& b);

    struct Release {
        std::string tag;
        std::string name;
        std::string version;    // tag without tag_prefix
    };

    /* releases_json is the body of GET /repos/{repo}/releases. Returns the newest non-draft
     * release tagged tag_prefix + <semver> that is newer than `current`, or nullopt. Prereleases
     * count only while `current` is itself a prerelease, so a stable build is never offered an
     * alpha. `error` is set when the body cannot be used: not JSON, or not a list (GitHub's
     * rate-limit and not-found replies are objects with a "message"). */
    std::optional<Release> find_newer_release(const std::string& releases_json,
                                              const std::string& current, std::string& error);

    /* Built from the tag rather than taken from the reply's html_url, so the prompt can only
     * ever open this repository's release page. */
    std::string release_page_url(const std::string& tag);
}

#endif
