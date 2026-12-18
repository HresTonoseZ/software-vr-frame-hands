// "mediapipe" backend: MediaPipe palm detection + 21 landmarks in every tracking camera, fused into 3D hands in the
// head frame (one camera: metric hand shape placed along the rays; two or more: triangulated). docs/BACKEND_CHOICE.md.
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <future>
#include <memory>

#include "backends/backend.h"
#include "backends/mediapipe/hand_fusion.h"
#include "backends/mediapipe/mp_hands.h"
#include "common/paths.h"
#include "common/png_writer.h"
#include "gestures/one_euro.h"

namespace fht {

namespace {

using namespace mediapipe;
using Clock = std::chrono::steady_clock;

struct Track {
    bool active = false;
    bool seeded = false;  // placed from the 3D hand seen by other cameras; confirm with the landmark model
    HandRect rect;
    HandLandmarks lm;
};

struct Cam {
    int index = -1;  // rig index
    std::string name;
    KB4 kb4;
    Pose head_from_camera;
    HandModels models;
    Track tracks[2];
    int turn = 0;
    uint64_t frames = 0;
    // stats since the last log line
    double detect_ms = 0, landmark_ms = 0;
    int detect_runs = 0, landmark_runs = 0, seeds = 0;
    bool search = true;  // runs the palm finder (else only follows hands found by other cameras)
    // Finds the landmark model said weren't hands, remembered while the head stays put: the same spot isn't
    // checked again every search.
    struct FalseFind {
        HandRect r;
        Vec3 head;
        Clock::time_point at;
    };
    std::vector<FalseFind> false_finds;
    int false_skipped = 0;
};

class MediaPipeBackend : public Backend {
public:
    std::string name() const override { return "mediapipe"; }

    bool init(const CameraRig& rig, const Config& cfg, std::string& error) override {
        std::string dir = cfg.get_path("mediapipe_models", kMediaPipeModelsDir);
        int threads = cfg.get_int("mediapipe_threads_per_camera", 1);
        const bool lite = true;  // FrameHands ships MediaPipe's lite models only
        std::string search = cfg.get_string("mediapipe_search_cameras", "slam_left,slam_right");
        detect_per_frame_ = std::max(1, cfg.get_int("mediapipe_detect_cameras_per_frame", 1));
        min_palm_ = static_cast<float>(cfg.get_double("mediapipe_min_palm", 0.25));
        min_presence_ = static_cast<float>(cfg.get_double("mediapipe_min_presence", 0.5));
        keep_presence_ = static_cast<float>(cfg.get_double("mediapipe_keep_presence", 0.4));
        detect_every_ = std::max(1, cfg.get_int("mediapipe_detect_every_n_when_tracking", 3));
        idle_after_s_ = cfg.get_double("idle_search_after_s", 5);
        idle_search_ms_ = cfg.get_double("idle_search_ms", 100);
        held_search_ms_ = cfg.get_double("idle_search_held_ms", 500);
        std::string only = cfg.get_string("mediapipe_cameras", "all");
        debug_dir_ = cfg.get_path("mediapipe_debug_dir", "");
        debug_every_s_ = cfg.get_double("mediapipe_debug_every_s", 3.0);
        // Remember finds that turned out not to be hands for this long while the head stays within 5 cm (0 = off).
        // Off by default since 2026-11-26: it kept skipping a real hand that one check had rejected, so a lost hand
        // was slow to come back (Minty). A new key, so configs copied from older examples (which set
        // mediapipe_false_find_memory_s = 5) get it off too; the old key is read and ignored.
        false_find_s_ = cfg.get_double("mediapipe_false_find_s", 0.0);
        if (cfg.has("mediapipe_false_find_memory_s") && !cfg.has("mediapipe_false_find_s") &&
            cfg.get_double("mediapipe_false_find_memory_s", 0) > 0)
            std::fprintf(stderr, "framehands-tracker: mediapipe: mediapipe_false_find_memory_s is no longer used (the "
                                 "false-find memory is off by default; mediapipe_false_find_s turns it on)\n");
        bool logged_engine = false;
        for (size_t i = 0; i < rig.cameras.size(); ++i) {
            const CameraCalibration& c = rig.cameras[i];
            if (!c.calibrated) continue;
            if (only != "all" && only.find(c.name) == std::string::npos) continue;
            auto cam = std::make_unique<Cam>();
            cam->index = static_cast<int>(i);
            cam->name = c.name;
            cam->kb4 = c.kb4;
            cam->head_from_camera = c.head_from_camera;
            cam->search = search == "all" || search.find(c.name) != std::string::npos;
            if (!cam->models.load(dir, lite, threads, error, cfg.get_string("mediapipe_engine", "ncnn"))) {
                error += " (models are installed into " + dir + ")";
                return false;
            }
            if (!logged_engine) {
                std::fprintf(stderr, "framehands-tracker: mediapipe: palm detector and landmarks in %s\n",
                             cam->models.engine_note().c_str());
                logged_engine = true;
            }
            cams_.push_back(std::move(cam));
        }
        if (cams_.empty()) {
            error = "no calibrated cameras";
            return false;
        }
        if (!debug_dir_.empty()) mkdir(debug_dir_.c_str(), 0755);
        last_log_ = last_debug_ = Clock::now();
        return true;
    }

