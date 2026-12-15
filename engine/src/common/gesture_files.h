// The files the window and the tracker share for gestures (the window writes requests through `framehands gesture`).
//   user/gestures/sleep.txt          the recorded sleep gesture (gesture_shape.h's text); missing = the triangle
//   user/gestures/sleep.new.txt      the last recording, until the window saves it as sleep.txt
//   /run/user/<uid>/framehands-gesture.request   "record 1", "record 2" or "cancel"; the tracker takes it (deletes it)
//   /run/user/<uid>/framehands-gesture.progress  the recording: GestureRecorder::progress_text()
//   /run/user/<uid>/framehands-tracker.sleep     "awake" or "asleep" while the tracker runs
#pragma once
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "common/paths.h"

namespace fht {

inline std::string gesture_dir() { return home_path("~/.local/share/framehands/user/gestures"); }
inline std::string sleep_gesture_file() { return gesture_dir() + "/sleep.txt"; }
inline std::string sleep_gesture_new_file() { return gesture_dir() + "/sleep.new.txt"; }
inline std::string gesture_runtime(const char* name) {
    return "/run/user/" + std::to_string(static_cast<unsigned>(getuid())) + "/framehands-" + name;
}
inline std::string gesture_request_file() { return gesture_runtime("gesture.request"); }
inline std::string gesture_progress_file() { return gesture_runtime("gesture.progress"); }
inline std::string sleep_state_file() { return gesture_runtime("tracker.sleep"); }

inline bool read_small_file(const std::string& path, std::string& out) {
    std::ifstream f(path);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

// Whole file or nothing (readers never see half of it).
inline bool write_small_file(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return false;
        f << text;
        if (!f) return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

}  // namespace fht
