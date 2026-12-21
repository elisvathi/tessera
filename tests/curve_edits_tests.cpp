#include "doctest.h"

#include "../src/model/CurveEdits.hpp"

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
    for (float factor : {0.f, 0.5f, 2.f}) {
        Points after = scale(before, part, 0.5f, factor);
        for (Tick t : {0, 300, 690, 2510, 3000, 3840})
            CHECK(at(after, double(t)) == doctest::Approx(at(before, double(t))).epsilon(1e-4));
    }
    Points moved = offset(before, part, 0.1f);
    for (Tick t : {0, 300, 690, 2510, 3000, 3840})
        CHECK(at(moved, double(t)) == doctest::Approx(at(before, double(t))).epsilon(1e-4));
}

TEST_CASE("curve edits: invert, scale and offset change the part itself") {
    Points line = {pt(0, 0.2f), pt(1000, 0.6f)};
    Part part{250, 750};
    Points inverted = apply(line, part, Change::Invert, 0, 0);
    CHECK(at(inverted, 500) == doctest::Approx(1 - 0.4f));
    CHECK(at(inverted, 260) == doctest::Approx(1 - at(line, 260)).epsilon(1e-3));
    // Scale moves toward the rest: here 0.5, the middle of a -5..5 V lane.
    Points scaled = scale(line, part, 0.5f, 0.5f);
    CHECK(at(scaled, 500) == doctest::Approx(0.5f + (0.4f - 0.5f) * 0.5f));
    Points up = offset(line, part, 0.25f);
    CHECK(at(up, 500) == doctest::Approx(0.65f));
    // Values stay in the range.
    CHECK(at(offset(line, part, 2.f), 500) == doctest::Approx(1));
    CHECK(at(scale(line, part, 0, 10.f), 500) == doctest::Approx(1));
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
    CHECK(scale(line, Part{200, 800}, 0, 1) == line);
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
    // Scale and Offset run on every mouse move of a drag, so they must cost next to nothing.
    double drag = msOf([&] {
                      for (int k = 0; k < 10; k++) {
                          (void)scale(lane, wholeCurve(lane), 0.5f, 1.2f);
                          (void)offset(lane, wholeCurve(lane), 0.05f);
                      }
                  }) /
                  10;
    double paste = msOf([&] {
        CurveShape shape = copyShape(lane, wholeCurve(lane), 0);
        (void)pasteShape(lane, Part{1000, 200000}, 0, shape);
    });
    MESSAGE("2,000 points: slowest edit " << worst << " ms, a Scale + Offset drag step " << drag << " ms, copy + paste "
                                          << paste << " ms");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    CHECK(worst < 8); // half a 60 fps frame; measured 21 Dec at -O3: 1.1 to 1.3 ms, drag 0.1 ms, paste 0.15 ms
    CHECK(drag < 1);
    CHECK(paste < 8);
#endif
}
