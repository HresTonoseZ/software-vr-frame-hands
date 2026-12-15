#include "output/hand_controls.h"

#include <cmath>

#include "gestures/gesture_shape.h"
#include "gestures/gestures.h"

namespace fht {

HandControlSettings HandControlSettings::from(const Config& c) {
    HandControlSettings s;
    s.enabled = c.get_string("gesture_set", "framehands") == "framehands";
    s.raise_on_m = static_cast<float>(c.get_double("pointer_raise_m", s.raise_on_m));
    s.raise_off_m = s.raise_on_m + 0.10f;
    s.ok_hold_ms = c.get_int("ok_passthrough_hold_ms", s.ok_hold_ms);
    s.recenter_hold_ms = c.get_int("palms_recenter_hold_ms", s.recenter_hold_ms);
    s.palm_angle_deg = static_cast<float>(c.get_double("palms_recenter_angle_deg", s.palm_angle_deg));
    return s;
}

bool HandControls::raised(int side, const HandFrame& f, bool room_valid, const Pose& room_head) {
    if (!f.hand.tracked) return raised_[side] = false;
    const Vec3 w = f.hand.pos(Joint::Wrist);  // head-relative
    // Below the eyes: in the room when the head pose is known (looking down doesn't raise a hand), else in the head.
    const float below = room_valid ? room_head.position.y - transform(room_head, w).y : -w.y;
    raised_[side] = below < (raised_[side] ? s_.raise_off_m : s_.raise_on_m);
    return raised_[side];
}

void HandControls::apply(HandFrame& l, HandFrame& r, bool room_valid, const Pose& room_head, int64_t t) {
    notes.clear();
    if (!s_.enabled) {
        pointer_ = click_ = false;
        return;
    }
    const bool right_pinch = r.hand.tracked && (r.buttons & wire::kIndexPinch) != 0;
    const float right_value = r.pinch[0];
    for (HandFrame* f : {&l, &r}) {
        f->buttons = 0;
        f->gestures = 0;
        f->grip = 0;
        for (float& v : f->pinch) v = 0;
    }
    const Pose head = room_valid ? room_head : Pose{};

    // The pointer: where the headset looks, while a hand is raised (or a click is held). On the right hand's laser.
    const bool up = raised(0, l, room_valid, room_head) | raised(1, r, room_valid, room_head);
    const bool was_click = click_;
    click_ = right_pinch && (click_ || up);  // a click starts only with the pointer shown; held, it stays
    pointer_ = r.hand.tracked && (up || click_);
    const Quat hand_turn = (head * r.hand.joints[static_cast<int>(Joint::Palm)].pose).orientation;
    if (click_ && !was_click) {
        drag_gaze_ = head.orientation;
        drag_hand_ = hand_turn;
        notes.push_back("click (right pinch)");
    }
    if (r.hand.tracked) {
        Pose aim;  // in the room (or the head)
        if (click_) {
            // Held: the gaze at the click's start, turned as the pinching hand has turned since.
            aim.position = head.position;
            aim.orientation = hand_turn * conjugate(drag_hand_) * drag_gaze_;
        } else if (pointer_) {
            aim = head;
        } else {
            // No pointer: the laser points at the floor from the wrist, so it lands on nothing.
            const float h = std::sqrt(0.5f);
            aim.position = transform(head, r.hand.pos(Joint::Wrist));
            aim.orientation = Quat{h, -h, 0, 0};
        }
        r.aim = inverse(head) * aim;
    }
    if (click_) {
        r.buttons |= wire::kIndexPinch;
        r.pinch[0] = 1.0f;
    } else if (pointer_) {
        r.pinch[0] = right_value < 1.0f ? right_value : 0.1f;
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
