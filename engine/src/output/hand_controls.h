// FrameHands' own gestures (gesture_set = framehands, the default), in place of UmeFrame's pinch-everything set:
//   - two pointers: SteamVR's own head pointer (a dot where you look; the default) or the right hand's laser. The
//     right hand's gun (fist, index and thumb out), held, switches: to the head, a press of the headset's side button
//     (as the button itself does); to the hand, a press of its pinch (the compositor's "switch the laser here");
//   - the right hand's pinch, let go, clicks (head: the side button; hand: the hand's pinch; only a click);
//   - the right hand's fist holds it down (a drag: by the head, or the hand's laser with its turn and distance);
//   - the left hand's fist opens the dashboard (with the side button, so the head pointer comes with it, as with the
//     button) or closes it (the left hand's system button: the controller's Steam button);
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
    bool gun = false;             // pointer_gun: the gun switches head pointer / hand laser (off: the head pointer only)
    int gun_hold_ms = 400;        // the gun held this long switches
    int click_ms = 100;           // a pinch's click lasts this long
    int pinch_max_ms = 800;       // a pinch held longer isn't a click
    int fist_hold_ms = 150;       // the fist held this long holds the button
    int left_fist_hold_ms = 400;  // the left fist held this long opens or closes the dashboard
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

    bool pointer() const { return head_mode_; }  // the head pointer (else the right hand's laser), as far as we know
    bool dashboard_toggle() const { return dash_toggle_; }  // the left fist: wire::kDashboardToggle
    bool holding() const { return grab_; }       // the fist holds the button
    bool clicking() const { return clicking_; }  // the pinch's click is on (wire::kGestureClick)
    // Press the headset's side button now (wire::kHeadButton), or only if the dashboard is open (kHeadButtonDash).
    bool head_button() const { return head_button_; }
    bool head_button_dash() const { return head_button_dash_; }
    std::vector<const char*> notes;              // what started this frame, for the tracker's log

private:
    bool gun(const HandState& h) const;
    bool fist(const HandState& h, bool held) const;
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
    bool lfist_ = false, lfist_spent_ = false;
    int64_t lfist_from_ = 0, system_until_ = 0;
    bool ok_ = false, ok_spent_ = false;
    int64_t ok_from_ = 0, passthrough_until_ = 0;
    int64_t palms_from_ = 0;
    bool recentering_ = false;
};

}  // namespace fht
