// FrameHands' own gestures (gesture_set = framehands, the default), in place of UmeFrame's pinch-everything set:
//   - a raised hand shows a pointer where the headset looks (the right hand's laser comes from your eyes);
//   - the right hand's pinch clicks there; held, it holds the button, and turning the pinching hand turns the
//     pointer (its position, nearer or further, doesn't count);
//   - the left hand's OK sign (thumb on index, the other fingers straight) toggles passthrough;
//   - both open hands with the palms towards you, held, recenter (SteamVR's recenter long press);
//   - (the triangle puts tracking to sleep: SleepGesture, in the tracker.)
// Everything else (other pinches, grip, thumb taps and swipes, the dashboard gesture) is left out.
#pragma once
#include <cstdint>
#include <vector>

#include "common/config.h"
#include "output/packet.h"

namespace fht {

struct HandControlSettings {
    bool enabled = true;          // gesture_set = framehands
    float raise_on_m = 0.20f;     // a hand is raised with its wrist less than this below the eyes...
    float raise_off_m = 0.30f;    // ... and lowered again more than this below
    int ok_hold_ms = 400;         // the OK sign held this long toggles passthrough
    float ok_touch_m = 0.025f, ok_apart_m = 0.040f;  // thumb to index tip: the OK sign starts / ends
    int recenter_hold_ms = 300;   // both palms held this long press recenter (SteamVR then wants 1 s more)
    float palm_angle_deg = 40;    // palms facing your eyes within this
    static HandControlSettings from(const Config& c);
};

class HandControls {
public:
    explicit HandControls(HandControlSettings s = {}) : s_(s) {}
    void set_settings(HandControlSettings s) { s_ = s; }
    // left / right: what HandProcessor made of this frame (joints and aim head-relative). Rewrites their input:
    // buttons, gestures, pinch, grip and the right hand's aim. room_head: the head in the room (valid = false: work
    // head-relative). t: camera time.
    void apply(HandFrame& left, HandFrame& right, bool room_valid, const Pose& room_head, int64_t t);

    bool pointer() const { return pointer_; }   // the pointer is shown (a hand raised, or a held click)
    std::vector<const char*> notes;              // what started this frame, for the tracker's log

private:
    bool raised(int side, const HandFrame& f, bool room_valid, const Pose& room_head);
    HandControlSettings s_;
    bool raised_[2] = {false, false};
    bool pointer_ = false;
    bool click_ = false;              // the right hand's click is down
    Quat drag_gaze_{}, drag_hand_{};  // at the click's start: the gaze and the pinching hand's turn (room)
    bool ok_ = false, ok_spent_ = false;
    int64_t ok_from_ = 0, passthrough_until_ = 0;
    int64_t palms_from_ = 0;
    bool recentering_ = false;
};

}  // namespace fht