    BackendOutput process(const BackendInput& in) override {
        // The palm detector is the expensive part (~30 ms on the Frame): give it to at most a few cameras per frame,
        // in turn, and only to cameras that aren't already following two hands.
        std::vector<bool> may_detect(cams_.size(), false);
        // Idle (power): no hand for idle_search_after_s -> look only every idle_search_ms.
        bool searching_now = true;
        {
            auto now = Clock::now();
            bool any = false;
            for (auto& c : cams_) any = any || c->tracks[0].active || c->tracks[1].active;
            if (any) last_hand_ = now;
            // A controller moving in a hand: look only every idle_search_held_ms; resting in it (maybe put down):
            // every idle_search_ms (as in UmeTrack).
            bool resting = (in.held & ~in.paused & 3) != 0;
            bool idle = !any && idle_search_ms_ > 0 &&
                        std::chrono::duration<double>(now - last_hand_).count() > idle_after_s_;
            double pace = 0;
            if (!any) {
                if (resting) pace = idle_search_ms_;
                else if (held_search_ms_ > 0 && (in.held & 3)) pace = std::max(held_search_ms_, idle ? idle_search_ms_ : 0.0);
                else if (idle) pace = idle_search_ms_;
            }
            if (idle != idle_logged_) {
                idle_logged_ = idle;
                if (idle) std::fprintf(stderr, "framehands-tracker: mediapipe: no hands for %.0f s: searching every %.0f ms (idle)\n",
                                       idle_after_s_, idle_search_ms_);
            }
            if (pace > 0) {
                searching_now = std::chrono::duration<double, std::milli>(now - last_idle_search_).count() >= pace;
                if (searching_now) last_idle_search_ = now;
            }
        }
        for (int n = 0, tries = 0; searching_now && n < detect_per_frame_ && tries < static_cast<int>(cams_.size()); ++tries) {
            size_t k = next_detect_++ % cams_.size();
            if (!cams_[k]->search) continue;  // e.g. the upper cameras: they only follow hands handed to them
            if (cams_[k]->tracks[0].active && cams_[k]->tracks[1].active) continue;
            may_detect[k] = true;
            ++n;
        }
        head_ok_ = in.head_valid;
        head_pos_ = in.head.position;
        // A directed search for a lost hand: also check where it should be (its last pose, or the followed hand
        // mirrored), with the landmark model straight away, as if another camera had found it there.
        if (searching_now && in.search_hint) {
            Hand3D hint{};
            hint.joints = *in.search_hint;
            seed_other_cameras(hint, in);
        }
        std::vector<std::future<void>> jobs;
        std::vector<std::vector<CameraHand>> per_cam(cams_.size());
        for (size_t k = 0; k < cams_.size(); ++k) {
            const CameraFrame* f = nullptr;
            for (auto& fr : in.frames)
                if (fr.camera_index == cams_[k]->index) f = &fr;
            if (!f) continue;
            Cam* cam = cams_[k].get();
            Image img{f->data, f->width, f->height, f->stride};
            std::vector<CameraHand>* out = &per_cam[k];
            bool detect = may_detect[k];
            jobs.push_back(std::async(std::launch::async, [this, cam, img, out, detect] { run_camera(*cam, img, detect, *out); }));
        }
        for (auto& j : jobs) j.get();
        std::vector<CameraHand> views;
        for (auto& v : per_cam) views.insert(views.end(), v.begin(), v.end());
        int64_t ts = in.frames.empty() ? 0 : in.frames[0].timestamp_ns;

        BackendOutput o;
        o.hands[0].side = Side::Left;
        o.hands[1].side = Side::Right;
        last_hands_.clear();
        bool seen[2] = {false, false};
        // Keep each hand's identity: the side it had last frame wins over this frame's left/right guess.
        FusePrevious prev;
        for (int k = 0; k < 2; ++k) {
            prev.valid[k] = ts - last_seen_ns_[k] < 300'000'000 && last_seen_ns_[k] != 0;
            prev.wrist[k] = last_wrist_[k];
        }
        // Directed: the followed hand's wrist is known, so any other hand found is the missing one, whatever side
        // the cameras guessed (a re-found hand is often labeled like the other).
        if (in.missing_side == 0 || in.missing_side == 1) {
            prev.missing_side = in.missing_side;
            prev.keep_recovery_candidates = in.keep_recovery_candidates;
            prev.valid[in.missing_side] = false;
            prev.valid[1 - in.missing_side] = true;
            prev.wrist[1 - in.missing_side] = in.followed_wrist;
        }
        for (Hand3D h : fuse(views, 0.12f, &prev)) {
            if (!plausible(h)) continue;
            int side = h.right ? 1 : 0;
            if (o.hands[side].tracked) {  // a further find for the missing side
                o.recovery_candidates.push_back(to_openxr(h, ts));
                continue;
            }
            // No smoothing here: the drivers smooth in room space (head turns don't drag the hands).
            last_seen_ns_[side] = ts;
            last_wrist_[side] = h.joints[0];
            seen[side] = true;
            o.hands[side] = to_openxr(h, ts);
            last_hands_.push_back(h);
            seed_other_cameras(h, in);
        }
        (void)seen;
        report(in);
        return o;
    }

