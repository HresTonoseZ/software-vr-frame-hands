#include "gestures/gesture_shape.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <vector>

#include "common/config.h"

namespace fht {

namespace {

// First joint of each finger's three bones, and its tip.
constexpr Joint kFirst[5] = {Joint::ThumbMetacarpal, Joint::IndexProximal, Joint::MiddleProximal, Joint::RingProximal,
                             Joint::LittleProximal};
constexpr Joint kTip[5] = {Joint::ThumbTip, Joint::IndexTip, Joint::MiddleTip, Joint::RingTip, Joint::LittleTip};

int8_t touch_state(float d, float touch, float apart) { return d < touch ? 1 : d > apart ? 0 : -1; }

// A recorded touch against the distance now, with slack: a touch is still one a little past the threshold.
bool touch_ok(int8_t want, float d, float touch, float apart) {
    if (want == 1) return d < apart * 0.85f;
    if (want == 0) return d > touch;
    return true;
}

}  // namespace

float finger_straightness(const HandState& h, int finger) {
    const int p = static_cast<int>(kFirst[finger]);
    const Vec3& a = h.joints[p].pose.position;
    const Vec3& b = h.joints[p + 1].pose.position;
    const Vec3& c = h.joints[p + 2].pose.position;
    const Vec3& d = h.joints[p + 3].pose.position;
    const float bones = distance(a, b) + distance(b, c) + distance(c, d);
    return bones > 1e-5f ? distance(a, d) / bones : 0.0f;
}

HandShape measure_hand(const HandState& h) {
    HandShape s;
    for (int f = 0; f < 5; ++f) s.straight[f] = finger_straightness(h, f);
    for (int f = 1; f < 5; ++f)
        s.thumb_touch[f - 1] = touch_state(distance(h.pos(Joint::ThumbTip), h.pos(kTip[f])), kThumbTouchM, kThumbApartM);
    return s;
}

GestureShape measure_gesture(int hands, const HandState& a, const HandState& b) {
    GestureShape g;
    g.hands = hands;
    g.hand[0] = measure_hand(a);
    if (hands == 2) {
        g.hand[1] = measure_hand(b);
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 5; ++j)
                g.cross[i][j] = touch_state(distance(a.pos(kTip[i]), b.pos(kTip[j])), kCrossTouchM, kCrossApartM);
    }
    return g;
}

GestureShape triangle_shape() {
    GestureShape g;
    g.hands = 2;
    for (HandShape& h : g.hand) h.straight = {0.95f, 0.97f, 0.97f, 0.97f, 0.97f};
    g.cross[0][0] = 1;  // thumb on thumb
    g.cross[1][1] = 1;  // index on index
    return g;
}

bool hand_matches(const HandShape& want, const HandState& h, float tol) {
    if (!h.tracked) return false;
    for (int f = 0; f < 5; ++f)
        if (std::fabs(finger_straightness(h, f) - want.straight[f]) > tol) return false;
    for (int f = 1; f < 5; ++f)
        if (!touch_ok(want.thumb_touch[f - 1], distance(h.pos(Joint::ThumbTip), h.pos(kTip[f])), kThumbTouchM,
                      kThumbApartM))
            return false;
    return true;
}

bool gesture_matches(const GestureShape& want, const HandState& left, const HandState& right, float tol) {
    if (want.hands == 1) return hand_matches(want.hand[0], left, tol) || hand_matches(want.hand[0], right, tol);
    if (want.hands != 2 || !hand_matches(want.hand[0], left, tol) || !hand_matches(want.hand[1], right, tol)) return false;
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j)
            if (!touch_ok(want.cross[i][j], distance(left.pos(kTip[i]), right.pos(kTip[j])), kCrossTouchM, kCrossApartM))
                return false;
    return true;
}

