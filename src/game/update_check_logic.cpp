/* Version comparison and release selection for the update checker (2026-12-19).
 *
 * Kept free of UI and network code so it can be compiled and tested on its own: the test is
 * tests/update_check_logic_test.cpp, which also says how to build it (README "12. Update checker"). */

#include "dk64_update_check.h"

#include "json/json.hpp"

namespace {
    bool is_digits(const std::string& s) {
        if (s.empty()) {
            return false;
        }
        for (char c : s) {
            if (c < '0' || c > '9') {
                return false;
            }
        }
        return true;
    }

    /* Core numbers: digits only, no leading zero (semver 2), and short enough for an int. */
    bool parse_core_number(const std::string& s, int& out) {
        if (!is_digits(s) || s.size() > 9 || (s.size() > 1 && s[0] == '0')) {
            return false;
        }
        out = std::stoi(s);
        return true;
    }

    std::vector<std::string> split(const std::string& s, char sep) {
        std::vector<std::string> parts;
        size_t start = 0;
        for (;;) {
            size_t pos = s.find(sep, start);
            parts.push_back(s.substr(start, pos == std::string::npos ? std::string::npos : pos - start));
            if (pos == std::string::npos) {
                return parts;
            }
            start = pos + 1;
        }
    }

    int sign(int v) {
        return (v > 0) - (v < 0);
    }

    /* Only these characters appear in a tag this checker will act on; the tag ends up in a URL. */
    bool is_safe_tag(const std::string& tag) {
        if (tag.empty() || tag.size() > 100) {
            return false;
        }
        for (char c : tag) {
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '.' || c == '-' || c == '_';
            if (!ok) {
                return false;
            }
        }
        return true;
    }

    /* nlohmann's value() throws when a key exists with another type; GitHub's schema is not ours
     * to trust, so read fields defensively. */
    bool get_bool(const nlohmann::json& obj, const char* key) {
        auto it = obj.find(key);
        return it != obj.end() && it->is_boolean() && it->get<bool>();
    }

    std::string get_string(const nlohmann::json& obj, const char* key) {
        auto it = obj.find(key);
        return (it != obj.end() && it->is_string()) ? it->get<std::string>() : std::string();
    }
}

bool dk64::update_check::parse_version(const std::string& text, Version& out) {
    std::string s = text;
    size_t plus = s.find('+');
    if (plus != std::string::npos) {
        s.resize(plus);
    }
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) {
        s.erase(0, 1);
    }

    /* The core has no '-', so the first one starts the prerelease ("1.0.0-rc-1" -> "rc-1"). */
    std::string core = s;
    std::string pre;
    size_t dash = s.find('-');
    if (dash != std::string::npos) {
        core = s.substr(0, dash);
        pre = s.substr(dash + 1);
        if (pre.empty()) {
            return false;
        }
    }

    std::vector<std::string> nums = split(core, '.');
    Version v{};
    if (nums.size() != 3 || !parse_core_number(nums[0], v.major) ||
        !parse_core_number(nums[1], v.minor) || !parse_core_number(nums[2], v.patch)) {
        return false;
    }

    if (!pre.empty()) {
        v.pre = split(pre, '.');
        for (const std::string& id : v.pre) {
            if (id.empty()) {
                return false;
            }
            for (char c : id) {
                bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
                if (!ok) {
                    return false;
                }
            }
            if (is_digits(id) && id.size() > 1 && id[0] == '0') {
                return false;
            }
        }
    }

    out = v;
    return true;
}

int dk64::update_check::compare_versions(const Version& a, const Version& b) {
    if (a.major != b.major) {
        return a.major < b.major ? -1 : 1;
    }
    if (a.minor != b.minor) {
        return a.minor < b.minor ? -1 : 1;
    }
    if (a.patch != b.patch) {
        return a.patch < b.patch ? -1 : 1;
    }

    /* A release outranks every prerelease of the same core: 1.0.0-alpha < 1.0.0. */
    if (a.pre.empty() || b.pre.empty()) {
        if (a.pre.empty() && b.pre.empty()) {
            return 0;
        }
        return a.pre.empty() ? 1 : -1;
    }

    for (size_t i = 0; i < a.pre.size() && i < b.pre.size(); i++) {
        const std::string& x = a.pre[i];
        const std::string& y = b.pre[i];
        bool xn = is_digits(x);
        bool yn = is_digits(y);
        if (xn && yn) {
            /* Numerically, without converting: no leading zeros, so longer means larger. */
            if (x.size() != y.size()) {
                return x.size() < y.size() ? -1 : 1;
            }
            int c = x.compare(y);
            if (c != 0) {
                return sign(c);
            }
        }
        else if (xn != yn) {
            return xn ? -1 : 1;     // numeric identifiers rank below alphanumeric ones
        }
        else {
            int c = x.compare(y);   // ASCII order
            if (c != 0) {
                return sign(c);
            }
        }
    }

    /* All shared identifiers equal: more identifiers rank higher (alpha < alpha.2). */
    if (a.pre.size() != b.pre.size()) {
        return a.pre.size() < b.pre.size() ? -1 : 1;
    }
    return 0;
}

std::optional<dk64::update_check::Release> dk64::update_check::find_newer_release(
    const std::string& releases_json, const std::string& current, std::string& error) {
    error.clear();

    Version cur;
    if (!parse_version(current, cur)) {
        error = "this build's version '" + current + "' is not semver";
        return std::nullopt;
    }

    nlohmann::json j = nlohmann::json::parse(releases_json, nullptr, false);
    if (j.is_discarded()) {
        error = "the reply is not JSON";
        return std::nullopt;
    }
    if (!j.is_array()) {
        std::string message = j.is_object() ? get_string(j, "message") : std::string();
        error = message.empty() ? "the reply is not a list of releases" : "GitHub says: " + message;
        return std::nullopt;
    }

    const std::string prefix = tag_prefix;
    std::optional<Release> best;
    Version best_version;

    for (const nlohmann::json& r : j) {
        if (!r.is_object() || get_bool(r, "draft")) {
            continue;
        }
        std::string tag = get_string(r, "tag_name");
        /* Only this fork's own tags. Upstream's (Rainchus 1.0.0-1.0.3, UnKONGtrolled v1.0.5) are in
         * local clones and would reach the fork with a `git push --tags`. */
        if (tag.compare(0, prefix.size(), prefix) != 0 || !is_safe_tag(tag)) {
            continue;
        }
        Version v;
        if (!parse_version(tag.substr(prefix.size()), v)) {
            continue;
        }
        if (cur.pre.empty() && (get_bool(r, "prerelease") || !v.pre.empty())) {
            continue;
        }
        if (compare_versions(v, cur) <= 0) {
            continue;
        }
        if (!best || compare_versions(v, best_version) > 0) {
            std::string name = get_string(r, "name");
            best = Release{ tag, name.empty() ? tag : name, tag.substr(prefix.size()) };
            best_version = v;
        }
    }

    return best;
}

std::string dk64::update_check::release_page_url(const std::string& tag) {
    return std::string("https://github.com/") + repo + "/releases/tag/" + tag;
}
