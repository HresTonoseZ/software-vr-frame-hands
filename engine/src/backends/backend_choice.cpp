// resolve_backend: the user's choice of tracking (backend = auto | umetrack | ...) -> the backend to build and the
// model settings that go with it. See backend.h.
#include <unistd.h>

#include "backends/backend.h"
#include "common/config.h"
#include "common/paths.h"

namespace fht {

std::string resolve_backend(const std::string& choice, Config& cfg, std::string& note) {
    std::string ume = cfg.get_path("umetrack_models", kUmeTrackModelsDir);
    auto have = [](const std::string& p) { return access(p.c_str(), R_OK) == 0; };
    bool ume_files = have(ume + "/umetrack_hand_model.json") && have(ume + "/umetrack_1view_int8.onnx") &&
                     have(ume + "/umetrack_2view_int8.onnx");
    std::string model = cfg.get_string("umetrack_model", "");
    std::string c = choice;
    if (c == "auto") {
        c = ume_files || !model.empty() ? "umetrack" : "mediapipe";
        note = c == "umetrack" ? "auto: using UmeTrack" : "auto: UmeTrack's models aren't built yet, using MediaPipe alone";
    }
    if (c == "umetrack") {
        if (model != "int8_fine" && model != "float") cfg.set("umetrack_model", "int8");
        if (note.empty()) note = "UmeTrack, hands found by MediaPipe";
        return "umetrack";
    }
    return c;
}

std::string fallback_backend(const std::string& backend, const Config&) {
    return backend == "umetrack" ? "mediapipe" : "";
}

}  // namespace fht