namespace {

// What a hand does all day: these must not trigger anything.
struct Common {
    const char* name;
    float thumb;  // < 0: any thumb
    float fingers[4];
};
constexpr Common kCommon[] = {
    {"an open hand", -1, {0.97f, 0.97f, 0.97f, 0.97f}},
    {"a relaxed hand", -1, {0.85f, 0.85f, 0.85f, 0.85f}},
    {"a fist", 0.7f, {0.5f, 0.5f, 0.5f, 0.5f}},
    {"pointing", -1, {0.97f, 0.5f, 0.5f, 0.5f}},
};

// The everyday shape this hand is close to, or nullptr.
const char* common_like(const HandShape& h) {
    for (int f = 0; f < 4; ++f)
        if (h.thumb_touch[f] == 1) return f == 0 && h.thumb_touch[1] != 1 && h.thumb_touch[2] != 1 && h.thumb_touch[3] != 1
                                              ? "the pinch that clicks"
                                              : nullptr;
    for (const Common& c : kCommon) {
        bool near = c.thumb < 0 || std::fabs(h.straight[0] - c.thumb) < 0.2f;
        for (int f = 0; f < 4 && near; ++f) near = std::fabs(h.straight[f + 1] - c.fingers[f]) < 0.2f;
        if (near) return c.name;
    }
    return nullptr;
}

}  // namespace

std::string too_common(const GestureShape& g) {
    if (g.hands == 1) {
        const char* c = common_like(g.hand[0]);
        return c ? std::string("It looks too much like ") + c + ", so it would go off by itself. Try another one." : "";
    }
    if (g.hands != 2) return "No hand shape.";
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j)
            if (g.cross[i][j] == 1) return "";  // two hands touching: nothing does that by chance
    const char* a = common_like(g.hand[0]);
    const char* b = common_like(g.hand[1]);
    if (a && b)
        return std::string("Both hands look like everyday shapes (") + a + ", " + b +
               "), so it would go off by itself. Make a clear shape, or touch the hands together.";
    return "";
}

GestureRecorder::Raw GestureRecorder::raw(int hands, const HandState& a, const HandState& b) {
    Raw r;
    const HandState* hs[2] = {&a, &b};
    for (int k = 0; k < hands; ++k)
        for (int f = 0; f < 5; ++f) {
            r.straight[k][f] = finger_straightness(*hs[k], f);
            if (f) r.thumb_d[k][f - 1] = distance(hs[k]->pos(Joint::ThumbTip), hs[k]->pos(kTip[f]));
        }
    if (hands == 2)
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 5; ++j) r.cross_d[i][j] = distance(a.pos(kTip[i]), b.pos(kTip[j]));
    return r;
}

void GestureRecorder::start(int hands, int64_t t) {
    hands_ = hands == 2 ? 2 : 1;
    state_ = State::Waiting;
    started_ = t;
    from_ = 0;
    frames_ = 0;
    percent_ = 0;
    now_ = result_ = GestureShape{};
    why_.clear();
}

void GestureRecorder::update(int64_t t, const HandState& left, const HandState& right) {
    if (!active()) return;
    if (t - started_ > int64_t(timeout_ms) * 1000000) {
        state_ = State::Failed;
        why_ = from_ ? "The hands didn't hold still long enough. Hold the shape still for a moment."
                     : hands_ == 2 ? "Both hands weren't seen. Hold them in front of you, where the headset can see them."
                                   : "No hand was seen. Hold it in front of you, where the headset can see it.";
        return;
    }
    const int seen = int(left.tracked) + int(right.tracked);
    const HandState* a = &left;
    const HandState* b = &right;
    if (hands_ == 1 && !left.tracked) a = &right;
    if (seen < hands_ || (hands_ == 1 && seen == 2)) {
        state_ = seen < hands_ ? State::Waiting : State::OnlyOne;
        now_ = seen ? measure_gesture(1, left.tracked ? left : right) : GestureShape{};
        from_ = 0;
        percent_ = 0;
        return;
    }
    now_ = measure_gesture(hands_, *a, *b);
    const Raw r = raw(hands_, *a, *b);
    // Still the same shape as when the hold began? Fingers within 0.1, touches on the same side of their thresholds.
    bool same = from_ != 0;
    for (int k = 0; k < hands_ && same; ++k)
        for (int f = 0; f < 5 && same; ++f) {
            same = std::fabs(r.straight[k][f] - anchor_.straight[k][f]) < 0.1f;
            if (same && f) same = (r.thumb_d[k][f - 1] < kThumbTouchM) == (anchor_.thumb_d[k][f - 1] < kThumbTouchM);
        }
    for (int i = 0; i < 5 && same && hands_ == 2; ++i)
        for (int j = 0; j < 5 && same; ++j) same = (r.cross_d[i][j] < kCrossTouchM) == (anchor_.cross_d[i][j] < kCrossTouchM);
    if (!same) {
        anchor_ = r;
        sum_ = Raw{};
        frames_ = 0;
        from_ = t;
    }
    for (int k = 0; k < 2; ++k)
        for (int f = 0; f < 5; ++f) {
            sum_.straight[k][f] += r.straight[k][f];
            if (f) sum_.thumb_d[k][f - 1] += r.thumb_d[k][f - 1];
        }
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j) sum_.cross_d[i][j] += r.cross_d[i][j];
    ++frames_;
    state_ = State::Holding;
    const int64_t held = t - from_;
    percent_ = static_cast<int>(std::min<int64_t>(100, held * 100 / (int64_t(hold_ms) * 1000000)));
    if (held < int64_t(hold_ms) * 1000000 || frames_ < 4) return;
    GestureShape g;
    g.hands = hands_;
    const float n = static_cast<float>(frames_);
    for (int k = 0; k < hands_; ++k)
        for (int f = 0; f < 5; ++f) {
            g.hand[k].straight[f] = sum_.straight[k][f] / n;
            if (f) g.hand[k].thumb_touch[f - 1] = touch_state(sum_.thumb_d[k][f - 1] / n, kThumbTouchM, kThumbApartM);
        }
    if (hands_ == 2)
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 5; ++j) g.cross[i][j] = touch_state(sum_.cross_d[i][j] / n, kCrossTouchM, kCrossApartM);
    why_ = too_common(g);
    if (why_.empty()) {
        result_ = g;
        state_ = State::Done;
    } else {
        now_ = g;
        state_ = State::Failed;
    }
}

