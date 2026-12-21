#pragma once

#include "AutomationEdits.hpp"

#include <vector>

/// The edits of the curve toolbox (docs/design/CURVES.md): the same in every curve editor. Each works on a part of a
/// curve, a span of time, and never moves the curve outside it: the part gets a point at each edge first, holding the
/// value the curve had there, and the edits change what is between. Values are 0..1 of the curve's range; `rest` is
/// where the curve sits with nothing drawn (restInRange).
namespace tessera::curveEdits {

using autoEdits::Points;

/// A span of a curve, in the curve's ticks. Empty when `to` is not after `from`.
struct Part {
    Tick from = 0, to = 0;

    bool empty() const { return to <= from; }
    bool contains(Tick t) const { return t >= from && t <= to; }
    bool operator==(const Part& o) const { return from == o.from && to == o.to; }
};

/// The toolbox's Change and Points buttons.
enum class Change { Smooth, Simplify, Quantize, Reverse, Invert, Clear, Hold, Straight, Curved };
/// "Smooth", "Hold"...: the button's name, and the undo step's.
const char* changeName(Change change);

/// The part a toolbox button acts on when none is picked: from the first point to the last. Empty with fewer than
/// two points at different times.
Part wholeCurve(const Points& points);

/// Applies `change` to the part. `grid` (ticks) is Quantize's step and how short a wiggle Smooth evens out. Returns
/// `points` unchanged when nothing changes.
Points apply(const Points& points, Part part, Change change, float rest, Tick grid);
/// Moves the part's values toward `rest` (factor below 1) or away from it (above 1).
Points scale(const Points& points, Part part, float rest, float factor);
/// Moves the part's values up (`amount` > 0) or down, in 0..1 of the range.
Points offset(const Points& points, Part part, float amount);

/// A copied shape: its points, with times as 0..1 of the part they came from, so it fits any part it is pasted on.
struct CurveShape {
    struct Point {
        double pos = 0;
        float value = 0;
        CurveType curve = CurveType::Linear;
        float tension = 0;
        bool operator==(const Point& o) const {
            return pos == o.pos && value == o.value && curve == o.curve && tension == o.tension;
        }
    };
    std::vector<Point> points;

    bool empty() const { return points.empty(); }
};
/// The part's shape. Empty when the part is.
CurveShape copyShape(const Points& points, Part part, float rest);
/// Puts `shape` in the part, stretched or squeezed to its length, in place of what was there.
Points pasteShape(const Points& points, Part part, float rest, const CurveShape& shape);

/// The points of `points` inside the part, by index: what a part selects.
autoEdits::Selection pointsIn(const Points& points, Part part);

} // namespace tessera::curveEdits
