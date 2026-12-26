#include "doctest.h"

#include "../src/model/CurveEdits.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace tessera;
using namespace tessera::curveEdits;

namespace {

AutoPoint pt(Tick t, float v, CurveType curve = CurveType::Linear, float tension = 0) {
    AutoPoint p;
    p.t = t;
    p.value = v;
    p.curve = curve;
    p.tension = tension;
    return p;
}

float at(const Points& points, double t, float rest = 0) {
    size_t cursor = 0;
    return evaluateAt(points, t, cursor, rest);
}

/// A lane with a bit of everything: a bend, a step, an S-curve.
Points mixed() {
    return {pt(0, 0.2f), pt(960, 0.8f, CurveType::Linear, 0.4f), pt(1920, 0.3f, CurveType::Hold),
            pt(2880, 0.6f, CurveType::SCurve), pt(3840, 0.1f)};
}

const Change kAll[] = {Change::Smooth, Change::Simplify, Change::Quantize, Change::Reverse, Change::Invert,
                       Change::Clear,  Change::Hold,     Change::Straight, Change::Curved};

} // namespace

TEST_CASE("curve edits: no edit moves the curve outside its part") {
    Points before = mixed();
    Part part{700, 2500};
    for (Change change : kAll) {
        CAPTURE(changeName(change));
        Points after = apply(before, part, change, 0, 240);
        for (Tick t = 0; t <= 4000; t += 10)
            if (t < part.from || t > part.to)
                CHECK(at(after, double(t)) == doctest::Approx(at(before, double(t))).epsilon(1e-4));
    }
    // The box moves the points in the part and nothing past the points around them.
    for (float factor : {0.f, 0.5f, 2.f}) {
        Points after = reshape(before, Reshape{part, part, 0.5f, factor, factor}, 0.5f);
        CHECK(after.size() == before.size());
        for (Tick t : {0, 2880, 3000, 3840})
            CHECK(at(after, double(t)) == doctest::Approx(at(before, double(t))).epsilon(1e-4));
    }
}

TEST_CASE("curve edits: invert, scale and a move up change the part itself") {
    Points line = {pt(0, 0.2f), pt(1000, 0.6f)};
    Part part{250, 750};
    Points inverted = apply(line, part, Change::Invert, 0, 0);
    CHECK(at(inverted, 500) == doctest::Approx(1 - 0.4f));
    CHECK(at(inverted, 260) == doctest::Approx(1 - at(line, 260)).epsilon(1e-3));
    // Scale moves toward its anchor: here 0.5, the middle of a -5..5 V lane.
    Points scaled = reshape(line, Reshape{part, part, 0.5f, 0.5f, 0.5f}, 0.5f);
    CHECK(at(scaled, 500) == doctest::Approx(0.5f + (0.4f - 0.5f) * 0.5f));
    Points up = reshape(line, Reshape{part, part, 0, 1, 1, 0.25f}, 0);
    CHECK(at(up, 500) == doctest::Approx(0.65f));
    // Values stay in the range.
    CHECK(at(reshape(line, Reshape{part, part, 0, 1, 1, 2.f}, 0), 500) == doctest::Approx(1));
    CHECK(at(reshape(line, Reshape{part, part, 0, 10, 10}, 0), 500) == doctest::Approx(1));
}

TEST_CASE("curve box: moving a part moves its points, and the lines around it stretch or get shorter") {
    // A step down and a step up on straight lines, each made of two points at one time.
    Points steps = {pt(0, 0.6f), pt(200, 0.6f), pt(200, 0.2f), pt(1000, 0.2f), pt(1000, 0.4f), pt(2000, 0.4f)};
    Part part{850, 1150};
    Points earlier = reshape(steps, Reshape{part, Part{450, 750}}, 0);
    REQUIRE(earlier.size() == steps.size()); // no points at the sides of the box
    CHECK(earlier[3].t == 600);
    CHECK(earlier[4].t == 600);
    for (Tick t : {250, 500, 599})
        CHECK(at(earlier, double(t)) == doctest::Approx(0.2f)); // the lower line, shorter
    for (Tick t : {600, 900, 1000, 1500})
        CHECK(at(earlier, double(t)) == doctest::Approx(0.4f)); // the upper one, longer

    // Up: the points in the box and nothing else.
    Points up = reshape(steps, Reshape{part, part, 0, 1, 1, 0.1f}, 0);
    REQUIRE(up.size() == steps.size());
    CHECK(up[3].value == doctest::Approx(0.3f));
    CHECK(up[2].value == doctest::Approx(0.2f));

    // A peak made wider by its side.
    Points peak = {pt(0, 0.2f), pt(200, 0.2f), pt(300, 0.8f), pt(400, 0.2f), pt(1000, 0.2f)};
    Points wider = reshape(peak, Reshape{Part{200, 400}, Part{200, 600}}, 0);
    CHECK(at(wider, 400) == doctest::Approx(0.8f));
    CHECK(at(wider, 300) == doctest::Approx(0.5f));
    CHECK(at(wider, 700) == doctest::Approx(0.2f));
    CHECK(wider.size() == peak.size());
    CHECK(reshape(peak, Reshape{part, part}, 0) == peak);
}

TEST_CASE("curve box: the points in it stop at the points around it") {
    Points p = {pt(0, 0), pt(100, 1), pt(300, 0.5f), pt(400, 0.6f), pt(500, 0)};
    Part part{250, 450};
    Reshape far{part, Part{0, 200}};
    Reshape stopped = withinCurve(p, far);
    CHECK(stopped.to == Part{50, 250}); // the point at 300 met the one at 100
    Points moved = reshape(p, far, 0);
    CHECK(moved[2].t == 100);
    CHECK(moved[3].t == 200);
    CHECK(moved == reshape(p, stopped, 0));
    CHECK(withinCurve(p, Reshape{part, Part{900, 1100}}).to == Part{350, 550});
    // A side dragged far stops too, and never turns points round.
    Points stretched = reshape(p, Reshape{part, Part{250, 2000}}, 0);
    CHECK(stretched[3].t <= 500);
    CHECK(stretched[2].t <= stretched[3].t);
    // Picked points stop at the ones between them that stay.
    autoEdits::Selection after;
    Points some = reshapePoints(p, {1, 3}, Reshape{Part{100, 400}, Part{1000, 1300}}, &after);
    CHECK(some[1].t == 200);
    CHECK(some[3].t == 500);
    CHECK(after == autoEdits::Selection{1, 3});
}

