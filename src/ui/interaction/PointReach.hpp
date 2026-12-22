#pragma once

#include <algorithm>

namespace tessera {

/// How near a press must be to a curve's point to grab it, in px: `most`, but less where the next point on that side is
/// only `gap` px away. The line between two close points stays free, so a click there can add one.
inline double pointReach(double most, double gap) { return std::clamp(gap * 0.3, 2.5, most); }

} // namespace tessera
