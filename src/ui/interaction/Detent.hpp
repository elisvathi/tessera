#pragma once

#include <algorithm>
#include <cmath>

namespace tessera {

/// Whether a dragged control at `pos` (0..1 of its `travel`, in pixels) catches at its rest place `at`: 0 dB, or a
/// pan's centre. The catch is a small share of the travel, so a short slider keeps its fine steps around 0 dB, and
/// at most 6 px on a long one. `scale` is the drag's speed (below 1 in a fine drag): the hand feels the same catch.
inline bool catches(float pos, float at, float travel, float scale) {
    constexpr float kShare = 0.02f, kMostPx = 6;
    return std::fabs(pos - at) * travel < std::min(kShare * travel, kMostPx) * scale;
}

} // namespace tessera