TEST_CASE("curve box: a bare piece of line gets points only when its values change") {
    Points line = {pt(0, 0.2f), pt(1000, 0.2f)};
    Part part{200, 400};
    CHECK(reshape(line, Reshape{part, Part{500, 700}}, 0) == line);
    // A corner dragged sideways scales by just about nothing: still no points.
    CHECK(reshape(line, Reshape{part, Part{100, 400}, 0.2f, 1.0000001f, 1.3f}, 0) == line);
    // The box of a bare piece stays between the points around it.
    CHECK(withinCurve(line, Reshape{part, Part{900, 1100}}).to == Part{800, 1000});
    CHECK(withinCurve(line, Reshape{part, Part{200, 1500}}).to == Part{200, 1000});
    Points up = reshape(line, Reshape{part, part, 0, 1, 1, 0.3f}, 0);
    CHECK(at(up, 300) == doctest::Approx(0.5f));
    CHECK(at(up, 100) == doctest::Approx(0.2f));
    CHECK(at(up, 600) == doctest::Approx(0.2f));
}

TEST_CASE("curve kinds: Hold turns a jump of two points into one step point") {
    using S = autoEdits::Selection;
    Points steps = {pt(0, 0.6f), pt(200, 0.6f), pt(200, 0.2f), pt(1000, 0.2f), pt(1000, 0.4f)};
    // One jump, picked by its two points: one point stays, and it stays picked. The line after it is held up to the
    // next jump, which so needs one point too.
    S after;
    Points one = applyTo(steps, {{}, {1, 2}}, Change::Hold, 0, 0, 1, &after);
    REQUIRE(one.size() == 3);
    CHECK(after == S{1});
    CHECK(one[0].curve == CurveType::Hold);
    CHECK(one[1].curve == CurveType::Hold);
    // The whole curve: a point a step. Nothing sounds different.
    Points all = applyTo(steps, {}, Change::Hold, 0, 0);
    CHECK(all.size() == 3);
    // A box around a jump does the same, with no points at its sides.
    Points boxed = applyTo(steps, {Part{150, 250}, {}}, Change::Hold, 0, 0);
    CHECK(boxed == one);
    for (const Points& p : {one, all})
        for (Tick t = 0; t < 1200; t += 50)
            CHECK(at(p, double(t)) == doctest::Approx(at(steps, double(t))));
    // Moving that one point moves the step.
    Points moved = autoEdits::movePoints(all, {1}, 300, 0);
    CHECK(at(moved, 499) == doctest::Approx(0.6f));
    CHECK(at(moved, 500) == doctest::Approx(0.2f));
    // A line that slopes into the jump keeps its slope and both points.
    Points slope = {pt(0, 0), pt(200, 0.6f), pt(200, 0.2f), pt(400, 0.2f)};
    CHECK(applyTo(slope, {{}, {2}}, Change::Hold, 0, 0).size() == 4);
}

TEST_CASE("curve kinds: the lit button and the kind of a new point") {
    Points p = {pt(0, 0, CurveType::Hold), pt(100, 1, CurveType::Hold), pt(200, 0.5f), pt(300, 0)};
    CHECK(kindOf(p, {{}, {0}}) == CurveType::Hold);
    CHECK(kindOf(p, {{}, {2}}) == CurveType::Linear);
    CHECK(!kindOf(p, {}).has_value()); // mixed
    CHECK(!kindOf(Points{}, {}).has_value());
    CHECK(kindOf(Points{pt(0, 0.5f, CurveType::Hold)}, {}) == CurveType::Hold);
    CHECK(kindAt(p, 150, CurveType::Linear) == CurveType::Hold);
    CHECK(kindAt(p, 250, CurveType::Hold) == CurveType::Linear);
    CHECK(kindAt({}, 50, CurveType::Hold) == CurveType::Hold);
    CHECK(applyTo({pt(0, 0.5f)}, {}, Change::Hold, 0, 0)[0].curve == CurveType::Hold);
}

TEST_CASE("curve box: a tilt runs from one factor to the other, and picked points move alone") {
    Points p = {pt(100, 1), pt(200, 0.5f), pt(300, 1), pt(400, 0.3f)};
    Part all{100, 300};
    Points t = reshape(p, Reshape{all, all, 0, 0, 1}, 0);
    CHECK(at(t, 200) == doctest::Approx(0.25f));
    CHECK(at(t, 299) == doctest::Approx(1).epsilon(0.02));

    autoEdits::Selection moved;
    Points s = reshapePoints(p, {0, 1, 2}, Reshape{all, Part{100, 500}, 0, 0.5f, 0.5f}, &moved);
    REQUIRE(s.size() == 4);
    CHECK(s[0].value == doctest::Approx(0.5f));
    CHECK(s[2].t == 400);
    CHECK(s[3].t == 400);
    CHECK(s[3].value == doctest::Approx(0.3f)); // the point that was not picked stays, and stops the others
    CHECK(moved == autoEdits::Selection{0, 1, 2});
}

TEST_CASE("curve box: it hugs the curve, and a live shape as far as it swings") {
    Points curve = {pt(0, 0), pt(1000, 1), pt(2000, 0.4f)};
    Extent e = extentOf(curve, Part{250, 1500}, 0);
    CHECK(e.lo == doctest::Approx(0.25f));
    CHECK(e.hi == doctest::Approx(1));
    CHECK(extentOf(curve, Part{}, 0).empty());
    for (ShapeKind kind : {ShapeKind::Wobble, ShapeKind::Ramp, ShapeKind::Swell, ShapeKind::Steps, ShapeKind::Jitter})
        for (float rest : {0.f, 0.5f, 1.f})
            for (float depth : {0.3f, -0.3f}) {
                LiveShape shape = placeShape(kind, Part{0, 960}, 7);
                shape.depth = depth;
                Extent swing = swingOf(shape);
                for (int i = 0; i <= 200; i++) {
                    float v = shapeAt(shape, 960.0 * i / 200, rest);
                    CHECK(v >= swing.lo - 1e-4f);
                    CHECK(v <= swing.hi + 1e-4f);
                }
            }
}

