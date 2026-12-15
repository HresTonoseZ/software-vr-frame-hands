#include "gestures/gesture_shape.h"

namespace fht {

float finger_straightness(const HandState& h, int finger) {
    static constexpr Joint kFirst[5] = {Joint::ThumbMetacarpal, Joint::IndexProximal, Joint::MiddleProximal,
                                        Joint::RingProximal, Joint::LittleProximal};
    const int p = static_cast<int>(kFirst[finger]);
    const Vec3& a = h.joints[p].pose.position;
    const Vec3& b = h.joints[p + 1].pose.position;
    const Vec3& c = h.joints[p + 2].pose.position;
    const Vec3& d = h.joints[p + 3].pose.position;
    const float bones = distance(a, b) + distance(b, c) + distance(c, d);
    return bones > 1e-5f ? distance(a, d) / bones : 0.0f;
}

GestureShape triangle_shape() {
    GestureShape g;
    g.hands = 2;
    for (HandShape& h : g.hand) h.straight = {0.95f, 0.97f, 0.97f, 0.97f, 0.97f};
    g.cross[0][0] = 1;
    g.cross[1][1] = 1;
    return g;
}

GestureShape open_hands_shape() {
    GestureShape g;
    g.hands = 2;
    for (HandShape& h : g.hand) h.straight = {0.95f, 0.97f, 0.97f, 0.97f, 0.97f};
    return g;
}

GestureShape ok_shape() {
    GestureShape g;
    g.hands = 1;
    g.hand[0].straight = {0.8f, 0.55f, 0.97f, 0.97f, 0.97f};
    g.hand[0].thumb_touch[0] = 1;
    return g;
}

GestureShape palm_shape() {
    GestureShape g;
    g.hands = 1;
    g.hand[0].straight = {0.95f, 0.97f, 0.97f, 0.97f, 0.97f};
    return g;
}

GestureShape gun_shape() {
    GestureShape g;
    g.hands = 1;
    g.hand[0].straight = {0.97f, 0.97f, 0.42f, 0.42f, 0.42f};
    return g;
}

GestureShape fist_shape() {
    GestureShape g;
    g.hands = 1;
    g.hand[0].straight = {0.6f, 0.42f, 0.42f, 0.42f, 0.42f};
    return g;
}

GestureShape pinch_shape() {
    GestureShape g;
    g.hands = 1;
    g.hand[0].straight = {0.8f, 0.8f, 0.72f, 0.68f, 0.66f};
    g.hand[0].thumb_touch[0] = 1;
    return g;
}

}  // namespace fht
