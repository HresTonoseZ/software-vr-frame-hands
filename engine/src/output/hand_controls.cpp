#include "output/hand_controls.h"

#include <cmath>

#include "gestures/gesture_shape.h"
#include "gestures/gestures.h"

namespace fht {

HandControlSettings HandControlSettings::from(const Config& c) {
    HandControlSettings s;
    s.enabled = c.get_string("gesture_set", "framehands") == "framehands";
    s.gun = c.get_bool("pointer_gun", s.gun);
    s.gun_hold_ms = c.get_int("pointer_gun_hold_ms", s.gun_hold_ms);
    s.click_ms = c.get_int("pinch_click_ms", s.click_ms);
    s.pinch_max_ms = c.get_int("pinch_click_max_ms", s.pinch_max_ms);
    s.seq_arm_ms = c.get_int("sequence_palm_ms", s.seq_arm_ms);
    s.seq_window_ms = c.get_int("sequence_window_ms", s.seq_window_ms);
    s.seq_pose_ms = c.get_int("sequence_pose_ms", s.seq_pose_ms);
    s.seq_facing_deg = static_cast<float>(c.get_double("sequence_facing_deg", s.seq_facing_deg));
    s.recenter_hold_ms = c.get_int("palms_recenter_hold_ms", s.recenter_hold_ms);
    s.palm_angle_deg = static_cast<float>(c.get_double("palms_recenter_angle_deg", s.palm_angle_deg));
    return s;
}

namespace {

// Middle, ring and little curled (DashboardGesture::openness near 0), and where the thumb is: a gun's thumb stands
// up, away from the index; a fist's lies over the fingers.
float thumb_out_m(const HandState& h) { return distance(h.pos(Joint::ThumbTip), h.pos(Joint::IndexIntermediate)); }

}  // namespace

bool HandControls::gun(const HandState& h) const {
    return h.tracked && finger_straightness(h, 1) > (gun_ ? 0.8f : 0.88f) &&
           DashboardGesture::openness(h) < (gun_ ? 0.4f : 0.3f) && thumb_out_m(h) > (gun_ ? 0.045f : 0.055f);
}

bool HandControls::fist(const HandState& h, bool held) const {
    return h.tracked && finger_straightness(h, 1) < (held ? 0.8f : 0.7f) &&
           DashboardGesture::openness(h) < (held ? 0.45f : 0.3f) && thumb_out_m(h) < (held ? 0.06f : 0.05f);
}

// An open hand with the palm towards your eyes.
static bool open_palm(const HandState& h, float angle_deg) {
    return h.tracked && DashboardGesture::palm_faces(h, Pose{}, angle_deg) && DashboardGesture::openness(h) >= 0.8f &&
           finger_straightness(h, 1) > 0.85f;
}

bool HandControls::faces(const HandState& h) const { return DashboardGesture::palm_faces(h, Pose{}, s_.seq_facing_deg); }

// The first pose of a sequence: the open palm towards you, held seq_arm_ms, arms the hand until seq_window_ms after
// it was last shown.
void HandControls::arm(int side, const HandState& h, int64_t t) {
    Seq& q = seq_[side];
    if (!open_palm(h, s_.palm_angle_deg)) {
        q.palm_from = 0;
        return;
    }
    if (!q.palm_from) q.palm_from = t;
    if (t - q.palm_from >= int64_t(s_.seq_arm_ms) * 1000000) {
        if (q.armed_until <= t) notes.push_back(side ? "right palm: armed" : "left palm: armed");
        q.armed_until = t + int64_t(s_.seq_window_ms) * 1000000;
    }
}

void HandControls::apply(HandFrame& l, HandFrame& r, bool room_valid, const Pose& room_head, int64_t t) {
    notes.clear();
    head_button_ = head_button_dash_ = dash_toggle_ = clicking_ = false;
    if (!s_.enabled) {
        grab_ = lhold_ = false;
        return;
    }
    const bool right_pinch = r.hand.tracked && (r.buttons & wire::kIndexPinch) != 0;
    const Pose hand_aim = r.aim;  // HandProcessor's pointer ray (head-relative)
    for (HandFrame* f : {&l, &r}) {
        f->buttons = 0;
        f->gestures = 0;
        f->grip = 0;
        for (float& v : f->pinch) v = 0;
    }
    const Pose head = room_valid ? room_head : Pose{};
    const HandState& rh = r.hand;
    auto ms = [](int v) { return int64_t(v) * 1000000; };

    // The gun (right hand: fist, index and thumb out), held: SteamVR's head pointer (the side button, as the button
    // itself does it) or the right hand's laser (a press of its pinch, which SteamVR's compositor takes as "switch
    // the laser here").
    {
        const bool g = s_.gun && gun(rh);
        if (!s_.gun) head_mode_ = true;
        if (g && !gun_) gun_from_ = t;
        if (!g) gun_spent_ = false;
        gun_ = g;
        if (g && !gun_spent_ && t - gun_from_ >= ms(s_.gun_hold_ms)) {
            gun_spent_ = true;
            head_mode_ = !head_mode_;
            if (head_mode_) head_until_ = t + ms(150);
            else laser_back_until_ = t + ms(150);
            notes.push_back(head_mode_ ? "head pointer (gun): side button" : "hand laser (gun): the right hand's pinch");
        }
    }
    if (t < head_until_) head_button_ = true;

    // Palm towards you, then a fist towards you (the second pose within seq_window_ms): the side button held down
    // while the fist lasts (a drag where you look). A fist alone does nothing (a pinch's curled fingers looked like one).
    arm(1, rh, t);
    {
        const bool f = fist(rh, fist_);
        if (f && !fist_) fist_from_ = t;
        fist_ = f;
        const bool was = grab_;
        if (!grab_ && f && armed(1, t) && faces(rh) && t - fist_from_ >= ms(s_.seq_pose_ms)) {
            grab_ = true;
            seq_[1].armed_until = 0;
        }
        grab_ = grab_ && f;
        if (grab_ && !was) notes.push_back(head_mode_ ? "hold (right palm, then fist): side button down" : "hold (right palm, then fist): hand pinch down");
    }

    // The pinch: a click on letting go (a short pinch, not part of a fist or the gun): a press of the side button.
    {
        if (right_pinch && !pinching_) {
            pinching_ = true;
            pinch_from_ = t;
            pinch_spoilt_ = fist_ || gun_;
        }
        if (pinching_) pinch_spoilt_ = pinch_spoilt_ || fist_ || grab_;
        if (!right_pinch && pinching_) {
            pinching_ = false;
            if (!pinch_spoilt_ && t - pinch_from_ <= ms(s_.pinch_max_ms)) {
                click_until_ = t + ms(s_.click_ms);
                notes.push_back(head_mode_ ? "click (right pinch): side button" : "click (right pinch): hand pinch");
            }
        }
    }
    clicking_ = t < click_until_;
    const bool press = grab_ || clicking_;
    if (press && head_mode_) head_button_dash_ = true;

    // The right hand's laser: its pointer ray when it's the pointer; else it points at the floor from the wrist, so
    // if SteamVR puts the laser on it anyway it lands on nothing.
    if (rh.tracked) {
        if (head_mode_) {
            const float h = std::sqrt(0.5f);
            Pose aim;
            aim.position = transform(head, rh.pos(Joint::Wrist));
            aim.orientation = Quat{h, -h, 0, 0};
            r.aim = inverse(head) * aim;
        } else {
            r.aim = hand_aim;
        }
        if (t < laser_back_until_ || (press && !head_mode_)) {
            r.buttons |= wire::kIndexPinch;
            r.pinch[0] = 1.0f;
        }
    }

    // The left hand: palm towards you, then (within seq_window_ms) a fist towards you: the dashboard opens (the side
    // button) or closes (the left system button; the driver picks); or then the OK sign: passthrough.
    arm(0, l.hand, t);
    {
        const bool f = fist(l.hand, lfist_);
        if (f && !lfist_) lfist_from_ = t;
        lfist_ = f;
        // While the right hand holds: the left fist towards you is a second hold (turning what the right carries),
        // and neither the dashboard nor passthrough can start.
        const bool was = lhold_;
        lhold_ = f && (lhold_ || (grab_ && faces(l.hand) && t - lfist_from_ >= ms(s_.seq_pose_ms)));
        if (lhold_ && !was) notes.push_back("left hold (left fist while the right holds)");
        if (grab_ || lhold_) seq_[0].armed_until = 0;
        if (f && armed(0, t) && faces(l.hand) && t - lfist_from_ >= ms(s_.seq_pose_ms)) {
            seq_[0].armed_until = 0;
            system_until_ = t + ms(150);
            notes.push_back("dashboard (left palm, then fist)");
        }
        dash_toggle_ = t < system_until_;
    }
    {
        bool ok = false;
        if (l.hand.tracked) {
            const float d = distance(l.hand.pos(Joint::ThumbTip), l.hand.pos(Joint::IndexTip));
            const bool straight = finger_straightness(l.hand, 2) > 0.85f && finger_straightness(l.hand, 3) > 0.85f &&
                                  finger_straightness(l.hand, 4) > 0.8f;
            ok = straight && d < (ok_ ? s_.ok_apart_m : s_.ok_touch_m);
        }
        if (ok && !ok_) ok_from_ = t;
        ok_ = ok;
        if (ok && armed(0, t) && t - ok_from_ >= ms(s_.seq_pose_ms)) {
            seq_[0].armed_until = 0;
            passthrough_until_ = t + 200'000'000;
            notes.push_back("passthrough (left palm, then OK)");
        }
        if (t < passthrough_until_ && l.hand.tracked) l.buttons |= wire::kPassthrough;
    }

    // Both open hands, palms towards you, apart: recenter (held; SteamVR recenters after its own 1 s long press).
    {
        bool palms = l.hand.tracked && r.hand.tracked;
        for (const HandFrame* f : {&l, &r})
            palms = palms && DashboardGesture::palm_faces(f->hand, Pose{}, s_.palm_angle_deg) &&
                    DashboardGesture::openness(f->hand) >= 0.8f && finger_straightness(f->hand, 1) > 0.85f;
        palms = palms && distance(l.hand.pos(Joint::IndexTip), r.hand.pos(Joint::IndexTip)) > 0.06f;
        if (!palms) palms_from_ = 0;
        else if (!palms_from_) palms_from_ = t;
        const bool hold = palms && t - palms_from_ >= int64_t(s_.recenter_hold_ms) * 1000000;
        if (hold && !recentering_) notes.push_back("recenter held (both palms towards you)");
        recentering_ = hold;
        if (hold) r.gestures |= wire::kRecenterHeld;
    }
}

}  // namespace fht
