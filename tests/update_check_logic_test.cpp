// Standalone test for src/game/update_check_logic.cpp (the update checker's version comparison
// and release selection). Not part of the game build. From the repo root, in a shell with the
// MSVC environment (vcvarsall.bat x64), the same one build_game.bat sets up:
//
//   portable-llvm\LLVM-19.1.3-Windows-X64\bin\clang++.exe -std=c++20 -Wall -Wextra -I include
//       -I lib/N64ModernRuntime/thirdparty src/game/update_check_logic.cpp
//       tests/update_check_logic_test.cpp -o update_check_logic_test.exe
//   update_check_logic_test.exe [releases.json]
//
// The optional argument is a saved reply from GET /repos/{repo}/releases (for example
// `gh api "repos/musgravebrenner/Donkey-Kong-64-UnKONGtrolled_multiplayer/releases?per_page=100"`);
// the test then prints what each sample build version would be offered. Exit code 0 = all pass.
// 2026-12-19: 159 checks, 0 failures.
#include "dk64_update_check.h"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace dk64::update_check;

static int failures = 0, checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static int cmp(const char* a, const char* b) {
    Version va, vb;
    if (!parse_version(a, va) || !parse_version(b, vb)) return 99;
    return compare_versions(va, vb);
}

static std::string slurp(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss; ss << f.rdbuf(); return ss.str();
}

