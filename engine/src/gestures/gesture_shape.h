// A hand shape you can record and have recognised: how straight each finger is, which fingertips the thumb touches
// and, for two hands, which fingertips of one hand touch which of the other. Static shapes only (held still), so the
// same numbers work at any tracking rate. Used for the sleep gesture (user/gestures/sleep.txt), by the tracker that
// records and recognises it, and by the window that draws it.
#pragma once
#include <array>
#include <cstdint>
#include <string>

#include "fht/hand.h"

namespace fht {

// Fingers: 0 thumb, 1 index, 2 middle, 3 ring, 4 little.
struct HandShape {
    std::array<float, 5> straight{1, 1, 1, 1, 1};    // chord / bone length: 1 straight, about 0.4 curled
    std::array<int8_t, 4> thumb_touch{0, 0, 0, 0};   // thumb tip on index..little tip: 1 yes, 0 no, -1 either
};

struct GestureShape {
    int hands = 0;            // 0 = none (invalid), 1 = either hand, 2 = both
    HandShape hand[2];        // hands == 1: hand[0]; hands == 2: [0] left, [1] right
    int8_t cross[5][5]{};     // hands == 2: left fingertip i on right fingertip j: 1 yes, 0 no, -1 either
};

// Thresholds (meters): touching under the first, apart over the second, unsure in between.
constexpr float kThumbTouchM = 0.025f, kThumbApartM = 0.040f;
constexpr float kCrossTouchM = 0.035f, kCrossApartM = 0.060f;

float finger_straightness(const HandState& h, int finger);
HandShape measure_hand(const HandState& h);
// The shape the hands make now (hands = 1: `a` only). Touches are 1 / 0 / -1 by the thresholds above.
GestureShape measure_gesture(int hands, const HandState& a, const HandState& b = {});

// The built-in sleep gesture, for drawing it: the two-hand triangle (thumb on thumb, index on index, other fingers
// straight). It is recognised by SleepGesture::triangle, which is looser about the thumbs.
GestureShape triangle_shape();

// Does the hand / do the hands make this shape now? (Tracked hands; finger straightness within `tol`, touches as
// recorded with some slack.) One-hand shapes match either hand.
bool hand_matches(const HandShape& want, const HandState& h, float tol = 0.15f);
bool gesture_matches(const GestureShape& want, const HandState& left, const HandState& right, float tol = 0.15f);

// Why this shape is a bad gesture (too close to a hand at rest, a fist, an open hand, pointing or the pinch that
// clicks), or "" if it is fine.
std::string too_common(const GestureShape& g);

// Records a shape from the cameras: waits for the hands, then for them to hold one shape still for hold_ms, and
// averages it. Feed it every tracked frame while active().
class GestureRecorder {
public:
    enum class State { Idle, Waiting, OnlyOne, Holding, Done, Failed };
    void start(int hands, int64_t t_ns);
    void cancel() { state_ = State::Idle; }
    void update(int64_t t_ns, const HandState& left, const HandState& right);
    bool active() const { return state_ == State::Waiting || state_ == State::OnlyOne || state_ == State::Holding; }
    State state() const { return state_; }
    int hands() const { return hands_; }
    int percent() const { return percent_; }
    const GestureShape& now() const { return now_; }        // the shape this frame (hands = 0: none)
    const GestureShape& result() const { return result_; }  // Done
    const std::string& why() const { return why_; }         // Failed
    // For the window: "waiting", "only-one", "holding 40", "done", "failed <why>", then the shape (now, or the result).
    std::string progress_text() const;

    int hold_ms = 1500, timeout_ms = 30000;

private:
    struct Raw {
        float straight[2][5]{};
        float thumb_d[2][4]{};
        float cross_d[5][5]{};
    };
    static Raw raw(int hands, const HandState& a, const HandState& b);
    State state_ = State::Idle;
    int hands_ = 0, percent_ = 0;
    int64_t started_ = 0, from_ = 0;
    Raw anchor_{}, sum_{};
    int frames_ = 0;
    GestureShape now_, result_;
    std::string why_;
};

// "key = value" text (as in handtracking.conf), and back. parse returns hands = 0 on bad text.
std::string gesture_to_text(const GestureShape& g);
GestureShape gesture_from_text(const std::string& text);

}  // namespace fht
