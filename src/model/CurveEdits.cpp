#include "CurveEdits.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tessera::curveEdits {

namespace {

constexpr float kSame = 1e-6f;
constexpr float kSimplifyTolerance = 0.01f;
constexpr int kSimplifySamples = 256;

float clamp01(float v) { return std::clamp(v, 0.f, 1.f); }

/// A curve cut at a part's edges: what is before it, the part, and what is after it. The part starts and ends with
/// a point at each edge, and `before` ends and `after` starts with a copy of the edge point as it was, so the curve
/// outside keeps its shape whatever happens to the part.
struct Cut {
    Points before, inside, after;
};

/// The value just left of `t`: where a jump at `t` starts.
float valueBefore(const Points& points, Tick t, float rest) {
    for (const AutoPoint& p : points)
        if (p.t == t)
            return p.value;
    size_t cursor = 0;
    return evaluateAt(points, double(t), cursor, rest);
}

/// The segment shape running through `t`: the curve and bend of the last point before it.
AutoPoint segmentAt(const Points& points, Tick t) {
    AutoPoint shape;
    for (const AutoPoint& p : points)
        if (p.t < t)
            shape = p;
    return shape;
}

Cut cut(const Points& points, Part part, float rest) {
    Cut c;
    for (const AutoPoint& p : points)
        (p.t < part.from ? c.before : p.t > part.to ? c.after : c.inside).push_back(p);
    size_t cursor = 0;
    // The left edge: a copy ends `before`; the part starts there too, going on with the segment's shape.
    AutoPoint left = segmentAt(points, part.from);
    left.t = part.from;
    left.value = valueBefore(points, part.from, rest);
    c.before.push_back(left);
    if (c.inside.empty() || c.inside.front().t != part.from) {
        AutoPoint start = left;
        start.value = evaluateAt(points, double(part.from), cursor, rest);
        c.inside.insert(c.inside.begin(), start);
    }
    // The right edge: the part ends with a point there; a copy starts `after`, going on with the segment's shape.
    AutoPoint right;
    if (c.inside.back().t == part.to) {
        right = c.inside.back();
    } else {
        right = segmentAt(points, part.to);
        right.t = part.to;
        cursor = 0;
        right.value = evaluateAt(points, double(part.to), cursor, rest);
        c.inside.push_back(right);
    }
    c.after.insert(c.after.begin(), right);
    return c;
}

/// Joins a cut back together. An edge copy that ended up the same as the part's edge point goes again, so a part
/// that didn't change at its edges leaves one point there, not two.
Points join(Cut c) {
    if (!c.inside.empty() && c.inside.front().t == c.before.back().t &&
        std::fabs(c.inside.front().value - c.before.back().value) < kSame)
        c.before.pop_back();
    if (!c.inside.empty() && c.inside.back().t == c.after.front().t &&
        std::fabs(c.inside.back().value - c.after.front().value) < kSame)
        c.inside.pop_back();
    Points out = std::move(c.before);
    out.insert(out.end(), c.inside.begin(), c.inside.end());
    out.insert(out.end(), c.after.begin(), c.after.end());
    return out;
}

/// Runs `change` on the part, or gives `points` back when the part is empty or nothing changed.
template <typename F>
Points onPart(const Points& points, Part part, float rest, F change) {
    if (part.empty())
        return points;
    Cut c = cut(points, part, rest);
    Points was = c.inside;
    change(c.inside);
    if (c.inside == was)
        return points;
    return join(std::move(c));
}

/// Fewer points, same shape. Steps and jumps are kept as they are; anything else is redrawn with as few straight,
/// bent and S-shaped segments as stay near it.
Points simplified(const Points& inside) {
    bool steps = false;
    for (size_t i = 0; i + 1 < inside.size(); i++)
        steps |= inside[i].curve == CurveType::Hold || inside[i].t == inside[i + 1].t;
    if (steps || inside.size() < 3)
        return autoEdits::thin(inside, kSimplifyTolerance);
    Tick from = inside.front().t, to = inside.back().t;
    Points samples;
    size_t cursor = 0;
    for (int k = 0; k <= kSimplifySamples; k++) {
        Tick t = from + Tick(std::llround(double(to - from) * k / kSimplifySamples));
        if (!samples.empty() && samples.back().t == t)
            continue;
        AutoPoint p;
        p.t = t;
        p.value = evaluateAt(inside, double(t), cursor, 0);
        samples.push_back(p);
    }
    Points fitted = autoEdits::fitCurves(samples, kSimplifyTolerance);
    return fitted.size() < inside.size() ? fitted : inside;
}

/// Smooth: evens out jitter shorter than `window` ticks, then rounds the corners. A segment between two turns (a peak
/// or a dip, or an end of the whole curve) eases in and out, so a zigzag becomes a wave of the same height. The part's
/// edges inside a longer curve are not turns: they keep the segments' shapes so the curve outside joins on smoothly.
void smooth(Points& in, Tick window, bool startIsEnd, bool endIsEnd) {
    if (in.size() < 3)
        return;
    Points was = in;
    constexpr int kTaps = 9;
    Tick from = in.front().t, to = in.back().t;
    size_t cursor = 0;
    for (size_t i = 1; i + 1 < in.size(); i++) {
        float sum = 0;
        for (int k = 0; k < kTaps; k++) {
            double t = double(in[i].t) + double(window) * (double(k) / (kTaps - 1) - 0.5);
            sum += evaluateAt(was, std::clamp(t, double(from), double(to)), cursor, 0);
        }
        in[i].value = sum / kTaps;
    }
    std::vector<bool> turn(in.size(), false);
    turn.front() = startIsEnd;
    turn.back() = endIsEnd;
    for (size_t i = 1; i + 1 < in.size(); i++)
        turn[i] = (in[i].value - in[i - 1].value) * (in[i + 1].value - in[i].value) <= 0;
    for (size_t i = 0; i + 1 < in.size(); i++)
        if (turn[i] && turn[i + 1] && in[i].t < in[i + 1].t) {
            in[i].curve = CurveType::SCurve;
            in[i].tension = 0;
        }
}

} // namespace

