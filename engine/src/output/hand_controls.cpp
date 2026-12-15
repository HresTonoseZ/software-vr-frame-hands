#include "output/hand_controls.h"

#include <cmath>

#include "gestures/gesture_shape.h"
#include "gestures/gestures.h"

namespace fht {

HandControlSettings HandControlSettings::from(const Config& c) {
    HandControlSettings s;
    s.enabled = c.get_string("gesture_set", "framehands") == "framehands";
    s.gun_hold_ms = c.get_int("pointer_gun_hold_ms", s.gun_hold_ms);
    s.click_ms = c.get_int("pinch_click_ms", s.click_ms);
    s.pinch_max_ms = c.get_int("pinch_click_max_ms", s.pinch_max_ms);
    s.fist_hold_ms = c.get_int("fist_hold_ms", s.fist_hold_ms);
    s.ok_hold_ms = c.get_int("ok_passthrough_hold_ms", s.ok_hold_ms);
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

bool HandControls::fist(const HandState& h) const {
    return h.tracked && finger_straightness(h, 1) < (fist_ ? 0.8f : 0.7f) &&
           DashboardGesture::openness(h) < (fist_ ? 0.45f : 0.3f) && thumb_out_m(h) < (fist_ ? 0.06f : 0.05f);
}

void HandControls::apply(HandFrame& l, HandFrame& r, bool room_valid, const Pose& room_head, int64_t t) {
    notes.clear();
    if (!s_.enabled) {
        pointer_ = grab_ = false;
        return;
    }
    const bool right_pinch = r.hand.tracked && (r.buttons & wire::kIndexPinch) != 0;
    for (HandFrame* f : {&l, &r}) {
        f->buttons = 0;
        f->gestures = 0;
        f->grip = 0;
        for (float& v : f->pinch) v = 0;
    }
    const Pose head = room_valid ? room_head : Pose{};
    const HandState& rh = r.hand;

    // The gun (right hand: fist, index and thumb out), held: the pointer on or off.
    {
        const bool g = gun(rh);
        if (g && !gun_) gun_from_ = t;
        if (!g) gun_spent_ = false;
        gun_ = g;
        if (g && !gun_spent_ && t - gun_from_ >= int64_t(s_.gun_hold_ms) * 1000000) {
            gun_spent_ = true;
            pointer_on_ = !pointer_on_;
            notes.push_back(pointer_on_ ? "pointer on (gun)" : "pointer off (gun)");
        }
    }
    pointer_ = pointer_on_ && rh.tracked;

    // The fist (thumb over the curled fingers), held a moment while the pointer is on: the button held, with the
    // hand's turn and movement since (where it points still follows your head).
    const Pose palm = head * rh.joints[static_cast<int>(Joint::Palm)].pose;  // room
    {
        const bool f = pointer_ && fist(rh);
        if (f && !fist_) fist_from_ = t;
        fist_ = f;
        const bool was = grab_;
        grab_ = f && (grab_ || t - fist_from_ >= int64_t(s_.fist_hold_ms) * 1000000);
        if (grab_ && !was) {
            grab_palm_ = palm;
            notes.push_back("hold (fist)");
        }
    }

    // The pinch: a click on letting go (a short pinch, not part of a fist), where the pointer is.
    {
        if (right_pinch && !pinching_) {
            pinching_ = true;
            pinch_from_ = t;
            pinch_spoilt_ = !pointer_ || fist_ || gun_;
        }
        if (pinching_) pinch_spoilt_ = pinch_spoilt_ || fist_ || grab_ || !pointer_;
        if (!right_pinch && pinching_) {
            pinching_ = false;
            if (!pinch_spoilt_ && t - pinch_from_ <= int64_t(s_.pinch_max_ms) * 1000000) {
                click_until_ = t + int64_t(s_.click_ms) * 1000000;
                notes.push_back("click (right pinch)");
            }
        }
    }

    if (rh.tracked) {
        Pose aim;  // in the room (or the head)
        if (grab_) {
            // From your eyes where you look, plus the fist's turn and movement since it closed.
            aim.orientation = palm.orientation * conjugate(grab_palm_.orientation) * head.orientation;
            aim.position = head.position + (palm.position - grab_palm_.position);
        } else if (pointer_) {
            aim = head;
        } else {
            // No pointer: the laser points at the floor from the wrist, so it lands on nothing.
            const float h = std::sqrt(0.5f);
            aim.position = transform(head, rh.pos(Joint::Wrist));
            aim.orientation = Quat{h, -h, 0, 0};
        }
        r.aim = inverse(head) * aim;
    }
    if (grab_ || (t < click_until_ && rh.tracked)) {
        r.buttons |= wire::kIndexPinch;
        r.pinch[0] = 1.0f;
    }

    // The left hand's OK sign: thumb on index, middle, ring and little straight. Held: passthrough, once.
    {
        bool ok = false;
        if (l.hand.tracked) {
            const float d = distance(l.hand.pos(Joint::ThumbTip), l.hand.pos(Joint::IndexTip));
            const bool straight = finger_straightness(l.hand, 2) > 0.85f && finger_straightness(l.hand, 3) > 0.85f &&
                                  finger_straightness(l.hand, 4) > 0.8f;
            ok = straight && d < (ok_ ? s_.ok_apart_m : s_.ok_touch_m);
        }
        if (ok && !ok_) ok_from_ = t;
        if (!ok) ok_spent_ = false;
        ok_ = ok;
        if (ok && !ok_spent_ && t - ok_from_ >= int64_t(s_.ok_hold_ms) * 1000000) {
            ok_spent_ = true;
            passthrough_until_ = t + 200'000'000;
            notes.push_back("passthrough (left OK sign)");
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