    bool idle() const override {
        for (auto& c : cams_)
            if (c->tracks[0].active || c->tracks[1].active) return false;
        return true;
    }

private:
    // A hand found in 3D: start following it in cameras that see it but don't follow it yet (no detector needed).
    void seed_other_cameras(const Hand3D& h, const BackendInput& in) {
        for (auto& cp : cams_) {
            Cam& cam = *cp;
            int w = 0, ht = 0;
            for (auto& fr : in.frames)
                if (fr.camera_index == cam.index) w = fr.width, ht = fr.height;
            if (!w) continue;
            Track* slot = nullptr;
            HandLandmarks proj;
            int inside = 0;
            Pose cam_from_head = inverse(cam.head_from_camera);
            for (int j = 0; j < kMpJoints; ++j) {
                Vec3 p = transform(cam_from_head, h.joints[j]);
                double u = -1, v = -1;
                if (p.z > 0.05f && cam.kb4.project(p, u, v) && u > 8 && v > 8 && u < w - 8 && v < ht - 8) ++inside;
                proj.px[2 * j] = static_cast<float>(u);
                proj.px[2 * j + 1] = static_cast<float>(v);
            }
            if (inside < 17) continue;  // mostly out of this camera's view
            HandRect r = rect_from_landmarks(proj);
            bool known = false;
            for (Track& t : cam.tracks) {
                if (t.active && std::hypot(t.rect.cx - r.cx, t.rect.cy - r.cy) < 0.4f * std::max(t.rect.size, r.size)) known = true;
                if (!t.active && !slot) slot = &t;
            }
            if (known || !slot) continue;
            slot->active = true;  // checked by the landmark model next frame
            slot->seeded = true;
            slot->rect = r;
            ++cam.seeds;
        }
    }