TEST_CASE("curve edits: an empty curve gets a block at its rest flipped, and nothing else") {
    Points none;
    Points inverted = apply(none, Part{480, 960}, Change::Invert, 0.5f, 0);
    CHECK(at(inverted, 100, 0.5f) == doctest::Approx(0.5f));
    CHECK(at(inverted, 700, 0.5f) == doctest::Approx(0.5f)); // 1 - 0.5
    CHECK(at(apply(none, Part{480, 960}, Change::Invert, 0.2f, 0), 700, 0.2f) == doctest::Approx(0.8f));
    CHECK(at(apply(none, Part{480, 960}, Change::Invert, 0.2f, 0), 1200, 0.2f) == doctest::Approx(0.2f));
}

TEST_CASE("curve edits: nothing changes when the edit changes nothing") {
    Points line = {pt(0, 0.2f), pt(1000, 0.6f)};
    CHECK(apply(line, Part{200, 800}, Change::Straight, 0, 0) == line);
    CHECK(apply(line, Part{200, 800}, Change::Smooth, 0, 0) == line);
    CHECK(reshape(line, Reshape{Part{200, 800}, Part{200, 800}}, 0) == line);
    CHECK(apply(line, Part{}, Change::Invert, 0, 0) == line);
}

TEST_CASE("curve edits: clear leaves a straight line between the part's edges") {
    Points wave = {pt(0, 0), pt(100, 1), pt(200, 0), pt(300, 1), pt(400, 0)};
    Points cleared = apply(wave, Part{50, 350}, Change::Clear, 0, 0);
    CHECK(at(cleared, 50) == doctest::Approx(0.5f));
    CHECK(at(cleared, 200) == doctest::Approx(0.5f)); // halfway from 0.5 to 0.5
    CHECK(at(cleared, 350) == doctest::Approx(0.5f));
    CHECK(at(cleared, 25) == doctest::Approx(0.25f));
    for (const AutoPoint& p : cleared)
        CHECK((p.t <= 50 || p.t >= 350));
}

TEST_CASE("curve edits: reverse plays the part backwards") {
    Points ramp = {pt(0, 0), pt(1000, 1)};
    Points reversed = apply(ramp, Part{200, 600}, Change::Reverse, 0, 0);
    for (Tick d : {50, 100, 300})
        CHECK(at(reversed, double(200 + d)) == doctest::Approx(at(ramp, double(600 - d))).epsilon(1e-3));
}

TEST_CASE("curve edits: quantize moves the points inside onto the grid and keeps the edges") {
    Points p = {pt(0, 0), pt(130, 0.5f), pt(370, 1), pt(1000, 0)};
    Points q = apply(p, Part{0, 1000}, Change::Quantize, 0, 120);
    REQUIRE(q.size() == 4);
    CHECK(q[1].t == 120);
    CHECK(q[2].t == 360);
    CHECK(q.front().t == 0);
    CHECK(q.back().t == 1000);
}

TEST_CASE("curve edits: simplify keeps the shape with fewer points") {
    Points dense;
    for (Tick t = 0; t <= 1920; t += 10)
        dense.push_back(pt(t, 0.5f + 0.4f * float(std::sin(double(t) / 1920 * 2 * M_PI))));
    Points simple = apply(dense, Part{0, 1920}, Change::Simplify, 0, 0);
    CHECK(simple.size() < dense.size() / 10);
    for (Tick t = 0; t <= 1920; t += 5)
        CHECK(std::fabs(at(simple, double(t)) - at(dense, double(t))) < 0.03f);
    // Steps stay steps.
    Points steps = {pt(0, 0.2f, CurveType::Hold), pt(100, 0.6f, CurveType::Hold), pt(200, 0.6f, CurveType::Hold),
                    pt(300, 0.1f)};
    Points kept = apply(steps, Part{0, 300}, Change::Simplify, 0, 0);
    CHECK(at(kept, 150) == doctest::Approx(0.6f));
    CHECK(at(kept, 50) == doctest::Approx(0.2f));
}

TEST_CASE("curve edits: hold, straight and curved set how the points in the part go on") {
    Points p = {pt(0, 0), pt(100, 1), pt(200, 0), pt(300, 1)};
    Points held = apply(p, Part{0, 200}, Change::Hold, 0, 0);
    CHECK(held[0].curve == CurveType::Hold);
    CHECK(held[1].curve == CurveType::Hold);
    CHECK(held[2].curve == CurveType::Linear); // its segment leaves the part
    Points curved = apply(p, Part{0, 300}, Change::Curved, 0, 0);
    CHECK(curved[1].curve == CurveType::SCurve);
}

TEST_CASE("curve edits: a copied shape fits any part it is pasted on") {
    Points ramp = {pt(0, 0), pt(100, 1), pt(200, 0)};
    CurveShape shape = copyShape(ramp, Part{0, 200}, 0);
    REQUIRE(!shape.empty());
    Points target = {pt(0, 0.5f), pt(2000, 0.5f)};
    Points pasted = pasteShape(target, Part{1000, 1400}, 0, shape);
    CHECK(at(pasted, 1200) == doctest::Approx(1));
    CHECK(at(pasted, 1100) == doctest::Approx(0.5f));
    CHECK(at(pasted, 900) == doctest::Approx(0.5f));
    CHECK(at(pasted, 1500) == doctest::Approx(0.5f));
    // Copying a part of a segment takes the curve as it is there.
    CurveShape half = copyShape(ramp, Part{50, 100}, 0);
    REQUIRE(half.points.size() == 2);
    CHECK(half.points.front().value == doctest::Approx(0.5f));
    CHECK(half.points.back().pos == doctest::Approx(1));
}

