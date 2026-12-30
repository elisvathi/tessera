#pragma once

#include "AutomationEdits.hpp"

#include <optional>
#include <string>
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
/// `points` unchanged when nothing changes. `detail`: see bakeShape.
Points apply(const Points& points, Part part, Change change, float rest, Tick grid, float detail = 1);
/// One drag of the box around a part, a tool chip's Scale included: the part's values scaled around `anchor`, by a
/// factor that runs from its start to its end (Tilt), then moved by `offset`; and the part itself stretched or moved to
/// `to`.
struct Reshape {
    Part from, to;
    float anchor = 0, startFactor = 1, endFactor = 1, offset = 0;

    bool operator==(const Reshape& o) const {
        return from == o.from && to == o.to && anchor == o.anchor && startFactor == o.startFactor &&
               endFactor == o.endFactor && offset == o.offset;
    }
};
/// Runs the drag on the points in the part. The lines to the points around it stretch or get shorter, so the curve
/// stays in one piece and gets no new points. A part with no point in it is a bare piece of line: only its values
/// change, and it gets points at its sides to do that.
Points reshape(const Points& points, const Reshape& r, float rest);
/// The same for the `selected` points only. They stop at the points that stay, so points never change places. `moved`
/// gets their new indices.
Points reshapePoints(const Points& points, const autoEdits::Selection& selected, const Reshape& r,
                     autoEdits::Selection* moved = nullptr);

/// `r` as far as it can go in time before one of the `selected` points meets a point that stays. With none
/// selected, the box itself (a bare piece of line) stays between the points around it.
Reshape betweenNeighbours(const Points& points, const autoEdits::Selection& selected, const Reshape& r);
/// The same for all the points in the part.
Reshape withinCurve(const Points& points, const Reshape& r);

/// The lowest and highest value of a curve over a span: what its box hugs.
struct Extent {
    float lo = 1, hi = 0;

    bool empty() const { return hi < lo; }
    void add(float v) {
        lo = v < lo ? v : lo;
        hi = v > hi ? v : hi;
    }
};
Extent extentOf(const Points& points, Part part, float rest);
Extent extentOf(const Points& points, const autoEdits::Selection& selected);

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

/// The toolbox's Shapes, which add to the curve under them, and Fade, which has the same handles but scales the curve
/// toward its rest at the part's ends.
enum class ShapeKind { Wobble, Ramp, Swell, Steps, Jitter, Fade };
constexpr int kShapeKinds = 6;
/// "Wobble", "Ramp"...: the button's name, and the undo step's.
const char* shapeName(ShapeKind kind);
/// Whether the shape has a speed handle: Wobble (cycles), Steps (how many) and Jitter (how often it changes).
bool shapeHasRate(ShapeKind kind);
/// Whether the shape has fade in and fade out handles: all but Steps.
bool shapeHasFades(ShapeKind kind);
/// Whether the shape can fall instead of rise: Ramp and Steps.
bool shapeHasDirection(ShapeKind kind);
/// Whether the shape has a depth: all but Fade.
bool shapeHasDepth(ShapeKind kind);
/// Whether choosing `next` while `live` is on the curve swaps the one for the other. Fade works on what is there, so
/// the live shape is kept first, and a live Fade is kept before a shape is added.
bool swapsShape(ShapeKind live, ShapeKind next);
/// The speed handle's words: "6 cycles", "4 steps", "16 changes".
std::string rateText(ShapeKind kind, double rate);
/// Its number alone: "6", or "6.3".
std::string rateNumber(double rate);
/// `rate` as the shape can have it on `part`: whole numbers, or tenths of a cycle for a slower Wobble when `fine`;
/// from its lowest to `maxRate`.
double snapRate(ShapeKind kind, double rate, bool fine, Part part);
/// The most cycles, steps or changes a shape has on `part`: 16 a beat, never under 64, and 1024 at most.
double maxRate(Part part);
/// Where dragging the speed handle by `steps` takes it from `start`: one more per step while it is slow, then twice as
/// fast every few steps, so hundreds are as near as ten.
double draggedRate(double start, double steps);

/// A shape placed on a part and still live: its handles move it until it is kept as points. It lives in the editor,
/// never in the song, so moving a handle changes nothing that plays.
struct LiveShape {
    ShapeKind kind = ShapeKind::Wobble;
    Part part;
    Tick fadeIn = 0, fadeOut = 0; // ticks from each edge over which the shape grows from nothing
    float depth = 0.25f;          // how far it moves, in 0..1 of the range; below 0 it goes the other way
    double rate = 4;              // cycles (tenths too), steps or changes across the part
    uint32_t seed = 1;            // Jitter's random values
    bool falling = false;         // Ramp and Steps: starts at its full depth and comes back to the curve