    // Reject fused hands that can't be real: behind the face, out of reach, or the wrong size.
    static bool plausible(const Hand3D& h) {
        Vec3 w = h.joints[0];
        // Wrist to middle knuckle for the size (wrist to fingertip rejected fists), the fingertip not impossibly far.
        const float palm = distance(w, h.joints[9]), span = distance(w, h.joints[12]);
        return w.z < 0.10f && length(w) < 1.1f && palm > 0.045f && palm < 0.16f && span < 0.30f;
    }

    // False-find memory, per camera: a find in nearly the same place and size as one the landmark model
    // rejected is skipped while the head has moved less than 5 cm since, for false_find_s_ seconds.
    bool remembered_false(Cam& cam, const HandRect& r) {
        if (false_find_s_ <= 0 || !head_ok_) return false;
        auto now = Clock::now();
        auto& v = cam.false_finds;
        v.erase(std::remove_if(v.begin(), v.end(), [&](const Cam::FalseFind& f) {
                    return std::chrono::duration<double>(now - f.at).count() > false_find_s_ || distance(f.head, head_pos_) > 0.05f;
                }), v.end());
        for (const auto& f : v) {
            float ratio = r.size / std::max(f.r.size, 1.0f);
            if (std::hypot(f.r.cx - r.cx, f.r.cy - r.cy) < 0.25f * std::max(f.r.size, r.size) && ratio > 0.85f && ratio < 1.18f) {
                ++cam.false_skipped;
                return true;
            }
        }
        return false;
    }
    void remember_false(Cam& cam, const HandRect& r) {
        if (false_find_s_ <= 0 || !head_ok_) return;
        if (cam.false_finds.size() >= 4) cam.false_finds.erase(cam.false_finds.begin());
        cam.false_finds.push_back({r, head_pos_, Clock::now()});
    }