const char* changeName(Change change) {
    static const char* const names[] = {"Smooth", "Simplify", "Quantize", "Reverse", "Invert",
                                        "Clear",  "Hold",     "Straight", "Curved"};
    return names[int(change)];
}

Part wholeCurve(const Points& points) {
    if (points.size() < 2)
        return Part();
    return Part{points.front().t, points.back().t};
}

autoEdits::Selection pointsIn(const Points& points, Part part) {
    autoEdits::Selection in;
    if (part.empty())
        return in;
    for (size_t i = 0; i < points.size(); i++)
        if (part.contains(points[i].t))
            in.insert(i);
    return in;
}

Points apply(const Points& points, Part part, Change change, float rest, Tick grid) {
    return onPart(points, part, rest, [&](Points& in) {
        switch (change) {
        case Change::Smooth:
            smooth(in, grid > 0 ? grid : kPpq / 4, !points.empty() && part.from <= points.front().t,
                   !points.empty() && part.to >= points.back().t);
            break;
        case Change::Simplify:
            in = simplified(in);
            break;
        case Change::Quantize: {
            if (grid <= 0 || in.size() < 3)
                break;
            Tick from = in.front().t, to = in.back().t;
            for (size_t i = 1; i + 1 < in.size(); i++)
                in[i].t = std::clamp(Tick(std::llround(double(in[i].t) / double(grid))) * grid, from, to);
            std::stable_sort(in.begin(), in.end(), [](const AutoPoint& a, const AutoPoint& b) { return a.t < b.t; });
            // Two inner points on one grid line: the later one stays.
            Points kept;
            for (size_t i = 0; i < in.size(); i++) {
                bool inner = i > 0 && i + 1 < in.size();
                if (inner && !kept.empty() && kept.size() > 1 && kept.back().t == in[i].t)
                    kept.pop_back();
                kept.push_back(in[i]);
            }
            in = kept;
            break;
        }
        case Change::Reverse: {
            autoEdits::Selection all;
            for (size_t i = 0; i < in.size(); i++)
                all.insert(i);
            in = autoEdits::reverse(in, all);
            break;
        }
        case Change::Invert:
            for (AutoPoint& p : in)
                p.value = 1.f - p.value;
            break;
        case Change::Clear:
            // Only the edges stay: a straight line between the values the curve had there.
            in = {in.front(), in.back()};
            in.front().curve = CurveType::Linear;
            in.front().tension = 0;
            break;
        case Change::Hold:
        case Change::Straight:
        case Change::Curved: {
            CurveType curve = change == Change::Hold       ? CurveType::Hold
                              : change == Change::Straight ? CurveType::Linear
                                                           : CurveType::SCurve;
            // The last point's segment leaves the part: it keeps its shape.
            for (size_t i = 0; i + 1 < in.size(); i++) {
                in[i].curve = curve;
                in[i].tension = 0;
            }
            break;
        }
        }
    });
}

Points scale(const Points& points, Part part, float rest, float factor) {
    return onPart(points, part, rest, [&](Points& in) {
        for (AutoPoint& p : in)
            p.value = clamp01(rest + (p.value - rest) * factor);
    });
}

Points offset(const Points& points, Part part, float amount) {
    return onPart(points, part, 0, [&](Points& in) {
        for (AutoPoint& p : in)
            p.value = clamp01(p.value + amount);
    });
}

CurveShape copyShape(const Points& points, Part part, float rest) {
    CurveShape shape;
    if (part.empty())
        return shape;
    Cut c = cut(points, part, rest);
    double span = double(part.to - part.from);
    for (const AutoPoint& p : c.inside)
        shape.points.push_back({double(p.t - part.from) / span, p.value, p.curve, p.tension});
    return shape;
}

Points pasteShape(const Points& points, Part part, float rest, const CurveShape& shape) {
    if (shape.empty())
        return points;
    return onPart(points, part, rest, [&](Points& in) {
        in.clear();
        double span = double(part.to - part.from);
        for (const CurveShape::Point& s : shape.points) {
            AutoPoint p;
            p.t = part.from + Tick(std::llround(std::clamp(s.pos, 0.0, 1.0) * span));
            p.value = clamp01(s.value);
            p.curve = s.curve;
            p.tension = s.tension;
            in.push_back(p);
        }
        // A shape always fills the whole part, so its edges sit on the part's edges.
        in.front().t = part.from;
        in.back().t = part.to;
    });
}

} // namespace tessera::curveEdits