int main(int argc, char** argv) {
    // Semver spec 11.4 example chain, strictly increasing.
    const char* chain[] = { "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                            "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.1.0", "2.0.0" };
    const int n = sizeof(chain) / sizeof(chain[0]);
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            int expect = (i < j) ? -1 : (i > j) ? 1 : 0;
            CHECK(cmp(chain[i], chain[j]) == expect, "%s vs %s: got %d want %d", chain[i], chain[j], cmp(chain[i], chain[j]), expect);
        }
    CHECK(cmp("1.0.0-alpha", "1.0.0-alpha.2") < 0, "alpha < alpha.2");
    CHECK(cmp("1.0.0-alpha.2", "1.0.0-alpha.10") < 0, "alpha.2 < alpha.10 (numeric)");
    CHECK(cmp("v1.2.3", "1.2.3") == 0, "leading v");
    CHECK(cmp("1.2.3+build.5", "1.2.3") == 0, "build metadata ignored");
    CHECK(cmp("10.0.0", "9.0.0") > 0, "10 > 9 numerically");
    CHECK(cmp("1.0.0-alpha.99999999999999999999", "1.0.0-alpha.2") > 0, "huge numeric id, no overflow");

    const char* bad[] = { "", "1", "1.0", "1.0.0.0", "01.0.0", "1.0.0-", "1.0.0-alpha..1", "1.0.0-al pha",
                          "1.0.0-01", "a.b.c", "1.0.x", "-1.0.0", "1.0.0-alpha/../x", "9999999999.0.0" };
    for (const char* b : bad) { Version v; CHECK(!parse_version(b, v), "should reject '%s'", b); }

    std::string err;
    const char* fixture = R"([
      {"tag_name": "v1.0.5", "name": "upstream", "draft": false, "prerelease": false},
      {"tag_name": "splitscreen-v9.0.0", "name": "draft one", "draft": true, "prerelease": false},
      {"tag_name": "splitscreen-v1.0.0-alpha.3", "name": "Alpha 3", "draft": false, "prerelease": true},
      {"tag_name": "splitscreen-v1.0.0-alpha.2", "name": "Alpha 2", "draft": false, "prerelease": true},
      {"tag_name": "splitscreen-vgarbage", "name": "bad", "draft": false, "prerelease": false},
      {"tag_name": "splitscreen-v2.0.0\"><script>", "name": "unsafe", "draft": false, "prerelease": false},
      {"tag_name": 5, "draft": "yes"},
      "not an object",
      {"tag_name": "splitscreen-v1.0.0-alpha", "name": "Alpha 1", "draft": false, "prerelease": true}
    ])";
    auto r = find_newer_release(fixture, "1.0.0-alpha.2", err);
    CHECK(r && r->tag == "splitscreen-v1.0.0-alpha.3" && r->version == "1.0.0-alpha.3" && r->name == "Alpha 3" && err.empty(),
          "alpha.2 -> alpha.3, got %s err=%s", r ? r->tag.c_str() : "none", err.c_str());
    r = find_newer_release(fixture, "1.0.0-alpha.3", err);
    CHECK(!r && err.empty(), "alpha.3 is newest: got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(fixture, "1.0.0-alpha", err);
    CHECK(r && r->tag == "splitscreen-v1.0.0-alpha.3", "alpha -> alpha.3, got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(fixture, "0.9.0", err);
    CHECK(!r && err.empty(), "stable build is never offered a prerelease: got %s", r ? r->tag.c_str() : "none");

    const char* stable = R"([{"tag_name": "splitscreen-v1.1.0", "name": "", "draft": false, "prerelease": false},
                             {"tag_name": "splitscreen-v1.2.0-beta", "draft": false, "prerelease": true}])";
    r = find_newer_release(stable, "1.0.0", err);
    CHECK(r && r->tag == "splitscreen-v1.1.0" && r->name == "splitscreen-v1.1.0", "stable 1.0.0 -> 1.1.0 (name falls back to tag), got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(stable, "1.0.0-alpha.2", err);
    CHECK(r && r->tag == "splitscreen-v1.2.0-beta", "prerelease build sees the newer beta, got %s", r ? r->tag.c_str() : "none");
    // GitHub flags it prerelease even though the tag looks stable: a stable build skips it.
    r = find_newer_release(R"([{"tag_name": "splitscreen-v3.0.0", "draft": false, "prerelease": true}])", "1.0.0", err);
    CHECK(!r, "prerelease flag respected for stable builds");

    // The 1.0.0 release line (2026-12-19): a stable 1.0.0 build looks for 1.0.1 and later stable
    // releases only, never for an alpha, beta or rc.
    const char* line = R"([
      {"tag_name": "splitscreen-v1.0.2-rc.1", "draft": false, "prerelease": true},
      {"tag_name": "splitscreen-v1.0.1", "name": "Splitscreen Co-op v1.0.1", "draft": false, "prerelease": false},
      {"tag_name": "splitscreen-v1.0.0", "name": "Splitscreen Co-op v1.0.0", "draft": false, "prerelease": false},
      {"tag_name": "splitscreen-v1.0.0-alpha", "draft": false, "prerelease": true},
      {"tag_name": "1.0.3", "draft": false, "prerelease": false}
    ])";
    r = find_newer_release(line, "1.0.0", err);
    CHECK(r && r->tag == "splitscreen-v1.0.1" && r->version == "1.0.1", "1.0.0 -> 1.0.1, got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(line, "1.0.1", err);
    CHECK(!r && err.empty(), "1.0.1 skips 1.0.2-rc.1 and upstream's 1.0.3: got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(R"([{"tag_name": "splitscreen-v1.0.0", "draft": false, "prerelease": false}])", "1.0.0", err);
    CHECK(!r && err.empty(), "1.0.0 is not newer than itself");
    r = find_newer_release(line, "1.0.0-alpha", err);
    CHECK(r && r->tag == "splitscreen-v1.0.2-rc.1", "an alpha build sees the newest, prerelease or not: got %s", r ? r->tag.c_str() : "none");
    r = find_newer_release(R"([{"tag_name": "splitscreen-v1.0.10", "draft": false, "prerelease": false},
                               {"tag_name": "splitscreen-v1.0.9", "draft": false, "prerelease": false}])", "1.0.0", err);
    CHECK(r && r->tag == "splitscreen-v1.0.10", "1.0.10 > 1.0.9 numerically: got %s", r ? r->tag.c_str() : "none");

    r = find_newer_release(R"({"message": "API rate limit exceeded for 1.2.3.4.", "documentation_url": "x"})", "1.0.0", err);
    CHECK(!r && err == "GitHub says: API rate limit exceeded for 1.2.3.4.", "rate limit message: %s", err.c_str());
    r = find_newer_release("<html>oops", "1.0.0", err);
    CHECK(!r && err == "the reply is not JSON", "html: %s", err.c_str());
    r = find_newer_release("[]", "1.0.0", err);
    CHECK(!r && err.empty(), "empty list");
    r = find_newer_release("[]", "not-a-version", err);
    CHECK(!r && !err.empty(), "bad current version reported: %s", err.c_str());
    r = find_newer_release("", "1.0.0", err);
    CHECK(!r && err == "the reply is not JSON", "empty body: %s", err.c_str());

    CHECK(release_page_url("splitscreen-v1.0.0-alpha") ==
          "https://github.com/musgravebrenner/Donkey-Kong-64-UnKONGtrolled_multiplayer/releases/tag/splitscreen-v1.0.0-alpha", "url");

    // Live reply, if given: argv[1] = path to a saved GET /releases body.
    if (argc > 1) {
        std::string live = slurp(argv[1]);
        const char* currents[] = { "0.9.0-alpha", "1.0.0-alpha", "1.0.0-alpha.2", "1.0.0" };
        for (const char* c : currents) {
            r = find_newer_release(live, c, err);
            std::printf("live: current=%-14s -> %s%s%s\n", c, r ? r->tag.c_str() : "no newer release",
                        err.empty() ? "" : "  error: ", err.c_str());
        }
    }

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