TEST_CASE("curve edits: a part picks the points inside it, and a curve with no part acts on all of it") {
    Points p = {pt(0, 0), pt(100, 1), pt(200, 0), pt(300, 1)};
    CHECK(pointsIn(p, Part{50, 200}) == autoEdits::Selection{1, 2});
    CHECK(wholeCurve(p) == Part{0, 300});
    CHECK(wholeCurve({pt(5, 1)}).empty());
}

TEST_CASE("curve edits: smooth rounds a zigzag into a wave of nearly the same height") {
    Points zigzag;
    for (int i = 0; i <= 8; i++)
        zigzag.push_back(pt(Tick(i) * 960, i % 2 ? 1.f : 0.f));
    Points smoothed = apply(zigzag, wholeCurve(zigzag), Change::Smooth, 0, 240);
    REQUIRE(smoothed.size() == zigzag.size());
    for (size_t i = 1; i + 1 < smoothed.size(); i++) {
        CAPTURE(i);
        CHECK(std::fabs(smoothed[i].value - zigzag[i].value) < 0.1f);
        CHECK(smoothed[i].curve == CurveType::SCurve);
    }
    // Jitter much shorter than the grid step is evened out.
    Points jitter = {pt(0, 0.5f), pt(40, 0.6f), pt(80, 0.4f), pt(120, 0.6f), pt(160, 0.4f), pt(200, 0.5f)};
    Points calm = apply(jitter, wholeCurve(jitter), Change::Smooth, 0, 240);
    for (size_t i = 1; i + 1 < calm.size(); i++)
        CHECK(std::fabs(calm[i].value - 0.5f) < 0.06f);
}

