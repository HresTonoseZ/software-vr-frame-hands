// Keeping the PC's driver on the headset's version: one update button for both (About -> Check for updates).
//
//   PC driver -> tracker (UDP, head-pose port 27871, to the Frame it gets hands from), every 2 s, text:
//       "FHTV1 running=0.3.0 installed=0.3.0 update=idle"
//     running: the driver SteamVR has loaded; installed: the one in its folder (newer after an update, until
//     SteamVR restarts); update: the updater's last word (engine/driver/pc/update.ps1): idle | downloading <v> <percent>
//     | installing <v> | ready <v> | failed <v> <message>.
//   tracker -> PC driver (UDP, hand port 27870), text: "FHTU1 0.3.0"
//     "install this version": sent when the PC's installed version isn't the headset's (after an update or a
//     rollback on the headset). The driver takes it only from the Frame it gets hands from, only a version
//     number, and its updater downloads only that release's framehands-win64.zip from FrameHands' GitHub releases,
//     checked against the release's .sha256.
//
//   tracker -> PC driver (UDP, hand port 27870), every 2 s, text: "FHTL1 hand_model=glove\nhand_color=..."
//     the headset's hand look (its driver.txt's hand_* settings that are set), so the PC's hand view
//     (framehands-handview.exe) draws the same hand. The PC's driver writes it to headset_look.txt in
//     %LOCALAPPDATA%\FrameHands; settings in the PC's own driver.txt win. Only the keys below, plain values.
//
// (framehands-tracker.pc also says streaming=1 while the Frame streams to that PC: pc_update.sh waits for it.)
//
// The tracker writes what it last heard to /run/user/<uid>/framehands-tracker.pc for the window (About) and for
// pc_update.sh. That script (run by update.sh before the headset installs a new version, so the PC goes first and the
// window can show it) puts the version to ask for in /run/user/<uid>/framehands-pc.target; otherwise the tracker asks
// for its own.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace fht::pclink {

constexpr const char* kInfoTag = "FHTV1 ";
constexpr const char* kUpdateTag = "FHTU1 ";
constexpr const char* kLookTag = "FHTL1 ";
constexpr const char* kLookKeys[] = {"hand_model",         "hand_color",           "hand_edge_color",
                                     "hand_model_when",    "hand_model_fit",       "hand_model_palm_mm",
                                     "hand_model_finger_width", "hand_ghost_body", "hand_ghost_edge"};


// "1.2.3" (digits and two dots, each part 1-4 digits): nothing else is ever put into a download URL.
inline bool valid_version(const std::string& v) {
    int parts = 0, digits = 0;
    for (char c : v) {
        if (c >= '0' && c <= '9') {
            if (++digits > 4) return false;
        } else if (c == '.' && digits > 0 && parts < 2) {
            ++parts;
            digits = 0;
        } else {
            return false;
        }
    }
    return parts == 2 && digits > 0;
}

struct Info {
    std::string running, installed, update = "idle";
};

inline bool starts_with(const char* buf, int n, const char* tag) {
    int t = static_cast<int>(std::strlen(tag));
    return n >= t && std::memcmp(buf, tag, t) == 0;
}

inline std::string format_info(const Info& i) {
    return std::string(kInfoTag) + "running=" + i.running + " installed=" + i.installed + " update=" + i.update;
}

// update= is the rest of the line (a failure message has spaces); the others are one word.
inline bool parse_info(const char* buf, int n, Info& out) {
    if (!starts_with(buf, n, kInfoTag) || n > 400) return false;
    std::string s(buf + std::strlen(kInfoTag), buf + n);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == '\0')) s.pop_back();
    auto word = [&](const char* key) -> std::string {
        size_t p = s.find(key);
        if (p == std::string::npos) return "";
        p += std::strlen(key);
        size_t e = s.find(' ', p);
        return s.substr(p, e == std::string::npos ? std::string::npos : e - p);
    };
    Info i;
    i.running = word("running=");
    i.installed = word("installed=");
    size_t u = s.find("update=");
    i.update = u == std::string::npos ? "idle" : s.substr(u + 7);
    for (char& c : i.update)
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    if (!valid_version(i.running)) return false;
    if (!valid_version(i.installed)) i.installed = i.running;
    out = i;
    return true;
}

// "downloading 0.3.0 45" -> word "downloading", version "0.3.0", rest "45".
struct UpdateState {
    std::string word, version, rest;
};
inline UpdateState parse_state(const std::string& s) {
    UpdateState u;
    size_t a = s.find(' ');
    u.word = s.substr(0, a);
    if (a == std::string::npos) return u;
    size_t b = s.find(' ', a + 1);
    u.version = s.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    if (b != std::string::npos) u.rest = s.substr(b + 1);
    return u;
}

inline bool look_key(const std::string& k) {
    for (const char* x : kLookKeys)
        if (k == x) return true;
    return false;
}
// A model name, a color, a number: letters, digits, _ . - (nothing a settings file or a path could misread).
inline bool look_value(const std::string& v) {
    if (v.empty() || v.size() > 64) return false;
    for (char c : v)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
              c == '-'))
            return false;
    return true;
}
using Look = std::vector<std::pair<std::string, std::string>>;

inline std::string format_look(const Look& look) {
    std::string s = kLookTag;
    for (const auto& kv : look)
        if (look_key(kv.first) && look_value(kv.second)) s += kv.first + "=" + kv.second + "\n";
    return s;
}

// Keys it doesn't know and values that aren't plain are left out.
inline bool parse_look(const char* buf, int n, Look& out) {
    if (!starts_with(buf, n, kLookTag) || n > 1024) return false;
    out.clear();
    std::string s(buf + std::strlen(kLookTag), buf + n);
    size_t pos = 0;
    while (pos < s.size()) {
        size_t e = s.find('\n', pos);
        std::string line = s.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
        pos = e == std::string::npos ? s.size() : e + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (look_key(k) && look_value(v)) out.emplace_back(k, v);
    }
    return true;
}

inline std::string format_update(const std::string& version) { return std::string(kUpdateTag) + version; }

inline bool parse_update(const char* buf, int n, std::string& version) {
    if (!starts_with(buf, n, kUpdateTag) || n > 64) return false;
    std::string v(buf + std::strlen(kUpdateTag), buf + n);
    while (!v.empty() && (v.back() == '\n' || v.back() == '\r' || v.back() == '\0' || v.back() == ' ')) v.pop_back();
    if (!valid_version(v)) return false;
    version = v;
    return true;
}

}  // namespace fht::pclink
