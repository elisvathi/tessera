#pragma once

#include "../../model/CurveEdits.hpp"
#include "../../model/Note.hpp"
#include "../widgets/Draw.hpp"
#include <vector>

namespace tessera {

/// draw::sampleSpan for a curve drawn across a note from x0 to x1, with two more samples at each jump (a Hold point's
/// step, or two points at one place), just before and just after it. A step so stands upright instead of slanting
/// between two samples.
template <typename Plot>
void sampleNoteCurve(const std::vector<ExprPoint>& points, float x0, float x1, float left, float right, float step,
                     Plot&& plot) {
    constexpr float kBeside = 0.02f;
    size_t next = 1;
    draw::sampleSpan(x0, x1, left, right, step, [&](float x, bool first) {
        for (; next < points.size(); next++) {
            float at = x0 + points[next].pos * (x1 - x0);
            if (at >= x)
                break;
            bool jump = points[next - 1].curve == CurveType::Hold || points[next - 1].pos == points[next].pos;
            if (first || !jump)
                continue;
            plot(at - kBeside, false);
            plot(at + kBeside, false);
        }
        plot(x, first);
    });
}

/// The px between samples that shows a note's curve as it is: `usual`, or less where it turns faster than that. The
/// note is `width` px wide and holds `points`; `live` is the shape on it, or null, whose part is `partWidth` px wide.
inline float noteCurveStep(float usual, float width, const std::vector<ExprPoint>& points,
                           const curveEdits::LiveShape* live, float partWidth) {
    constexpr float kFinest = 0.5f, kPerTurn = 8;
    float turn = points.empty() ? width : 2 * width / float(points.size());
    if (live && curveEdits::shapeHasRate(live->kind) && live->rate > 0)
        turn = std::min(turn, partWidth / float(live->rate));
    return std::clamp(turn / kPerTurn, kFinest, usual);
}

} // namespace tessera
