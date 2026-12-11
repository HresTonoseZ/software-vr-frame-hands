// Which models the tracker is really running, for `framehands status`: /run/user/<uid>/framehands-tracker.model holds
// one word, umetrack | mediapipe (or another backend's name), written once the models have started (after any
// fallback: UmeTrack's that don't start -> MediaPipe alone) and removed while the tracker starts or stops.
#pragma once
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <string>

namespace fht {

inline std::string active_model_path() {
    char p[96];
    std::snprintf(p, sizeof(p), "/run/user/%u/framehands-tracker.model", (unsigned)getuid());
    return p;
}

inline void write_active_model(const std::string& name) {
    std::string path = active_model_path(), tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::trunc);
        if (!f) return;
        f << name << "\n";
    }
    std::rename(tmp.c_str(), path.c_str());
}

inline void clear_active_model() { std::remove(active_model_path().c_str()); }

// "" when the tracker hasn't started its models (or isn't running).
inline std::string read_active_model() {
    std::ifstream f(active_model_path());
    std::string w;
    f >> w;
    return w;
}

}  // namespace fht
