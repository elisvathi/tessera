#pragma once

#include <algorithm>
#include <cstddef>

namespace tessera {

/// How near a press must be to a curve's point to grab it, in px: `most`, but less where the next point on that side is
/// only `gap` px away. The line between two close points stays free, so a click there can add one.
inline double pointReach(double most, double gap) { return std::clamp(gap * 0.3, 2.5, most); }

/// The px between points around point `i` of `count` when it stands in a crowd, as on a fast wobble; a huge number
/// otherwise. Two points on one place (a step) and points of different notes are no crowd. `xOf(i)`: where a point is.
template <typename XOf>
float crowding(size_t i, size_t count, const XOf& xOf) {
    constexpr size_t kBeside = 3;
    constexpr float kAlone = 1e6f; // not INFINITY: Rack builds with unsafe float math
    if (i >= count)
        return kAlone;
    size_t from = i > kBeside ? i - kBeside : 0, to = std::min(count - 1, i + kBeside);
    if (to - from <= kBeside) {
        // At an end of the curve: look further along the side that has points.
        to = std::min(count - 1, from + 2 * kBeside);
        from = to > 2 * kBeside ? std::min(from, to - 2 * kBeside) : 0;
    }
    if (to - from <= kBeside)
        return kAlone;
    for (size_t k = from; k < to; k++)
        if (xOf(k + 1) <= xOf(k))
            return kAlone;
    return float(xOf(to) - xOf(from)) / float(to - from);
}

} // namespace tessera
