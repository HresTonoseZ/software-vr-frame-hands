// A hand shape for drawing a gesture in the window (the Gestures page): how straight each finger is, which fingertips
// the thumb touches and, for two hands, which fingertips of one hand touch which of the other.
#pragma once
#include <array>
#include <cstdint>

#include "fht/hand.h"

namespace fht {

// Fingers: 0 thumb, 1 index, 2 middle, 3 ring, 4 little.
struct HandShape {
    std::array<float, 5> straight{1, 1, 1, 1, 1};    // chord / bone length: 1 straight, about 0.4 curled
    std::array<int8_t, 4> thumb_touch{0, 0, 0, 0};   // thumb tip on index..little tip: 1 yes, 0 no
};

struct GestureShape {
    int hands = 0;            // 1 or 2
    HandShape hand[2];        // hands == 1: hand[0]; hands == 2: [0] left, [1] right
    int8_t cross[5][5]{};     // hands == 2: left fingertip i on right fingertip j: 1 yes, 0 no
};

// A finger's straightness: chord / summed bone lengths of its three bones.
float finger_straightness(const HandState& h, int finger);

// The gestures, as drawn on the Gestures page.
GestureShape triangle_shape();     // sleep: both hands, thumb on thumb, index on index
GestureShape open_hands_shape();   // recenter: both hands open, palms towards you
GestureShape ok_shape();           // passthrough: thumb on index, the other fingers straight
GestureShape palm_shape();         // an open hand (two-pose gestures start with its palm towards you)
GestureShape gun_shape();          // the pointer on / off: index and thumb out, the others curled
GestureShape pinch_shape();        // click: thumb on index, the others relaxed
GestureShape fist_shape();         // hold: a fist

}  // namespace fht
