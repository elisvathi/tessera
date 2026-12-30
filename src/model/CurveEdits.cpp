#include "CurveEdits.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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
    // A jump on an edge has a point on each side of it: the outer one stays with the curve outside, so the part keeps
    // one point per edge and moving it leaves no pile of points behind.
    while (c.inside.size() > 2 && c.inside[1].t == part.from)
        c.inside.erase(c.inside.begin());
    while (c.inside.size() > 2 && c.inside[c.inside.size() - 2].t == part.to)
        c.inside.pop_back();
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
Points simplified(const Points& inside, float detail) {
    bool steps = false;
    for (size_t i = 0; i + 1 < inside.size(); i++)
        steps |= inside[i].curve == CurveType::Hold || inside[i].t == inside[i + 1].t;
    if (steps || inside.size() < 3)
        return autoEdits::thin(inside, kSimplifyTolerance * detail);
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
    Points fitted = autoEdits::fitCurves(samples, kSimplifyTolerance * detail);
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

namespace {

/// The picked indices that still are points of the curve (an undo can take points away).
autoEdits::Selection present(const Points& points, const autoEdits::Selection& picked) {
    autoEdits::Selection in;
    for (size_t i : picked)
        if (i < points.size())
            in.insert(i);
    return in;
}

/// Moves the picked points onto the grid. One that lands on another point takes its place.
Points quantizePoints(const Points& points, const autoEdits::Selection& picked, Tick grid,
                      autoEdits::Selection* after) {
    struct Placed {
        AutoPoint point;
        bool picked;
    };
    std::vector<Placed> placed;
    for (size_t i = 0; i < points.size(); i++) {
        AutoPoint p = points[i];
        if (picked.count(i))
            p.t = Tick(std::llround(double(p.t) / double(grid))) * grid;
        placed.push_back({p, picked.count(i) > 0});
    }
    std::stable_sort(placed.begin(), placed.end(),
                     [](const Placed& a, const Placed& b) { return a.point.t < b.point.t; });
    Points out;
    autoEdits::Selection still;
    for (size_t i = 0; i < placed.size(); i++) {
        bool taken = !placed[i].picked &&
                     ((i > 0 && placed[i - 1].picked && placed[i - 1].point.t == placed[i].point.t) ||
                      (i + 1 < placed.size() && placed[i + 1].picked && placed[i + 1].point.t == placed[i].point.t));
        if (taken)
            continue;
        if (placed[i].picked)
            still.insert(out.size());
        out.push_back(placed[i].point);
    }
    if (after)
        *after = still;
    return out;
}

} // namespace

autoEdits::Selection pointsIn(const Points& points, Part part) {
    autoEdits::Selection in;
    if (part.empty())
        return in;
    for (size_t i = 0; i < points.size(); i++)
        if (part.contains(points[i].t))
            in.insert(i);
    return in;
}

std::optional<CurveType> kindOf(Change change) {
    switch (change) {
    case Change::Hold:
        return CurveType::Hold;
    case Change::Straight:
        return CurveType::Linear;
    case Change::Curved:
        return CurveType::SCurve;
    default:
        return std::nullopt;
    }
}

Points setKind(const Points& points, const autoEdits::Selection& starts, CurveType kind, autoEdits::Selection* picked) {
    Points out = autoEdits::setCurve(points, starts, kind);
    if (kind != CurveType::Hold)
        return out;
    // A jump drawn with two points at one time becomes one: with the line before it level or held, the first of the two
    // says nothing any more, and one point is all it takes to move the step.
    autoEdits::Selection held = present(points, starts);
    auto close = [](autoEdits::Selection& s, size_t gone) {
        autoEdits::Selection next;
        for (size_t i : s)
            next.insert(i > gone ? i - 1 : i);
        s = next;
    };
    for (size_t i = out.size() < 3 ? 0 : out.size() - 2; i > 0; i--) {
        AutoPoint& before = out[i - 1];
        bool jump = out[i].t == out[i + 1].t && before.t < out[i].t;
        bool level = before.curve == CurveType::Hold || std::fabs(before.value - out[i].value) < kSame;
        if (!jump || !level || (held.count(i - 1) == 0 && held.count(i + 1) == 0))
            continue;
        before.curve = CurveType::Hold;
        before.tension = 0;
        out.erase(out.begin() + std::ptrdiff_t(i));
        close(held, i);
        if (picked)
            close(*picked, i);
    }
    return out;
}

Points apply(const Points& points, Part part, Change change, float rest, Tick grid, float detail) {
    // A line kind is for the points in the part: no new ones at its sides.
    std::optional<CurveType> kind = kindOf(change);
    if (autoEdits::Selection in = pointsIn(points, part); kind && !in.empty())
        return setKind(points, in.size() == points.size() ? in : lineStarts(points, in), *kind);
    return onPart(points, part, rest, [&](Points& in) {
        switch (change) {
        case Change::Smooth:
            smooth(in, grid > 0 ? grid : kPpq / 4, !points.empty() && part.from <= points.front().t,
                   !points.empty() && part.to >= points.back().t);
            break;
        case Change::Simplify:
            in = simplified(in, detail);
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

namespace {

/// A value of the part after the drag; `u` is where it is in the part, 0..1.
float reshaped(const Reshape& r, float v, double u) {
    float factor = r.startFactor + (r.endFactor - r.startFactor) * float(u);
    return clamp01(r.anchor + (v - r.anchor) * factor + r.offset);
}

/// Where the box takes a point at `t`.
Tick placeIn(const Reshape& r, Tick t) {
    double stretch = double(r.to.to - r.to.from) / double(std::max<Tick>(1, r.from.to - r.from.from));
    return std::max<Tick>(0, r.to.from + Tick(std::llround(double(t - r.from.from) * stretch)));
}

} // namespace

Points reshape(const Points& points, const Reshape& r, float rest) {
    if (r.from.empty() || r.to.empty())
        return points;
    if (autoEdits::Selection inside = pointsIn(points, r.from); !inside.empty())
        return reshapePoints(points, inside, r);
    if (r.startFactor == 1 && r.endFactor == 1 && r.offset == 0)
        return points;
    Part to = withinCurve(points, r).to;
    double length = double(to.to - to.from);
    return onPart(points, to, rest, [&](Points& in) {
        Points was = in;
        bool changed = false;
        for (AutoPoint& p : in) {
            float before = p.value;
            p.value = reshaped(r, p.value, double(p.t - to.from) / length);
            changed = changed || std::fabs(p.value - before) > kSame;
        }
        if (!changed)
            in = was; // no points for a drag that leaves the line as it is
    });
}

Points reshapePoints(const Points& points, const autoEdits::Selection& selected, const Reshape& r,
                     autoEdits::Selection* moved) {
    Points out = points;
    autoEdits::Selection in = present(points, selected);
    Reshape on = betweenNeighbours(points, in, r);
    double length = double(std::max<Tick>(1, r.from.to - r.from.from));
    for (size_t i : in) {
        out[i].value = reshaped(r, out[i].value, double(out[i].t - r.from.from) / length);
        out[i].t = placeIn(on, points[i].t);
    }
    // Rounding can put a point a tick past one that stays.
    for (size_t i : in) {
        if (i > 0)
            out[i].t = std::max(out[i].t, out[i - 1].t);
        if (i + 1 < out.size() && in.count(i + 1) == 0)
            out[i].t = std::min(out[i].t, out[i + 1].t);
    }
    if (moved)
        *moved = in;
    return out;
}

Reshape betweenNeighbours(const Points& points, const autoEdits::Selection& selected, const Reshape& r) {
    if (r.to == r.from || r.from.empty())
        return r;
    if (selected.empty()) {
        // A bare piece of line stays between the points around it.
        Tick low = 0, high = std::numeric_limits<Tick>::max();
        for (const AutoPoint& p : points) {
            if (p.t <= r.from.from)
                low = std::max(low, p.t);
            if (p.t >= r.from.to)
                high = std::min(high, p.t);
        }
        Reshape out = r;
        if (r.to.to - r.to.from == r.from.to - r.from.from) {
            Tick shift = std::clamp(r.to.from - r.from.from, std::min<Tick>(0, low - r.from.from),
                                    std::max<Tick>(0, high - r.from.to));
            out.to = Part{r.from.from + shift, r.from.to + shift};
        } else {
            out.to = Part{std::max(r.to.from, low), std::min(r.to.to, high)};
        }
        return out;
    }
    // How much of the way each point can go before it meets a point that stays.
    double way = 1;
    auto meets = [&](Tick from, Tick to, Tick low, Tick high) {
        Tick wall = to < from ? low : high;
        if (to < low || to > high)
            way = std::min(way, std::max(0.0, double(wall - from) / double(to - from)));
    };
    for (size_t i : present(points, selected)) {
        bool stopsLeft = i > 0 && selected.count(i - 1) == 0;
        bool stopsRight = i + 1 < points.size() && selected.count(i + 1) == 0;
        meets(points[i].t, placeIn(r, points[i].t), stopsLeft ? points[i - 1].t : 0,
              stopsRight ? points[i + 1].t : std::numeric_limits<Tick>::max());
    }
    Reshape out = r;
    if (way < 1) {
        out.to.from = r.from.from + Tick(std::llround(double(r.to.from - r.from.from) * way));
        out.to.to = std::max(out.to.from + 1, r.from.to + Tick(std::llround(double(r.to.to - r.from.to) * way)));
    }
    return out;
}

Reshape withinCurve(const Points& points, const Reshape& r) {
    return betweenNeighbours(points, pointsIn(points, r.from), r);
}

Extent extentOf(const Points& points, Part part, float rest) {
    Extent e;
    if (part.empty())
        return e;
    for (Tick edge : {part.from, part.to}) {
        size_t cursor = 0;
        e.add(evaluateAt(points, double(edge), cursor, rest));
    }
    for (const AutoPoint& p : points)
        if (part.contains(p.t))
            e.add(p.value);
    return e;
}

Extent extentOf(const Points& points, const autoEdits::Selection& selected) {
    Extent e;
    for (size_t i : selected)
        if (i < points.size())
            e.add(points[i].value);
    return e;
}

namespace {

constexpr float kBakeTolerance = 0.004f;
// A wobble gives up a little of its exact sine, as shares of its depth: each rise and fall is one segment, so its
// points stand on its peaks and dips, easy to grab. The swings
// stay within 1%; the quarter cycle at each end and the swings under a fade use the rest.
constexpr float kWobbleWhole = 0.12f;
constexpr float kWobbleShare = 0.035f;
// A cycle per 1/64 note is as fast as a control needs. A short part still takes 64, and a very long one stops where
// Keep would make thousands of points.
constexpr double kMaxRatePerBeat = 16, kMinMaxRate = 64, kMaxRate = 1024;
constexpr double kDenseCycles = 128;    // a faster wobble is sampled half as finely: Keep and dragging stay quick
constexpr double kMaxTenths = 100;      // from here on a tenth of a cycle makes no difference
constexpr double kRateDoublesAfter = 5; // steps of a drag

/// A repeatable random value in -1..1 for Jitter's change number `k`.
float jitterValue(uint32_t seed, int k) {
    uint64_t x = (uint64_t(seed) << 32) ^ uint64_t(uint32_t(k)) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return float(double(x >> 11) / double(1ull << 53)) * 2 - 1;
}

/// How strong the shape is at `t`: 0 at the part's edges with fades, rising to 1 across each fade.
double envelope(const LiveShape& s, double t) {
    double env = 1;
    if (s.fadeIn > 0)
        env = std::min(env, (t - double(s.part.from)) / double(s.fadeIn));
    if (s.fadeOut > 0)
        env = std::min(env, (double(s.part.to) - t) / double(s.fadeOut));
    return std::clamp(env, 0.0, 1.0);
}

/// Half the height of a curve that goes up and down again and again, like a kept Wobble; 0 for any other.
float waveDepth(const Points& samples) {
    constexpr int kTurns = 4;
    float lo = 1, hi = 0, last = 0;
    int turns = 0;
    for (size_t i = 0; i < samples.size(); i++) {
        lo = std::min(lo, samples[i].value);
        hi = std::max(hi, samples[i].value);
        float step = i > 0 ? samples[i].value - samples[i - 1].value : 0;
        if (std::fabs(step) < 1e-5f)
            continue;
        turns += step * last < 0;
        last = step;
    }
    return turns >= kTurns ? (hi - lo) / 2 : 0;
}

int minRate(ShapeKind kind) { return kind == ShapeKind::Steps ? 2 : 1; }

} // namespace

const char* shapeName(ShapeKind kind) {
    static const char* const names[] = {"Wobble", "Ramp", "Swell", "Steps", "Jitter", "Fade"};
    return names[int(kind)];
}

bool shapeHasRate(ShapeKind kind) {
    return kind == ShapeKind::Wobble || kind == ShapeKind::Steps || kind == ShapeKind::Jitter;
}

bool shapeHasDepth(ShapeKind kind) { return kind != ShapeKind::Fade; }

bool swapsShape(ShapeKind live, ShapeKind next) {
    return live == next || (live != ShapeKind::Fade && next != ShapeKind::Fade);
}

bool shapeHasFades(ShapeKind kind) { return kind != ShapeKind::Steps; }

bool shapeHasDirection(ShapeKind kind) { return kind == ShapeKind::Ramp || kind == ShapeKind::Steps; }

std::string rateNumber(double rate) {
    char text[32];
    snprintf(text, sizeof(text), rate == std::floor(rate) ? "%.0f" : "%.1f", rate);
    return text;
}

double maxRate(Part part) {
    return std::clamp(std::floor(double(part.to - part.from) / double(kPpq) * kMaxRatePerBeat), kMinMaxRate, kMaxRate);
}

double snapRate(ShapeKind kind, double rate, bool fine, Part part) {
    double steps = fine && kind == ShapeKind::Wobble && rate < kMaxTenths ? 10 : 1;
    return std::clamp(std::round(rate * steps) / steps, double(minRate(kind)), maxRate(part));
}

double draggedRate(double start, double steps) {
    // Even steps up to `bend`, then doubling: there both grow at the same pace, so the drag has no kink.
    const double bend = kRateDoublesAfter / std::log(2.0);
    double at = start <= bend ? start : bend + kRateDoublesAfter * std::log2(start / bend);
    at += steps;
    return at <= bend ? at : bend * std::exp2((at - bend) / kRateDoublesAfter);
}

std::string rateText(ShapeKind kind, double rate) {
    const char* unit = kind == ShapeKind::Steps    ? (rate == 1 ? "step" : "steps")
                       : kind == ShapeKind::Jitter ? (rate == 1 ? "change" : "changes")
                                                   : (rate == 1 ? "cycle" : "cycles");
    return rateNumber(rate) + " " + unit;
}

LiveShape placeShape(ShapeKind kind, Part part, uint32_t seed) {
    LiveShape s;
    s.kind = kind;
    s.part = part;
    s.seed = seed;
    double beats = double(part.to - part.from) / double(kPpq);
    bool periodic = kind == ShapeKind::Wobble || kind == ShapeKind::Jitter;
    s.depth = periodic ? 0.25f : 0.5f;
    // About a cycle a beat (two changes for Jitter), so a short part on a note still wobbles and a long one on a
    // lane doesn't turn into a blur.
    s.rate = kind == ShapeKind::Wobble   ? std::clamp(int(std::lround(beats)), 2, 16)
             : kind == ShapeKind::Jitter ? std::clamp(int(std::lround(beats * 2)), 4, 32)
                                         : 4;
    if (kind == ShapeKind::Wobble)
        s.fadeIn = Tick(std::llround(double(part.to - part.from) * 0.4));
    if (kind == ShapeKind::Fade)
        s.fadeIn = s.fadeOut = (part.to - part.from) / 4;
    return s;
}

Part withEdge(Part part, bool from, Tick at, Part bounds) {
    if (from)
        part.from = std::clamp<Tick>(at, bounds.from, std::max(bounds.from, part.to - 1));
    else
        part.to = std::clamp<Tick>(at, part.from + 1, std::max(part.from + 1, bounds.to));
    return part;
}

Part movedPart(Part part, Tick by, Part bounds) {
    by = std::max(std::min(by, bounds.to - part.to), bounds.from - part.from);
    return Part{part.from + by, part.to + by};
}

LiveShape onNewPart(LiveShape s, Part part) {
    s.part = part;
    Tick length = std::max<Tick>(0, part.to - part.from);
    s.fadeIn = std::min(s.fadeIn, length);
    s.fadeOut = std::min(s.fadeOut, length - s.fadeIn);
    s.rate = std::min(s.rate, maxRate(part));
    return s;
}

LiveShape changeShape(const LiveShape& shape, ShapeKind kind) {
    LiveShape s = placeShape(kind, shape.part, shape.seed);
    if (shapeHasFades(kind)) {
        s.fadeIn = shape.fadeIn;
        s.fadeOut = shape.fadeOut;
    } else {
        s.fadeIn = s.fadeOut = 0;
    }
    s.depth = shape.depth;
    return s;
}

float shapeAt(const LiveShape& s, double t, float value) {
    if (s.part.empty() || t < double(s.part.from) || t > double(s.part.to))
        return 0;
    double u = (t - double(s.part.from)) / double(s.part.to - s.part.from);
    double cycles = snapRate(s.kind, s.rate, true, s.part);
    int rate = int(cycles); // whole for all but Wobble
    double depth = (shapeHasFades(s.kind) ? envelope(s, t) : 1) * double(s.depth);
    // Wobble and Jitter swing both ways around the curve. Where it runs too near an end of the range for that, they
    // turn over to swinging away from that end only, so nothing is cut flat: `w` both ways, `away` (0..1) one way.
    auto swing = [&](double w, double away) {
        double reach = std::fabs(depth);
        if (reach <= 0)
            return 0.f;
        double down = std::clamp(double(value) / reach, 0.0, 1.0),
               up = std::clamp((1 - double(value)) / reach, 0.0, 1.0);
        return float(std::min(down, up) * depth * w + (up - down) * reach * away);
    };
    double w = 0;
    switch (s.kind) {
    case ShapeKind::Wobble: {
        double phase = 2 * M_PI * cycles * u;
        return swing(std::sin(phase), (1 - std::cos(phase)) / 2); // both start on the curve and come back to it
    }
    case ShapeKind::Jitter: {
        double x = u * rate;
        int k = std::min(rate - 1, int(x));
        double a = jitterValue(s.seed, k), b = jitterValue(s.seed, k + 1);
        double at = a + (b - a) * (x - k);
        return swing(at, (at + 1) / 2);
    }
    case ShapeKind::Fade:
        return 0; // it adds nothing: see withShape
    case ShapeKind::Ramp:
        w = u;
        break;
    case ShapeKind::Swell:
        w = std::sin(M_PI * u);
        break;
    case ShapeKind::Steps:
        w = double(std::min(rate - 1, int(u * rate))) / double(rate - 1);
        break;
    }
    if (s.falling && shapeHasDirection(s.kind))
        w = 1 - w;
    return float(depth * w);
}

float withShape(const LiveShape& s, double t, float value, float rest) {
    if (s.kind != ShapeKind::Fade)
        return clamp01(value + shapeAt(s, t, value));
    if (s.part.empty() || t < double(s.part.from) || t > double(s.part.to))
        return value;
    return clamp01(rest + (value - rest) * float(envelope(s, t)));
}

Extent swingOf(const LiveShape& s) {
    if (s.kind == ShapeKind::Fade)
        return Extent();
    Extent e;
    e.add(0);
    e.add(s.depth);
    if (s.kind == ShapeKind::Wobble || s.kind == ShapeKind::Jitter)
        e.add(-s.depth);
    return e;
}

bool swingsBothWays(const Extent& e, const LiveShape& s) {
    float reach = std::fabs(s.depth);
    return (s.kind == ShapeKind::Wobble || s.kind == ShapeKind::Jitter) && e.lo >= reach && e.hi + reach <= 1;
}

Extent withSwing(Extent e, const LiveShape& s, float rest) {
    if (s.kind == ShapeKind::Fade) {
        if (s.fadeIn > 0 || s.fadeOut > 0)
            e.add(rest);
        return e;
    }
    Extent swing = swingOf(s);
    e.lo = std::max(0.f, e.lo + swing.lo);
    e.hi = std::min(1.f, e.hi + swing.hi);
    return e;
}

Points bakeShape(const Points& points, const LiveShape& s, float rest, float detail) {
    return bakeShapeIn(points, s, rest, s.part, detail);
}

Points bakeShapeIn(const Points& points, const LiveShape& s, float rest, Part within, float detail) {
    Part part{std::max(within.from, s.part.from), std::min(within.to, s.part.to)};
    if (part.empty())
        return points;
    return onPart(points, part, rest, [&](Points& in) {
        Points base = in;
        size_t cursor = 0;
        auto value = [&](double t) { return withShape(s, t, evaluateAt(base, t, cursor, rest), rest); };
        // Samples dense enough for the shape, plus the corners it and the curve under it have, then the fewest
        // points that stay near them.
        double cycles = snapRate(s.kind, s.rate, true, s.part);
        int rate = int(cycles);
        int count = s.kind == ShapeKind::Wobble   ? int(std::ceil((cycles > kDenseCycles ? 16 : 32) * cycles))
                    : s.kind == ShapeKind::Jitter ? 8 * rate
                    : s.kind == ShapeKind::Steps  ? 8 * rate
                                                  : 192;
        // A Fade has to follow whatever is there, such as a fast wobble kept as one point per peak and dip.
        if (s.kind == ShapeKind::Fade)
            count = std::max(count, 16 * int(base.size()));
        std::vector<Tick> times;
        double span = double(part.to - part.from);
        double whole = double(s.part.to - s.part.from);
        // A slice (one note under a shape across a phrase) takes its share of the samples, so as dense as the whole.
        if (s.kind != ShapeKind::Fade) // its count is already that of the slice
            count = std::max(16, int(std::ceil(count * span / std::max(1.0, whole))));
        for (int k = 0; k <= count; k++)
            times.push_back(part.from + Tick(std::llround(span * k / count)));
        // The shape's own corners are where they fall across its whole part; the slice keeps those inside it.
        auto inside = [&](Tick t) { return t >= part.from && t <= part.to; };
        if (s.kind == ShapeKind::Wobble)
            for (int k = 1; k < 4 * cycles; k++)
                if (Tick t = s.part.from + Tick(std::llround(whole * k / (4.0 * cycles))); inside(t))
                    times.push_back(t);
        if (s.kind == ShapeKind::Jitter)
            for (int k = 0; k <= rate; k++)
                if (Tick t = s.part.from + Tick(std::llround(whole * k / rate)); inside(t))
                    times.push_back(t);
        if (s.kind == ShapeKind::Steps)
            for (int k = 1; k < rate; k++) {
                // Each step jumps up where it starts: a sample just before and at the jump.
                Tick jump = s.part.from + Tick(std::ceil(whole * k / rate));
                if (inside(jump - 1) && inside(jump)) {
                    times.push_back(jump - 1);
                    times.push_back(jump);
                }
            }
        for (Tick fade : {s.part.from + s.fadeIn, s.part.to - s.fadeOut})
            times.push_back(fade);
        for (const AutoPoint& p : base) {
            times.push_back(p.t);
            if (p.curve == CurveType::Hold && p.t + 1 < part.to)
                times.push_back(p.t + 1); // just after a held point the curve may jump at the next one
        }
        for (size_t i = 0; i + 1 < base.size(); i++)
            if (base[i].curve == CurveType::Hold && base[i + 1].t - 1 > part.from)
                times.push_back(base[i + 1].t - 1);
        std::sort(times.begin(), times.end());
        times.erase(std::unique(times.begin(), times.end()), times.end());
        Points samples;
        cursor = 0;
        for (Tick t : times) {
            if (t < part.from || t > part.to)
                continue;
            AutoPoint p;
            p.t = t;
            p.value = value(double(t));
            samples.push_back(p);
        }
        float depth = s.kind == ShapeKind::Wobble ? std::fabs(s.depth)
                      : s.kind == ShapeKind::Fade ? waveDepth(samples)
                                                  : 0;
        in = autoEdits::fitCurves(samples, std::max(kBakeTolerance * detail, kWobbleShare * depth),
                                  kWobbleWhole * depth);
    });
}

namespace {

} // namespace

autoEdits::Selection lineStarts(const Points& points, const autoEdits::Selection& picked) {
    autoEdits::Selection starts;
    eachLine(
        points.size(), [&](size_t i) { return points[i].t; }, [&](size_t i) { return picked.count(i) > 0; },
        [&](size_t i) { starts.insert(i); });
    return starts;
}

std::optional<CurveType> kindOf(const Points& points, const Pick& pick) {
    SharedKind shared;
    bool all = pick.empty(), byPart = !pick.part.empty();
    eachLine(
        points.size(), [&](size_t i) { return points[i].t; },
        [&](size_t i) { return all || (byPart ? pick.part.contains(points[i].t) : pick.points.count(i) > 0); },
        [&](size_t i) { shared.add(points[i].curve); });
    // One place alone has no line yet: its kind is for the line that comes.
    if (!points.empty() && points.front().t == points.back().t)
        return points.back().curve;
    return shared.kind();
}

CurveType kindAt(const Points& points, Tick t, CurveType first) {
    CurveType kind = first;
    for (const AutoPoint& p : points)
        if (p.t <= t)
            kind = p.curve;
    return kind;
}

Part stretchOf(const Points& points, const autoEdits::Selection& picked) {
    autoEdits::Selection in = present(points, picked);
    if (in.empty())
        return {};
    size_t first = *in.begin(), last = *in.rbegin();
    if (first == last) {
        first = first > 0 ? first - 1 : first;
        last = std::min(last + 1, points.size() - 1);
    }
    return Part{points[first].t, points[last].t};
}

Points applyTo(const Points& points, const Pick& pick, Change change, float rest, Tick grid, float detail,
               autoEdits::Selection* after) {
    if (after)
        after->clear();
    if (!pick.part.empty() || pick.points.empty()) {
        Part part = pick.part.empty() ? wholeCurve(points) : pick.part;
        // A curve of one point has no line yet: its kind is for the line that comes.
        if (std::optional<CurveType> kind = kindOf(change); kind && part.empty() && points.size() == 1)
            return autoEdits::setCurve(points, {0}, *kind);
        return part.empty() ? points : apply(points, part, change, rest, grid, detail);
    }
    autoEdits::Selection picked = present(points, pick.points);
    if (after)
        *after = picked;
    switch (change) {
    case Change::Hold:
    case Change::Straight:
    case Change::Curved:
        return setKind(points, lineStarts(points, picked), *kindOf(change), after);
    case Change::Clear:
        if (after)
            after->clear();
        return autoEdits::deletePoints(points, picked);
    case Change::Quantize:
        return grid > 0 ? quantizePoints(points, picked, grid, after) : points;
    case Change::Reverse:
        return autoEdits::reverse(points, picked);
    case Change::Invert: {
        Points out = points;
        for (size_t i : picked)
            out[i].value = 1.f - out[i].value;
        return out;
    }
    case Change::Smooth:
    case Change::Simplify:
        break;
    }
    Part span = stretchOf(points, picked);
    if (span.empty())
        return points;
    Points out = apply(points, span, change, rest, grid, detail);
    if (after)
        *after = pointsIn(out, span);
    return out;
}

std::vector<Part> reachOf(const Points& points, const Pick& pick, Change change) {
    std::vector<Part> out;
    auto add = [&out](Part part) {
        if (part.empty())
            return;
        if (!out.empty() && part.from <= out.back().to)
            out.back().to = std::max(out.back().to, part.to);
        else
            out.push_back(part);
    };
    autoEdits::Selection picked = present(points, pick.points);
    if (!pick.part.empty() || pick.points.empty()) {
        autoEdits::Selection in = pointsIn(points, pick.part);
        if (in.empty() || in.size() == points.size() || !kindOf(change)) {
            add(pick.part.empty() ? wholeCurve(points) : pick.part);
            return out;
        }
        picked = in;
    }
    switch (change) {
    case Change::Hold:
    case Change::Straight:
    case Change::Curved:
        for (size_t i : lineStarts(points, picked))
            add(Part{points[i].t, points[i + 1].t});
        break;
    case Change::Smooth:
    case Change::Simplify:
        add(stretchOf(points, picked));
        break;
    case Change::Reverse:
        if (picked.size() < 2)
            break;
        [[fallthrough]];
    default:
        // Moving or removing a point moves the lines on both its sides.
        for (size_t i : picked)
            add(Part{points[i > 0 ? i - 1 : i].t, points[std::min(i + 1, points.size() - 1)].t});
        break;
    }
    return out;
}

} // namespace tessera::curveEdits