    void run_camera(Cam& cam, const Image& img, bool may_detect, std::vector<CameraHand>& out) {
        ++cam.frames;
        int active = 0;
        // Follow hands from last frame's landmarks (both crops at once when there are two).
        std::future<void> second;
        for (int i = 0; i < 2; ++i) {
            Track& t = cam.tracks[i];
            if (!t.active) continue;
            auto follow = [&cam, &img, &t, i] { t.lm = cam.models.landmarks(img, t.rect, i); };
            if (i == 0 && cam.tracks[1].active)
                second = std::async(std::launch::async, follow);
            else
                follow();
        }
        if (second.valid()) second.get();
        for (int i = 0; i < 2; ++i) {
            Track& t = cam.tracks[i];
            if (!t.active) continue;
            cam.landmark_ms += cam.models.slot_ms[i];
            ++cam.landmark_runs;
            t.active = t.lm.valid && t.lm.presence >= (t.seeded ? min_presence_ : keep_presence_);
            t.seeded = false;
            if (t.active) t.rect = rect_from_landmarks(t.lm);
        }
        // Two tracks on the same hand: keep the more confident one.
        Track& a = cam.tracks[0];
        Track& b = cam.tracks[1];
        if (a.active && b.active && std::hypot(a.rect.cx - b.rect.cx, a.rect.cy - b.rect.cy) < 0.4f * std::max(a.rect.size, b.rect.size))
            (a.lm.presence >= b.lm.presence ? b : a).active = false;
        for (const Track& t : cam.tracks) active += t.active;
        // Look for new hands: every frame when none is followed, else every few frames. The image is turned a
        // quarter more each time (hands at the slam cameras' odd angles are often only found turned).
        bool look = may_detect && active < 2 && (active == 0 || cam.frames % detect_every_ == 0);
        if (look) {
            std::vector<HandRect> finds;
            for (const Palm& p : cam.models.detect_palms(img, cam.turn, min_palm_)) finds.push_back(rect_from_palm(p));
            cam.detect_ms += cam.models.last_detect_ms;
            cam.turn = (cam.turn + 1) % 4;
            ++cam.detect_runs;
            for (const HandRect& r : finds) {
                Track* slot = !cam.tracks[0].active ? &cam.tracks[0] : (!cam.tracks[1].active ? &cam.tracks[1] : nullptr);
                if (!slot) break;
                bool known = false;  // already followed?
                for (const Track& t : cam.tracks)
                    if (t.active && std::hypot(t.rect.cx - r.cx, t.rect.cy - r.cy) < 0.5f * std::max(t.rect.size, r.size) * 0.5f)
                        known = true;
                if (known) continue;
                if (remembered_false(cam, r)) continue;
                HandLandmarks lm = cam.models.landmarks(img, r);
                cam.landmark_ms += cam.models.last_landmark_ms;
                ++cam.landmark_runs;
                if (!lm.valid || lm.presence < min_presence_) {
                    remember_false(cam, r);
                    continue;
                }
                slot->active = true;
                slot->lm = lm;
                slot->rect = rect_from_landmarks(lm);
            }
        }
        // To 3D views.
        std::vector<const HandLandmarks*> seen;
        for (const Track& t : cam.tracks)
            if (t.active) seen.push_back(&t.lm);
        for (const HandLandmarks* lmp : seen) {
            const HandLandmarks& lm = *lmp;
            CameraHand v;
            v.camera = cam.index;
            v.right = lm.is_right();
            v.right_score = lm.right_score;
            v.presence = lm.presence;
            v.origin = cam.head_from_camera.position;
            const Quat& R = cam.head_from_camera.orientation;
            for (int j = 0; j < kMpJoints; ++j) v.rays[j] = rotate(R, cam.kb4.unproject(lm.px[2 * j], lm.px[2 * j + 1]));
            // The metric shape is in image axes at the hand: build that local frame from the lens model.
            float cx = lm.px[18], cy = lm.px[19];  // middle-finger base
            Vec3 z = cam.kb4.unproject(cx, cy);
            Vec3 xr = cam.kb4.unproject(cx + 2.0f, cy);
            Vec3 x = normalize(xr - z * dot(xr, z), {1, 0, 0});
            Vec3 y = cross(z, x);
            for (int j = 0; j < kMpJoints; ++j) {
                Vec3 w = lm.world[j];
                v.shape[j] = rotate(R, x * w.x + y * w.y + z * w.z);
            }
            out.push_back(v);
        }
    }