std::string GestureRecorder::progress_text() const {
    std::string head;
    switch (state_) {
        case State::Idle: head = "idle"; break;
        case State::Waiting: head = "waiting"; break;
        case State::OnlyOne: head = "only-one"; break;
        case State::Holding: head = "holding " + std::to_string(percent_); break;
        case State::Done: head = "done"; break;
        case State::Failed: head = "failed " + why_; break;
    }
    const GestureShape& g = state_ == State::Done ? result_ : now_;
    return "state = " + head + "\n" + (g.hands ? gesture_to_text(g) : std::string());
}

std::string gesture_to_text(const GestureShape& g) {
    std::ostringstream o;
    auto hand = [&](const char* name, const HandShape& h) {
        char b[160];
        std::snprintf(b, sizeof b, "%s = %.2f %.2f %.2f %.2f %.2f\n%s_thumb_touch = %d %d %d %d\n", name, h.straight[0],
                      h.straight[1], h.straight[2], h.straight[3], h.straight[4], name, h.thumb_touch[0],
                      h.thumb_touch[1], h.thumb_touch[2], h.thumb_touch[3]);
        o << b;
    };
    o << "hands = " << g.hands << "\n";
    if (g.hands == 1) hand("hand", g.hand[0]);
    if (g.hands == 2) {
        hand("left", g.hand[0]);
        hand("right", g.hand[1]);
        o << "cross =";
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 5; ++j) o << " " << int(g.cross[i][j]);
        o << "\n";
    }
    return o.str();
}

GestureShape gesture_from_text(const std::string& text) {
    Config c;
    c.parse(text);
    GestureShape g;
    auto nums = [&](const std::string& key, size_t n, std::vector<float>& out) {
        std::istringstream in(c.get_string(key, ""));
        out.clear();
        float v;
        while (in >> v) out.push_back(v);
        return out.size() == n;
    };
    std::vector<float> s, t;
    auto hand = [&](const char* name, HandShape& h) {
        if (!nums(name, 5, s) || !nums(std::string(name) + "_thumb_touch", 4, t)) return false;
        for (int f = 0; f < 5; ++f) h.straight[f] = s[f];
        for (int f = 0; f < 4; ++f) h.thumb_touch[f] = static_cast<int8_t>(t[f] > 0.5f ? 1 : t[f] < -0.5f ? -1 : 0);
        return true;
    };
    const int hands = c.get_int("hands", 0);
    if (hands == 1 && hand("hand", g.hand[0])) {
        g.hands = 1;
    } else if (hands == 2 && hand("left", g.hand[0]) && hand("right", g.hand[1]) && nums("cross", 25, s)) {
        for (int k = 0; k < 25; ++k) g.cross[k / 5][k % 5] = static_cast<int8_t>(s[k] > 0.5f ? 1 : s[k] < -0.5f ? -1 : 0);
        g.hands = 2;
    }
    return g;
}

}  // namespace fht
