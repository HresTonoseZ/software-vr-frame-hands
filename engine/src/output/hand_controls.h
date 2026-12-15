// FrameHands' own gestures (gesture_set = framehands, the default), in place of UmeFrame's pinch-everything set:
//   - two pointers: SteamVR's own head pointer (a dot where you look; the default) or the right hand's laser. The
//     right hand's gun (fist, index and thumb out), held, switches: to the head, a press of the headset's side button
//     (as the button itself does); to the hand, a press of its pinch (the compositor's "switch the laser here");
//   - the right hand's pinch, let go quickly, clicks; held (pinch_hold_ms), holds the click down until let go (a
//     drag) (head: the side button; hand: the hand's pinch);
//   - while the right pinch holds, the left pinch held is a second hold (the left hand's gesture_hold: an app turns
//     and moves what the right hand carries with it);
//   - two-pose gestures, each starting with the open palm towards you: left hand, then a fist: opens the dashboard (with the side button, so the head
//     pointer comes with it, as with the button) or closes it (the left system button: the controller's Steam
//     button); left hand, then the OK sign: passthrough;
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
    bool gun = false;             // pointer_gun: the gun switches head pointer / hand laser (off: the head pointer only)
    int gun_hold_ms = 400;        // the gun held this long switches
    int click_ms = 100;           // a pinch's click lasts this long
    int pinch_hold_ms = 300;      // a pinch held this long holds the click (let go sooner: a click)
    int left_hold_ms = 100;       // the left pinch held this long (while the right holds) is the second hold
    // Two-pose gestures: first the open palm towards you (held seq_arm_ms), then within seq_window_ms the second pose
    // (held seq_pose_ms; a fist facing you within seq_facing_deg).
    int seq_arm_ms = 200, seq_window_ms = 1200, seq_pose_ms = 150;
    float seq_facing_deg = 60;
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

    bool pointer() const { return head_mode_; }  // the head pointer (else the right hand's laser), as far as we know
    bool head_pointer_on() const { return s_.enabled && head_mode_; }  // wire::kHeadPointer
    bool dashboard_toggle() const { return dash_toggle_; }  // the left fist: wire::kDashboardToggle
    bool holding() const { return grab_; }       // the held pinch holds the button
    bool clicking() const { return clicking_; }  // the pinch's click is on (wire::kGestureClick)
    // While the right hand holds, the left pinch held is a hold too: the left hand's wire::kGestureHold, for an app to
    // turn and move what the right hand carries. The left sequences wait meanwhile.
    bool left_holding() const { return lhold_; }
    // Press the headset's side button now (wire::kHeadButton), or only if the dashboard is open (kHeadButtonDash).
    bool head_button() const { return head_button_; }
    bool head_button_dash() const { return head_button_dash_; }
    std::vector<const char*> notes;              // what started this frame, for the tracker's log

private:
    bool gun(const HandState& h) const;
    bool fist(const HandState& h, bool held) const;
    bool faces(const HandState& h) const;
    void arm(int side, const HandState& h, int64_t t);
    bool armed(int side, int64_t t) const { return t < seq_[side].armed_until; }
    struct Seq {
        int64_t palm_from = 0, armed_until = 0;
    };
    Seq seq_[2];
    HandControlSettings s_;
    bool head_mode_ = true, dash_toggle_ = false, head_button_ = false, head_button_dash_ = false;
    int64_t head_until_ = 0, laser_back_until_ = 0;
    bool gun_ = false, gun_spent_ = false;
    int64_t gun_from_ = 0;
    bool fist_ = false, grab_ = false;
    int64_t fist_from_ = 0;
    bool pinching_ = false, pinch_spoilt_ = false;
    int64_t pinch_from_ = 0, click_until_ = 0;
    bool clicking_ = false;
    bool lhold_ = false;
    int64_t lpinch_from_ = 0;
    bool lfist_ = false;
    int64_t lfist_from_ = 0, system_until_ = 0;
    bool ok_ = false;
    int64_t ok_from_ = 0, passthrough_until_ = 0;
    int64_t palms_from_ = 0;
    bool recentering_ = false;
};

}  // namespace fht
