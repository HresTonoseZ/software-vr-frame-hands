// Where FrameHands keeps its files on the headset (see the README, "Files on the headset"). `~` is expanded by
// Config::get_path; code that builds paths itself uses home_path().
#pragma once
#include <cstdlib>
#include <string>

namespace fht {

inline constexpr const char* kDataDir = "~/.local/share/framehands";
inline constexpr const char* kTrackerConfig = "~/.local/share/framehands/user/handtracking.conf";
inline constexpr const char* kDriverConfig = "~/.local/share/framehands/user/driver.txt";
inline constexpr const char* kUmeTrackModelsDir = "~/.local/share/framehands/user/models/umetrack";
inline constexpr const char* kMediaPipeModelsDir = "~/.local/share/framehands/app/models/mediapipe";

// "~/x" -> "$HOME/x".
inline std::string home_path(const std::string& p) {
    if (p.rfind("~/", 0) != 0) return p;
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + p.substr(1);
}

}  // namespace fht