TEST_CASE("performance: every curve edit on a 2,000-point lane fits well inside one frame") {
    Points lane;
    for (int i = 0; i < 2000; i++)
        lane.push_back(pt(Tick(i) * 120, 0.5f + 0.4f * float(std::sin(i * 0.37)),
                          i % 3 == 0   ? CurveType::SCurve
                          : i % 7 == 0 ? CurveType::Hold
                                       : CurveType::Linear));
    auto msOf = [](auto run) {
        auto start = std::chrono::steady_clock::now();
        run();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    double worst = 0;
    for (Part part : {wholeCurve(lane), Part{40000, 160000}})
        for (Change change : kAll) {
            double ms = msOf([&] { (void)apply(lane, part, change, 0, 240); });
            CAPTURE(changeName(change));
            worst = std::max(worst, ms);
        }
    // The box runs on every mouse move of a drag, so it must cost next to nothing.
    double drag = msOf([&] {
                      for (int k = 0; k < 10; k++) {
                          Part all = wholeCurve(lane);
                          (void)reshape(lane, Reshape{all, all, 0.5f, 1.2f, 1.2f}, 0.5f);
                          (void)reshape(lane, Reshape{all, Part{all.from, all.to / 2}, 0, 1, 1, 0.05f}, 0);
                      }
                  }) /
                  10;
    double paste = msOf([&] {
        CurveShape shape = copyShape(lane, wholeCurve(lane), 0);
        (void)pasteShape(lane, Part{1000, 200000}, 0, shape);
    });
    MESSAGE("2,000 points: slowest edit " << worst << " ms, a box drag step " << drag << " ms, copy + paste " << paste
                                          << " ms");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    CHECK(worst < 8); // half a 60 fps frame; measured 21 Dec at -O3: 1.1 to 1.3 ms, drag 0.1 ms, paste 0.15 ms
    CHECK(drag < 1);
    CHECK(paste < 8);
#endif
}

namespace {

const ShapeKind kShapes[] = {ShapeKind::Wobble, ShapeKind::Ramp, ShapeKind::Swell, ShapeKind::Steps, ShapeKind::Jitter};

/// How far the kept points stray from the curve plus the live shape, sampled across the part.
float bakeError(const Points& base, const LiveShape& s, float rest) {
    Points baked = bakeShape(base, s, rest);
    float worst = 0;
    for (Tick t = s.part.from; t <= s.part.to; t += 7) {
        float want = std::clamp(at(base, double(t), rest) + shapeAt(s, double(t), at(base, double(t), rest)), 0.f, 1.f);
        worst = std::max(worst, std::fabs(at(baked, double(t), rest) - want));
    }
    return worst;
}

} // namespace

TEST_CASE("shapes: each adds to the curve inside its part only, and keeping it stays close") {
    Points base = {pt(0, 0.4f), pt(3000, 0.6f), pt(7000, 0.5f)}; // the part crosses the point at 3000
    Part part{960, 5760};
    for (ShapeKind kind : kShapes)
        for (bool fades : {false, true}) {
            CAPTURE(shapeName(kind));
            CAPTURE(fades);
            LiveShape s = placeShape(kind, part, 7);
            s.fadeIn = s.fadeOut = fades ? 960 : 0;
            CHECK(shapeAt(s, 900, 0.5f) == 0);
            CHECK(shapeAt(s, 5800, 0.5f) == 0);
            // A wobble gives up a little of its exact sine for points on its peaks and dips.
            CHECK(bakeError(base, s, 0.5f) < (kind == ShapeKind::Wobble ? 0.125f * s.depth : 0.01f));
            Points baked = bakeShape(base, s, 0.5f);
            for (Tick t : {0, 500, 900, 5800, 6500, 7000})
                CHECK(at(baked, double(t)) == doctest::Approx(at(base, double(t))).epsilon(1e-4));
            if (fades && shapeHasFades(kind)) {
                CHECK(shapeAt(s, 960, 0.5f) == doctest::Approx(0).epsilon(1e-6));
                CHECK(shapeAt(s, 5760, 0.5f) == doctest::Approx(0).epsilon(1e-6));
            }
        }
}

TEST_CASE("shapes: negative depth goes the other way, and an end-resting range swings one way") {
    Part part{0, 3840};
    LiveShape ramp = placeShape(ShapeKind::Ramp, part, 1);
    ramp.depth = -0.5f;
    CHECK(shapeAt(ramp, 3840, 0.5f) == doctest::Approx(-0.5f));
    LiveShape swell = placeShape(ShapeKind::Swell, part, 1);
    swell.depth = -0.4f;
    CHECK(shapeAt(swell, 1920, 0.5f) == doctest::Approx(-0.4f));
    LiveShape wobble = placeShape(ShapeKind::Wobble, part, 1);
    wobble.fadeIn = 0;
    float low = 1, high = -1;
    for (Tick t = 0; t <= 3840; t += 10) {
        low = std::min(low, shapeAt(wobble, double(t), 0));
        high = std::max(high, shapeAt(wobble, double(t), 0.5f));
    }
    CHECK(low >= 0); // rests at the bottom: up only
    CHECK(high > 0.2f);
    float lowMid = 1;
    for (Tick t = 0; t <= 3840; t += 10)
        lowMid = std::min(lowMid, shapeAt(wobble, double(t), 0.5f));
    CHECK(lowMid < -0.2f); // rests in the middle: both ways
    LiveShape jitter = placeShape(ShapeKind::Jitter, part, 3);
    for (Tick t = 0; t <= 3840; t += 10)
        CHECK(shapeAt(jitter, double(t), 1) <= 0); // rests at the top: down only
}

TEST_CASE("shapes: steps jump at each step, the speed handle counts, and a new kind keeps the part, fades and depth") {
    Points flat = {pt(0, 0.2f), pt(4000, 0.2f)};
    LiveShape steps = placeShape(ShapeKind::Steps, Part{0, 3840}, 1);
    steps.rate = 4;
    steps.depth = 0.6f;
    Points baked = bakeShape(flat, steps, 0);
    CHECK(at(baked, 100) == doctest::Approx(0.2f));
    CHECK(at(baked, 1000) == doctest::Approx(0.4f));
    CHECK(at(baked, 3800) == doctest::Approx(0.8f));
    CHECK(rateText(ShapeKind::Steps, 4) == "4 steps");
    CHECK(rateText(ShapeKind::Wobble, 1) == "1 cycle");
    CHECK(rateText(ShapeKind::Wobble, 4.3) == "4.3 cycles");
    const Part bar{0, 4 * kPpq};
    CHECK(snapRate(ShapeKind::Wobble, 4.31, true, bar) == doctest::Approx(4.3));
    CHECK(snapRate(ShapeKind::Wobble, 4.31, false, bar) == 4);
    CHECK(snapRate(ShapeKind::Steps, 4.31, true, bar) == 4);
    CHECK(snapRate(ShapeKind::Steps, 0, false, bar) == 2);
    CHECK(snapRate(ShapeKind::Wobble, 900, true, bar) == 64);
    LiveShape wobble = placeShape(ShapeKind::Wobble, Part{0, 3840}, 1);
    wobble.depth = -0.3f;
    wobble.fadeOut = 500;
    LiveShape swell = changeShape(wobble, ShapeKind::Swell);
    CHECK(swell.kind == ShapeKind::Swell);
    CHECK(swell.part == wobble.part);
    CHECK(swell.fadeIn == wobble.fadeIn);
    CHECK(swell.fadeOut == 500);
    CHECK(swell.depth == -0.3f);
    // The same seed gives the same jitter, so what you see is what Keep makes.
    LiveShape a = placeShape(ShapeKind::Jitter, Part{0, 3840}, 9), b = a;
    CHECK(bakeShape(flat, a, 0) == bakeShape(flat, b, 0));
}

TEST_CASE("shapes: a longer part takes more cycles, and the speed handle gets to them in a short drag") {
    const Part bar{0, 4 * kPpq}, phrase{0, 64 * kPpq}, song{0, 4000 * kPpq};
    CHECK(maxRate(bar) == 64);
    CHECK(maxRate(phrase) == 1024);
    CHECK(maxRate({0, 32 * kPpq}) == 512);
    CHECK(maxRate(song) == 1024);
    CHECK(maxRate({0, kPpq / 4}) == 64);
    CHECK(snapRate(ShapeKind::Jitter, 5000, false, phrase) == 1024);
    CHECK(snapRate(ShapeKind::Wobble, 300.4, true, phrase) == 300); // tenths only where they are heard

    CHECK(draggedRate(4, 2) == doctest::Approx(6));
    CHECK(draggedRate(4, -3) == doctest::Approx(1));
    CHECK(draggedRate(16, 5) == doctest::Approx(32));
    CHECK(draggedRate(16, 30) == doctest::Approx(1024));
    CHECK(draggedRate(draggedRate(4, 25), -25) == doctest::Approx(4)); // back where it was
    for (double steps = 0; steps < 40; steps += 0.25)
        CHECK(draggedRate(2, steps + 0.25) > draggedRate(2, steps));

    // 512 cycles on eight bars: every one is there after Keep, and a part made too short for them has fewer.
    LiveShape s = placeShape(ShapeKind::Wobble, Part{0, 32 * kPpq}, 1);
    s.rate = 512;
    s.fadeIn = 0;
    Points baked = bakeShape({}, s, 0.5f);
    int crossings = 0;
    for (size_t i = 1; i < baked.size(); i++)
        crossings += (baked[i].value > 0.5f) != (baked[i - 1].value > 0.5f);
    CHECK(crossings >= 1022);
    CHECK(crossings <= 1026);
    CHECK(onNewPart(s, bar).rate == 64);
    CHECK(onNewPart(s, Part{0, 48 * kPpq}).rate == 512);
}

TEST_CASE("performance: keeping a fast wobble on a long part fits inside a frame") {
    Points base;
    for (int i = 0; i < 2000; i++)
        base.push_back(pt(Tick(i) * 120, 0.5f + 0.3f * float(std::sin(i * 0.2))));
    LiveShape s = placeShape(ShapeKind::Wobble, Part{0, 239880}, 1);
    s.rate = 64;
    auto start = std::chrono::steady_clock::now();
    Points baked = bakeShape(base, s, 0.5f);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    MESSAGE("keeping a 64-cycle wobble over 2,000 points: " << ms << " ms, " << baked.size() << " points");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    // Once, on Keep: one 60 fps frame. Measured 22 Dec at -O3: 5 ms on a quiet machine, 7 to 9 ms under load.
    CHECK(ms < 16);
#endif
}

TEST_CASE("performance: the fastest wobble there is can be dragged, and heard, without a stutter") {
    LiveShape s = placeShape(ShapeKind::Wobble, Part{0, 64 * kPpq}, 1);
    s.rate = 1024;
    auto start = std::chrono::steady_clock::now();
    Points baked = bakeShape({}, s, 0.5f);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    MESSAGE("keeping a 1,024-cycle wobble: " << ms << " ms, " << baked.size() << " points");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    CHECK(ms < 16);
#endif
}

TEST_CASE("curve edits: a part's edge stops at the other edge and at the bounds") {
    const Part bounds{0, 4000};
    CHECK(withEdge({1000, 2000}, true, 500, bounds) == Part{500, 2000});
    CHECK(withEdge({1000, 2000}, true, -300, bounds) == Part{0, 2000});
    CHECK(withEdge({1000, 2000}, true, 2500, bounds) == Part{1999, 2000});
    CHECK(withEdge({1000, 2000}, false, 3000, bounds) == Part{1000, 3000});
    CHECK(withEdge({1000, 2000}, false, 9000, bounds) == Part{1000, 4000});
    CHECK(withEdge({1000, 2000}, false, 200, bounds) == Part{1000, 1001});
}

TEST_CASE("curve edits: a moved part keeps its length and stops at the bounds") {
    const Part bounds{0, 4000};
    CHECK(movedPart({1000, 2000}, 500, bounds) == Part{1500, 2500});
    CHECK(movedPart({1000, 2000}, -5000, bounds) == Part{0, 1000});
    CHECK(movedPart({1000, 2000}, 5000, bounds) == Part{3000, 4000});
}

TEST_CASE("curve edits: a stretched shape keeps its depth, speed and fades; a short part shrinks the fades") {
    LiveShape s = placeShape(ShapeKind::Wobble, {0, 1000}, 1);
    s.fadeIn = 400;
    s.fadeOut = 300;
    s.depth = 0.6f;
    s.rate = 7;
    LiveShape wide = onNewPart(s, {0, 4000});
    CHECK(wide.part == Part{0, 4000});
    CHECK(wide.fadeIn == 400);
    CHECK(wide.fadeOut == 300);
    CHECK(wide.depth == 0.6f);
    CHECK(wide.rate == 7);
    LiveShape narrow = onNewPart(s, {0, 500});
    CHECK(narrow.fadeIn == 400);
    CHECK(narrow.fadeOut == 100);
}

TEST_CASE("curve edits: keeping shapes again and again never piles points up at one time") {
    Points points{pt(0, 0.2f), pt(1000, 0.6f), pt(4000, 0.4f)};
    // The same part, parts that share an edge, and parts that overlap.
    const Part parts[] = {{960, 1920}, {960, 1920}, {1920, 2880}, {960, 1920}, {1440, 2400}, {960, 2880}, {960, 1920}};
    for (ShapeKind kind : {ShapeKind::Wobble, ShapeKind::Ramp, ShapeKind::Steps, ShapeKind::Jitter})
        for (const Part& part : parts) {
            points = bakeShape(points, placeShape(kind, part, 1), 0.f);
            for (size_t i = 0; i + 2 < points.size(); i++) {
                CHECK(points[i].t <= points[i + 1].t);
                CHECK_FALSE(points[i].t == points[i + 2].t); // two make a jump; a third does nothing
            }
        }
}

TEST_CASE("curve shapes: a kept wobble has about two points a cycle, on its peaks and dips") {
    LiveShape faded = placeShape(ShapeKind::Wobble, {0, 8 * kPpq}, 1);
    faded.rate = 10;
    faded.fadeIn = faded.fadeOut = 2 * kPpq;
    CHECK(bakeShape({}, faded, 0.5f).size() <= 24);
    CHECK(bakeShape({}, faded, 0.5f, 1 / 24.f).size() <= 24);
    for (float depth : {0.01f, 0.1f, 0.4f}) { // 0.01 is about a semitone on Pitch
        LiveShape s = placeShape(ShapeKind::Wobble, {0, 8 * kPpq}, 1);
        s.fadeIn = s.fadeOut = 0;
        s.rate = 10;
        s.depth = depth;
        for (float detail : {1.f, 1 / 24.f}) {
            Points baked = bakeShape({}, s, 0.5f, detail);
            CAPTURE(depth);
            CAPTURE(detail);
            CHECK(baked.size() >= 20);
            CHECK(baked.size() <= 24);
            size_t cursor = 0;
            float worst = 0;
            for (Tick t = 0; t < 8 * kPpq; t += 7)
                worst = std::max(worst, std::fabs(evaluateAt(baked, double(t), cursor, 0.5f) -
                                                  (0.5f + shapeAt(s, double(t), 0.5f))));
            CHECK(worst <= std::max(0.1f * depth, 0.0045f * detail));
        }
    }
}

TEST_CASE("curve shapes: a wobble of 4.3 cycles stops part of the way through a cycle, live and kept") {
    LiveShape s = placeShape(ShapeKind::Wobble, Part{0, 3840}, 1);
    s.rate = 4.3;
    s.fadeIn = 0;
    s.depth = 0.3f;
    CHECK(shapeAt(s, 3840, 0.5f) == doctest::Approx(0.3 * std::sin(2 * M_PI * 0.3)).epsilon(1e-3));
    CHECK(bakeError({}, s, 0.5f) < 0.125f * s.depth);
}

TEST_CASE("curve shapes: a fade scales what is there toward its rest at both ends, and keeps a wobble's few points") {
    LiveShape wobble = placeShape(ShapeKind::Wobble, Part{0, 7680}, 1);
    wobble.rate = 16;
    wobble.fadeIn = 0;
    wobble.depth = 0.4f;
    Points waves = bakeShape({}, wobble, 0.5f);
    LiveShape fade = placeShape(ShapeKind::Fade, Part{0, 7680}, 1);
    CHECK(fade.fadeIn == 1920);
    CHECK(fade.fadeOut == 1920);
    Points faded = bakeShape(waves, fade, 0.5f);
    CHECK(at(faded, 0, 0.5f) == doctest::Approx(0.5f));
    CHECK(at(faded, 7680, 0.5f) == doctest::Approx(0.5f));
    CHECK(faded.size() <= waves.size() + 6);
    float worst = 0;
    for (Tick t = 0; t <= 7680; t += 7)
        worst =
            std::max(worst, std::fabs(at(faded, double(t)) - withShape(fade, double(t), at(waves, double(t)), 0.5f)));
    CHECK(worst < 0.06f);

    // On a level at 5 V of 0 to 10 V: straight up from 0 V, level, and back. Outside the part nothing moves.
    Points level{pt(0, 0.5f)};
    LiveShape part = placeShape(ShapeKind::Fade, Part{960, 4800}, 1);
    Points out = bakeShape(level, part, 0);
    CHECK(at(out, 900, 0) == doctest::Approx(0.5f));
    CHECK(at(out, 961, 0) == doctest::Approx(0).epsilon(0.01));
    CHECK(at(out, 960 + 480, 0) == doctest::Approx(0.25f).epsilon(0.02));
    CHECK(at(out, 2880, 0) == doctest::Approx(0.5f).epsilon(0.02));
    CHECK(at(out, 4900, 0) == doctest::Approx(0.5f));

    CHECK(swapsShape(ShapeKind::Wobble, ShapeKind::Jitter));
    CHECK_FALSE(swapsShape(ShapeKind::Wobble, ShapeKind::Fade));
    CHECK_FALSE(swapsShape(ShapeKind::Fade, ShapeKind::Ramp));
}

TEST_CASE("curve edits: a fade's box reaches down to rest, a wobble's stays within the range") {
    curveEdits::Extent e;
    e.add(0.6f);
    e.add(0.9f);
    curveEdits::LiveShape fade;
    fade.kind = curveEdits::ShapeKind::Fade;
    fade.part = {0, 960};
    fade.fadeIn = 240;
    fade.fadeOut = 0;
    CHECK(curveEdits::withSwing(e, fade, 0).lo == doctest::Approx(0));
    CHECK(curveEdits::withSwing(e, fade, 0).hi == doctest::Approx(0.9f));
    fade.fadeIn = 0;
    CHECK(curveEdits::withSwing(e, fade, 0).lo == doctest::Approx(0.6f));
    curveEdits::LiveShape wobble;
    wobble.kind = curveEdits::ShapeKind::Wobble;
    wobble.part = {0, 960};
    wobble.depth = 0.25f;
    CHECK(curveEdits::withSwing(e, wobble, 0.5f).lo == doctest::Approx(0.35f));
    CHECK(curveEdits::withSwing(e, wobble, 0.5f).hi == doctest::Approx(1));
}

TEST_CASE("curve edits: a falling ramp or steps starts at full depth and comes back, kept as points too") {
    curveEdits::LiveShape s;
    s.kind = curveEdits::ShapeKind::Ramp;
    s.part = {960, 1920};
    s.depth = 0.5f;
    s.falling = true;
    CHECK(curveEdits::shapeAt(s, 960, 0) == doctest::Approx(0.5f));
    CHECK(curveEdits::shapeAt(s, 1440, 0) == doctest::Approx(0.25f));
    CHECK(curveEdits::shapeAt(s, 1920, 0) == doctest::Approx(0));
    autoEdits::Points kept = curveEdits::bakeShape({}, s, 0);
    size_t cursor = 0;
    for (Tick t = 961; t < 1920; t += 60)
        CHECK(evaluateAt(kept, double(t), cursor, 0) ==
              doctest::Approx(curveEdits::shapeAt(s, double(t), 0)).epsilon(0.02));
    s.kind = curveEdits::ShapeKind::Steps;
    s.rate = 3;
    CHECK(curveEdits::shapeAt(s, 1000, 0) == doctest::Approx(0.5f));
    CHECK(curveEdits::shapeAt(s, 1440, 0) == doctest::Approx(0.25f));
    CHECK(curveEdits::shapeAt(s, 1900, 0) == doctest::Approx(0));
    s.kind = curveEdits::ShapeKind::Swell; // the others have no direction
    CHECK(curveEdits::shapeAt(s, 960, 0) == doctest::Approx(0));
}

TEST_CASE("shapes: a wobble swings both ways around a curve, and turns one way only where the range ends") {
    LiveShape s = placeShape(ShapeKind::Wobble, Part{0, 3840}, 1);
    s.fadeIn = s.fadeOut = 0;
    s.depth = 0.2f;
    auto swing = [&](float value, float rest) {
        Extent e;
        for (Tick t = 0; t <= 3840; t += 4)
            e.add(withShape(s, double(t), value, rest));
        return e;
    };
    // A lane that rests at 0 V, with its curve well above it: the reported case.
    CHECK(swing(0.55f, 0).lo == doctest::Approx(0.35f).epsilon(0.01));
    CHECK(swing(0.55f, 0).hi == doctest::Approx(0.75f).epsilon(0.01));
    CHECK(swing(0, 0).lo == doctest::Approx(0));
    CHECK(swing(0, 0).hi == doctest::Approx(0.2f).epsilon(0.01));
    CHECK(swing(1, 0).lo == doctest::Approx(0.8f).epsilon(0.01));
    // In between it still never passes the end, and always starts and ends on the curve.
    for (ShapeKind kind : {ShapeKind::Wobble, ShapeKind::Jitter})
        for (float depth : {0.2f, -0.2f, 0.9f})
            for (float value = 0; value <= 1; value += 0.05f)
                for (Tick t = 0; t <= 3840; t += 16) {
                    s.kind = kind;
                    s.depth = depth;
                    float v = value + shapeAt(s, double(t), value);
                    CHECK(v >= -1e-5f);
                    CHECK(v <= 1 + 1e-5f);
                }
    s.kind = ShapeKind::Wobble;
    s.depth = 0.2f;
    CHECK(withShape(s, 3840, 0.1f, 0) == doctest::Approx(0.1f));
}

namespace {

/// Five points a beat apart, straight lines between them.
Points fivePoints() {
    Points out;
    for (int i = 0; i < 5; i++) {
        AutoPoint p;
        p.t = i * kPpq;
        p.value = i % 2 ? 0.8f : 0.2f;
        out.push_back(p);
    }
    return out;
}

/// The indices of the points whose line holds.
autoEdits::Selection holding(const Points& points) {
    autoEdits::Selection out;
    for (size_t i = 0; i < points.size(); i++)
        if (points[i].curve == CurveType::Hold)
            out.insert(i);
    return out;
}

} // namespace

TEST_CASE("curve picks: Hold sets the line after one point, and only the lines between neighbours") {
    using S = autoEdits::Selection;
    Points p = fivePoints();
    auto hold = [&](Pick pick) { return holding(applyTo(p, pick, Change::Hold, 0, kPpq / 4)); };
    CHECK(hold({{}, {1}}) == S{1});
    CHECK(hold({{}, {1, 2}}) == S{1});
    CHECK(hold({{}, {1, 2, 3}}) == S{1, 2});
    CHECK(hold({{}, {0, 2}}) == S{0, 2}); // not neighbours: each its own line
    CHECK(hold({{}, {0, 1, 3}}) == S{0, 3});
    CHECK(hold({{}, {4}}) == S{3}); // the last point: the line that leads to it
    CHECK(hold({{}, {3, 4}}) == S{3});
    CHECK(hold({{}, {}}) == S{0, 1, 2, 3, 4});      // nothing picked: the whole curve, and what comes after it
    CHECK(hold({{kPpq, 3 * kPpq}, {}}) == S{1, 2}); // a part
    CHECK(hold({{kPpq - 50, kPpq + 50}, {}}) == S{1}); // around one point: the line after it
    CHECK(hold({{}, {9}}).empty());                 // a pick an undo left behind
}

TEST_CASE("curve picks: the other changes touch only the picked points") {
    Points p = fivePoints();
    autoEdits::Selection after;
    Points inverted = applyTo(p, {{}, {1}}, Change::Invert, 0, kPpq / 4, 1, &after);
    CHECK(inverted[1].value == doctest::Approx(0.2f));
    CHECK(after == autoEdits::Selection{1});
    inverted[1] = p[1];
    CHECK(inverted == p);

    Points cleared = applyTo(p, {{}, {1, 3}}, Change::Clear, 0, kPpq / 4, 1, &after);
    CHECK(cleared.size() == 3);
    CHECK(after.empty());

    Points off = p;
    off[1].t += 50;
    off[2].t += 50;
    Points grid = applyTo(off, {{}, {2}}, Change::Quantize, 0, kPpq, 1, &after);
    CHECK(grid[1].t == off[1].t);
    CHECK(grid[2].t == 2 * kPpq);
    CHECK(after == autoEdits::Selection{2});

    // Onto a place another point has: the picked one takes it.
    Points close = p;
    close[2].t = kPpq + 40;
    Points merged = applyTo(close, {{}, {2}}, Change::Quantize, 0, kPpq, 1, &after);
    REQUIRE(merged.size() == 4);
    CHECK(merged[1].t == kPpq);
    CHECK(merged[1].value == doctest::Approx(p[2].value));
    CHECK(after == autoEdits::Selection{1});

    CHECK(applyTo(p, {{}, {2}}, Change::Reverse, 0, kPpq) == p); // one point alone has nothing to turn round
    Points smooth = applyTo(p, {{}, {2}}, Change::Smooth, 0, kPpq / 4);
    CHECK(!(smooth == p));
    CHECK(smooth.front() == p.front());
    CHECK(smooth.back() == p.back());
}

TEST_CASE("curve picks: what lights up is what changes") {
    Points p = fivePoints();
    auto reach = [&](Pick pick, Change change) { return reachOf(p, pick, change); };
    using Parts = std::vector<Part>;
    CHECK(reach({}, Change::Hold) == Parts{{0, 4 * kPpq}});
    CHECK(reach({{}, {1}}, Change::Hold) == Parts{{kPpq, 2 * kPpq}});
    CHECK(reach({{}, {0, 2}}, Change::Curved) == Parts{{0, kPpq}, {2 * kPpq, 3 * kPpq}});
    CHECK(reach({{}, {1}}, Change::Invert) == Parts{{0, 2 * kPpq}});
    CHECK(reach({{}, {1}}, Change::Reverse).empty());
    CHECK(reach({{kPpq, 2 * kPpq}, {}}, Change::Clear) == Parts{{kPpq, 2 * kPpq}});
    // Nothing outside the lit stretches moves, whatever the button.
    for (Change change : {Change::Smooth, Change::Simplify, Change::Quantize, Change::Reverse, Change::Invert,
                          Change::Clear, Change::Hold, Change::Straight, Change::Curved})
        for (const autoEdits::Selection& picked :
             {autoEdits::Selection{1}, autoEdits::Selection{1, 2}, autoEdits::Selection{0, 3}}) {
            Points after = applyTo(p, {{}, picked}, change, 0, kPpq / 4);
            Parts lit = reach({{}, picked}, change);
            for (Tick t = 0; t < 4 * kPpq; t += 30) {
                if (std::any_of(lit.begin(), lit.end(), [t](const Part& s) { return t >= s.from && t <= s.to; }))
                    continue;
                size_t a = 0, b = 0;
                CHECK(evaluateAt(after, double(t), a, 0) == doctest::Approx(evaluateAt(p, double(t), b, 0)));
            }
        }
}