    void report(const BackendInput& in) {
        auto now = Clock::now();
        if (std::chrono::duration<double>(now - last_log_).count() > 2.0) {
            std::string line;
            for (auto& c : cams_) {
                char b[400];
                auto st = [](const Track& t) -> std::string {
                    if (!t.active) return "-";
                    char s[16];
                    std::snprintf(s, sizeof(s), "%s%.2f", t.lm.is_right() ? "R" : "L", t.lm.presence);
                    return s;
                };
                std::string a = st(c->tracks[0]), bb = st(c->tracks[1]);
                std::snprintf(b, sizeof(b), " %s: %s %s (search %.1f ms x%d, landmarks %.1f ms x%d, handoffs %d%s)", c->name.c_str(),
                              a.c_str(), bb.c_str(), c->detect_runs ? c->detect_ms / c->detect_runs : 0.0, c->detect_runs,
                              c->landmark_runs ? c->landmark_ms / c->landmark_runs : 0.0, c->landmark_runs, c->seeds,
                              c->false_skipped ? (", " + std::to_string(c->false_skipped) + " known non-hands skipped").c_str() : "");
                line += b;
                c->false_skipped = 0;
                c->detect_ms = c->landmark_ms = 0;
                c->detect_runs = c->landmark_runs = c->seeds = 0;
            }
            std::string hands;
            for (auto& h : last_hands_) {
                char b[120];
                std::snprintf(b, sizeof(b), " %s hand %d cam(s) wrist (%+.2f %+.2f %+.2f)", h.right ? "right" : "left", h.cameras,
                              h.joints[0].x, h.joints[0].y, h.joints[0].z);
                hands += b;
            }
            std::printf("framehands-tracker: mediapipe:%s |%s\n", line.c_str(), hands.empty() ? " no hands" : hands.c_str());
            std::fflush(stdout);
            last_log_ = now;
        }
        if (!debug_dir_.empty() && std::chrono::duration<double>(now - last_debug_).count() > debug_every_s_) {
            write_debug(in);
            last_debug_ = now;
        }
    }

    // One PNG: every camera at half size (or 320 wide), landmarks drawn; plus the raw frames for offline work.
    void write_debug(const BackendInput& in) {
        std::time_t tt = std::time(nullptr);
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "%H%M%S", std::localtime(&tt));
        for (auto& c : cams_) {
            const CameraFrame* f = nullptr;
            for (auto& fr : in.frames)
                if (fr.camera_index == c->index) f = &fr;
            if (!f) continue;
            std::vector<uint8_t> img(static_cast<size_t>(f->width) * f->height);
            for (int y = 0; y < f->height; ++y)
                std::copy(f->data + static_cast<size_t>(y) * f->stride, f->data + static_cast<size_t>(y) * f->stride + f->width,
                          img.begin() + static_cast<size_t>(y) * f->width);
            std::string base = debug_dir_ + "/mp_" + stamp + "_" + c->name + "_" + std::to_string(f->width) + "x" +
                               std::to_string(f->height);
            if (FILE* fp = std::fopen((base + ".raw").c_str(), "wb")) {
                std::fwrite(img.data(), 1, img.size(), fp);
                std::fclose(fp);
            }
            for (const Track& t : c->tracks) {
                if (!t.active) continue;
                for (int j = 0; j < kMpJoints; ++j) {
                    int x = static_cast<int>(t.lm.px[2 * j]), y = static_cast<int>(t.lm.px[2 * j + 1]);
                    for (int dy = -3; dy <= 3; ++dy)
                        for (int dx = -3; dx <= 3; ++dx)
                            if (x + dx >= 0 && x + dx < f->width && y + dy >= 0 && y + dy < f->height)
                                img[static_cast<size_t>(y + dy) * f->width + x + dx] = 255;
                }
            }
            fht::png::write_png((base + ".png").c_str(), img.data(), f->width, f->height, 1);
        }
    }

    std::vector<std::unique_ptr<Cam>> cams_;
    std::vector<Hand3D> last_hands_;
    float min_palm_ = 0.25f, min_presence_ = 0.5f, keep_presence_ = 0.4f;
    int detect_every_ = 3;
    double idle_after_s_ = 5, idle_search_ms_ = 100, held_search_ms_ = 500;
    Clock::time_point last_hand_ = Clock::now(), last_idle_search_{};

    bool idle_logged_ = false;
    int detect_per_frame_ = 1;

    double false_find_s_ = 0.0;
    bool head_ok_ = false;
    Vec3 head_pos_{};
    size_t next_detect_ = 0;
    int64_t last_seen_ns_[2] = {0, 0};
    Vec3 last_wrist_[2] = {};
    std::string debug_dir_;
    double debug_every_s_ = 3;
    Clock::time_point last_log_, last_debug_;
};

}  // namespace

std::unique_ptr<Backend> make_mediapipe_backend() { return std::make_unique<MediaPipeBackend>(); }

}  // namespace fht