    bool operator==(const LiveShape& o) const {
        return kind == o.kind && part == o.part && fadeIn == o.fadeIn && fadeOut == o.fadeOut && depth == o.depth &&
               rate == o.rate && seed == o.seed && falling == o.falling;
    }
};
/// Places a shape on a part with its starting handles: Wobble about a cycle a beat (2 to 16), fading in over its
/// first 40%; Jitter two changes a beat (4 to 32); four Steps; a Fade in
/// and out over a quarter each.
LiveShape placeShape(ShapeKind kind, Part part, uint32_t seed);
/// `part` with one edge (its start when `from`) moved to `at`, inside `bounds` and at least one tick long.
Part withEdge(Part part, bool from, Tick at, Part bounds);
/// `part` moved by `by` ticks, its length kept, stopping at `bounds`.
Part movedPart(Part part, Tick by, Part bounds);
/// The shape stretched or moved onto another part: depth and speed stay, and its fades shrink only when they no
/// longer fit, its speed only when the part is too short for it.
LiveShape onNewPart(LiveShape shape, Part part);
/// The same shape, another kind: the part, fades and depth stay; the speed starts again.
LiveShape changeShape(const LiveShape& shape, ShapeKind kind);
/// What the shape adds to a curve that has `value` at `t`, in 0..1 of the range: 0 outside its part. Wobble and Jitter
/// swing both ways around the curve; where it runs too near an end of the range, only away from that end.
float shapeAt(const LiveShape& shape, double t, float value);
/// The curve's `value` at `t` with the shape on it, 0..1: what plays and what is drawn.
float withShape(const LiveShape& shape, double t, float value, float rest);
/// How far below and above the curve the shape reaches at most: `lo` at or under 0, `hi` at or over it.
Extent swingOf(const LiveShape& shape);
/// Whether the shape has room to swing in full above and below a curve that stays inside `e`.
bool swingsBothWays(const Extent& e, const LiveShape& shape);
/// The values the curve inside `e` can reach with the shape on it: what the shape's box goes around.
Extent withSwing(Extent e, const LiveShape& shape, float rest);
/// The curve with the shape added, as points: what Keep makes. Within 1% of the curve plus shapeAt, times `detail`: a
/// curve whose range is far wider than its moves (Pitch, ±48 semitones) asks for less than 1.
Points bakeShape(const Points& points, const LiveShape& shape, float rest, float detail = 1);
/// The same, kept only over `within` (inside the shape's part): a note under a part takes the slice of the shape
/// that crosses it, with the shape's phase and fades as they are across the whole part.
Points bakeShapeIn(const Points& points, const LiveShape& shape, float rest, Part within, float detail = 1);

/// The points of `points` inside the part, by index: what a part selects.
autoEdits::Selection pointsIn(const Points& points, Part part);

/// What is picked on a curve: a part of time, or points by index. A part goes before points; neither: nothing.
struct Pick {
    Part part;
    autoEdits::Selection points;

    bool empty() const { return part.empty() && points.empty(); }
};
/// The points whose line Hold, Straight and Curved set when `picked` are picked. A line belongs to the point it starts
/// at, so that is every picked point but the last of neighbours picked together: two neighbours mean the line between
/// them. The curve's last point has no line of its own and stands for the one that leads to it.
autoEdits::Selection lineStarts(const Points& points, const autoEdits::Selection& picked);
/// Calls `line` with the first point of each line that is picked, out of `count` points. `on` says which points are
/// picked, `time` when each one is. Points at one time (a jump) count as one place, whose line starts at the last of
/// them. It takes no memory, so a toolbox can ask every frame.
template <class Time, class On, class Line>
void eachLine(size_t count, Time time, On on, Line line) {
    struct Place {
        size_t last = 0;
        bool on = false;
    };
    auto placeAt = [&](size_t i) {
        Place p{i, on(i)};
        while (p.last + 1 < count && time(p.last + 1) == time(i))
            p.on = on(++p.last) || p.on;
        return p;
    };
    if (count == 0)
        return;
    std::optional<Place> before;
    for (Place here = placeAt(0);;) {
        bool last = here.last + 1 >= count;
        Place next = last ? Place() : placeAt(here.last + 1);
        if (here.on && !last && (!before || !before->on || next.on))
            line(here.last);
        else if (here.on && last && before)
            line(before->last);
        if (last)
            return;
        before = here;
        here = next;
    }
}

/// The one kind several lines have in common, if they do.
class SharedKind {
  public:
    /// Counts one more line.
    void add(CurveType kind) {
        mixed = mixed || (first && *first != kind);
        first = kind;
    }
    /// The kind they all have; nothing when they differ or there are none.
    std::optional<CurveType> kind() const { return mixed ? std::nullopt : first; }

  private:
    std::optional<CurveType> first;
    bool mixed = false;
};

/// The line kind Hold, Straight or Curved gives; none for the other changes.
std::optional<CurveType> kindOf(Change change);
/// The kind all the lines of what is picked have (of the whole curve with nothing picked), or nothing when they differ.
std::optional<CurveType> kindOf(const Points& points, const Pick& pick);
/// Sets the lines that start at `starts`. Hold also turns a jump made of two points into one point; `picked` follows.
Points setKind(const Points& points, const autoEdits::Selection& starts, CurveType kind,
               autoEdits::Selection* picked = nullptr);
/// The kind a new point at `t` gets: that of the line it is put on, or `first` with no point before it.
CurveType kindAt(const Points& points, Tick t, CurveType first);
/// The span Smooth, Simplify and Copy take for picked points: from the first to the last, or around a single one to
/// its neighbours.
Part stretchOf(const Points& points, const autoEdits::Selection& picked);
/// Applies `change` to exactly what is picked, or to the whole curve with nothing picked. `after`: the points that
/// are picked then (none for a part, which finds its own).
Points applyTo(const Points& points, const Pick& pick, Change change, float rest, Tick grid, float detail = 1,
               autoEdits::Selection* after = nullptr);
/// The stretches of the line applyTo would change, to show them before the button is pressed.
std::vector<Part> reachOf(const Points& points, const Pick& pick, Change change);

} // namespace tessera::curveEdits
