#include "doctest.h"

#include "../src/model/NoteCurveEdits.hpp"
#include "../src/model/NoteOperators.hpp"
#include "../src/model/Serialize.hpp"

#include <chrono>
#include <cmath>

using namespace tessera;
using namespace tessera::noteCurves;

namespace {

Note note(uint64_t id, Tick start, Tick length, int pitch = 60) {
    Note n;
    n.id = NoteId(id);
    n.start = start;
    n.length = length;
    n.pitch = pitch;
    return n;
}

AutoPoint at(Tick t, float v) {
    AutoPoint p;
    p.t = t;
    p.value = v;
    return p;
}

/// The note's timbre at a clip tick, 0..1.
float timbreAt(const Note& n, Tick t) {
    float pos = float(double(t - n.start) / double(n.length));
    return expressionAt(n.timbreExpr, pos, 0);
}

const Note& byId(const NoteList& notes, uint64_t id) {
    for (const Note& n : notes)
        if (n.id == NoteId(id))
            return n;
    FAIL("no note");
    return notes.front();
}

constexpr expr::Curve kTimbre = expr::Curve::Timbre;

} // namespace

TEST_CASE("note curve edits: a stroke over a chord writes every note under it") {
    NoteList chord = {note(1, 0, 1920, 60), note(2, 0, 1920, 64), note(3, 0, 1920, 67), note(4, 3840, 960)};
    Points stroke = {at(0, 0.1f), at(960, 0.9f), at(1920, 0.3f)};
    NoteList out = strokeNotes(chord, {}, kTimbre, 0, stroke);
    for (uint64_t id : {1, 2, 3}) {
        CAPTURE(id);
        const Note& n = byId(out, id);
        CHECK(timbreAt(n, 0) == doctest::Approx(0.1f));
        CHECK(timbreAt(n, 960) == doctest::Approx(0.9f));
        CHECK(timbreAt(n, 1920) == doctest::Approx(0.3f));
    }
    CHECK(byId(out, 4).timbreExpr.empty()); // not under the stroke
}

TEST_CASE("note curve edits: picked notes limit an edit, so one note of a chord changes alone") {
    NoteList chord = {note(1, 0, 1920, 60), note(2, 0, 1920, 64)};
    NoteList out = editNotes(chord, {NoteId(2)}, kTimbre, 0, Part{}, [](const Points& p, Part s) {
        return curveEdits::apply(p, s, curveEdits::Change::Invert, 0, 240);
    });
    CHECK(byId(out, 1).timbreExpr.empty());
    CHECK(timbreAt(byId(out, 2), 0) == doctest::Approx(1));
    CHECK(timbreAt(byId(out, 2), 1920) == doctest::Approx(1));
    // A part limits it in time too: only the slice of each note it crosses.
    NoteList sliced = editNotes(chord, {}, kTimbre, 0, Part{960, 5000}, [](const Points& p, Part s) {
        return curveEdits::apply(p, s, curveEdits::Change::Invert, 0, 240);
    });
    for (uint64_t id : {1, 2}) {
        CHECK(timbreAt(byId(sliced, id), 480) == doctest::Approx(0));
        CHECK(timbreAt(byId(sliced, id), 1500) == doctest::Approx(1));
    }
}

TEST_CASE("note curve edits: a picked part counts only where a picked note sounds") {
    NoteList notes{note(1, 0, 480), note(2, 0, 480, 64), note(3, 960, 480)};
    Part first{0, 480};
    CHECK(anyUnder(notes, {NoteId(2)}, first));
    CHECK_FALSE(anyUnder(notes, {NoteId(3)}, first)); // starts later
    CHECK(anyUnder(notes, {NoteId(1), NoteId(3)}, first));
    CHECK_FALSE(anyUnder(notes, {NoteId(1)}, Part{480, 960})); // only touches its end
    CHECK_FALSE(anyUnder(notes, {}, first));
}

TEST_CASE("note curve edits: an edit starting at a note's start plays from that start") {
    NoteList one = {note(1, 960, 960)};
    NoteList out = editNotes(one, {}, kTimbre, 0, Part{}, [](const Points& p, Part s) {
        return curveEdits::apply(p, s, curveEdits::Change::Invert, 0, 240);
    });
    const Note& n = out.front();
    REQUIRE(!n.timbreExpr.empty());
    CHECK(expressionAt(n.timbreExpr, 0, 0) == doctest::Approx(1)); // the engine reads pos 0 at the note's start
    CHECK(n.timbreExpr.front().pos == 0);
}

TEST_CASE("note curve edits: paste shape fits each picked note's length") {
    curveEdits::CurveShape rise;
    rise.points = {{0, 0, CurveType::Linear, 0}, {1, 1, CurveType::Linear, 0}};
    NoteList notes = {note(1, 0, 480), note(2, 960, 1920), note(3, 3840, 960)};
    NoteList out = pasteShape(notes, {NoteId(1), NoteId(2)}, kTimbre, 0, Part{}, rise);
    CHECK(timbreAt(byId(out, 1), 240) == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(timbreAt(byId(out, 2), 1920) == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(timbreAt(byId(out, 2), 2880) == doctest::Approx(1));
    CHECK(byId(out, 3).timbreExpr.empty());
}

TEST_CASE("note curve edits: a shape across a phrase gives each note its slice, in phase") {
    NoteList phrase = {note(1, 0, 960), note(2, 960, 960), note(3, 1920, 960)};
    curveEdits::LiveShape ramp = curveEdits::placeShape(curveEdits::ShapeKind::Ramp, Part{0, 2880}, 1);
    ramp.depth = 0.9f;
    NoteList out = bakeShape(phrase, {}, kTimbre, 0, ramp);
    // One rise across the three notes, not three rises.
    CHECK(timbreAt(byId(out, 1), 480) == doctest::Approx(0.15f).epsilon(0.02));
    CHECK(timbreAt(byId(out, 2), 1440) == doctest::Approx(0.45f).epsilon(0.02));
    CHECK(timbreAt(byId(out, 3), 2400) == doctest::Approx(0.75f).epsilon(0.02));
}

TEST_CASE("note curve edits: erase removes points in the sweep, and a resting curve is dropped") {
    Note n = note(1, 0, 960);
    n.timbreExpr = {{0, 0, 0}, {0.5f, 0.8f, 0}, {1, 0, 0}};
    NoteList out = erasePoints({n}, {}, kTimbre, 0, 400, 600);
    CHECK(out.front().timbreExpr.empty()); // only resting points were left
}

TEST_CASE("note curve edits: pitch works in semitones, and points keep their kind through a save") {
    Note n = note(1, 0, 960);
    NoteList out =
        editNotes({n}, {}, expr::Curve::Pitch, restOf(expr::Curve::Pitch, 0), Part{}, [](const Points& p, Part s) {
            return curveEdits::reshape(p, {s, s, 0, 1, 1, 2.f / 96.f}, 0.5f); // two semitones up
        });
    CHECK(expressionAt(out.front().pitchExpr, 0.5f, 0) == doctest::Approx(2).epsilon(0.001));

    Note held = note(2, 0, 960);
    held.timbreExpr = {{0, 0.2f, 0, CurveType::Hold}, {0.5f, 0.8f, 0, CurveType::SCurve}, {1, 0.4f, 0}};
    CHECK(expressionAt(held.timbreExpr, 0.25f, 0) == doctest::Approx(0.2f)); // held until the next point
    json_t* j = json_object();
    Song song;
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.length = clip.loopEnd = 4 * kPpq;
    clip.notes.push_back(held);
    song.clips.emplace(clip.id, clip);
    json_decref(j);
    json_t* saved = songToJson(song);
    Song back = songFromJson(saved, Song::kSchemaVersion);
    json_decref(saved);
    REQUIRE(back.clips.size() == 1);
    CHECK(back.clips.begin()->second.notes.front().timbreExpr == held.timbreExpr);
}

TEST_CASE("note curve edits: a hit's curve goes to the canvas's points and back unchanged") {
    // The zoomed drum hit edits its curve as clip-time points (docs/design/CURVES.md step 5): taking them out and
    // putting them back, with no edit between, must give the very same curve, kinds and tension included.
    for (expr::Curve curve : {expr::Curve::Pitch, expr::Curve::Timbre, expr::Curve::Pressure}) {
        CAPTURE(int(curve));
        Note hit = note(1, 480, 120, 36);
        std::vector<ExprPoint>& pts = expr::points(hit, curve);
        float lo = curve == expr::Curve::Pitch ? -7.f : 0.f, hi = curve == expr::Curve::Pitch ? 5.f : 1.f;
        pts.push_back({0.f, lo + (hi - lo) * 0.2f, 0.f, CurveType::Hold});
        pts.push_back({0.25f, lo + (hi - lo) * 0.9f, 0.4f, CurveType::Linear});
        pts.push_back({0.6f, lo + (hi - lo) * 0.5f, 0.f, CurveType::SCurve});
        pts.push_back({1.f, lo, 0.f, CurveType::Linear});
        Note back = hit;
        float rest = restOf(curve, 0.f);
        fromCurve(back, curve, toCurve(hit, curve), rest);
        const std::vector<ExprPoint>& a = expr::points(hit, curve);
        const std::vector<ExprPoint>& b = expr::points(back, curve);
        REQUIRE(a.size() == b.size());
        for (size_t i = 0; i < a.size(); i++) {
            CAPTURE(i);
            CHECK(b[i].pos == doctest::Approx(a[i].pos).epsilon(1e-4));
            CHECK(b[i].value == doctest::Approx(a[i].value).epsilon(1e-4));
            CHECK(b[i].tension == doctest::Approx(a[i].tension));
            CHECK(b[i].curve == a[i].curve);
        }
    }
}

TEST_CASE("note curve edits: a moved or resized note keeps its curve in time") {
    Note n = note(1, 960, 960);
    n.timbreExpr = {{0, 0.2f, 0}, {0.5f, 0.9f, 0}, {1, 0.4f, 0}};
    Note moved = n;
    moved.start = 2880;
    CHECK(toCurve(moved, kTimbre)[1].t == 2880 + 480);
    Note longer = n;
    Tick oldStart = longer.start, oldLength = longer.length;
    longer.length = 1920;
    expr::keepInTime(longer, oldStart, oldLength);
    CHECK(timbreAt(longer, 960 + 480) == doctest::Approx(0.9f));
}

TEST_CASE("note curve edits: the lit point type is the one all picked lines share, and a new point keeps the line's") {
    Note a = note(1, 0, 960, 60), b = note(2, 0, 960, 64), flat = note(3, 0, 960, 67);
    a.timbreExpr = {{0, 0.1f, 0, CurveType::Hold}, {0.5f, 0.6f, 0, CurveType::Hold}, {1, 0.2f, 0}};
    b.timbreExpr = {{0, 0.1f, 0, CurveType::Hold}, {0.5f, 0.6f, 0}, {1, 0.2f, 0}};
    NoteList notes = {a, b, flat};
    CHECK(kindOf(notes, {a.id}, kTimbre, Part{}, {}) == CurveType::Hold);
    CHECK(!kindOf(notes, {}, kTimbre, Part{}, {}).has_value());
    CHECK(kindOf(notes, {}, kTimbre, Part{0, 200}, {}) == CurveType::Hold);
    CHECK(kindOf(notes, {}, kTimbre, Part{}, {{b.id, 0.5f, 0.6f}}) == CurveType::Linear);
    CHECK(!kindOf(notes, {flat.id}, kTimbre, Part{}, {}).has_value());

    NoteList added = addPoint(notes, a.id, kTimbre, 0, 240, 0.9f);
    REQUIRE(added[0].timbreExpr.size() == 4);
    CHECK(added[0].timbreExpr[1].curve == CurveType::Hold);
    added = addPoint(notes, flat.id, kTimbre, 0, 480, 0.9f, CurveType::Hold);
    REQUIRE(added[2].timbreExpr.size() == 2);
    CHECK(added[2].timbreExpr[0].curve == CurveType::Hold);
    CHECK(added[2].timbreExpr[1].curve == CurveType::Hold);
    // A click on a flat note's line: a point that changes nothing yet, of the chosen kind.
    added = addPoint(notes, flat.id, kTimbre, 0, 480, std::nullopt, CurveType::Hold);
    REQUIRE(added[2].timbreExpr.size() == 2);
    CHECK(added[2].timbreExpr[0].curve == CurveType::Hold);
    CHECK(added[2].timbreExpr[1].curve == CurveType::Hold);
}

TEST_CASE("performance: curve edits on 400 notes with curves fit inside a frame") {
    // A 4-bar clip with a six-note chord on every 16th (384 notes, plus a few), each with a five-point curve.
    NoteList notes;
    uint64_t id = 1;
    for (int step = 0; step < 67; step++)
        for (int k = 0; k < 6; k++) {
            Note n = note(id++, Tick(step) * 240, 240, 60 + 3 * k);
            n.timbreExpr = {
                {0, 0.1f, 0}, {0.3f, 0.6f, 0}, {0.5f, 0.4f, 0, CurveType::SCurve}, {0.7f, 0.5f, 0}, {1, 0.1f, 0}};
            notes.push_back(n);
        }
    auto msOf = [](auto run) {
        auto start = std::chrono::steady_clock::now();
        run();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };
    double worst = 0;
    for (curveEdits::Change change : {curveEdits::Change::Smooth, curveEdits::Change::Simplify,
                                      curveEdits::Change::Quantize, curveEdits::Change::Invert}) {
        double ms = msOf([&] {
            (void)editNotes(notes, {}, kTimbre, 0, Part{},
                            [change](const Points& p, Part s) { return curveEdits::apply(p, s, change, 0, 60); });
        });
        CAPTURE(curveEdits::changeName(change));
        worst = std::max(worst, ms);
    }
    // The toolbox asks for the kind of the picked lines every frame, once for each of its three kind buttons.
    double asked = msOf([&] {
        for (int i = 0; i < 300; i++)
            (void)kindOf(notes, {}, kTimbre, Part{0, 16000}, {});
    });
    MESSAGE("lit kind buttons, per frame: " << asked / 100 << " ms");
    CHECK(asked / 100 < 10); // about 0.1 ms in the plugin (see below)
    // A stroke's preview and a Scale drag run on every mouse move.
    Points stroke;
    for (int i = 0; i <= 200; i++)
        stroke.push_back(at(Tick(i) * 80, 0.5f + 0.3f * float(std::sin(i * 0.2))));
    double move = msOf([&] { (void)strokeNotes(notes, {}, kTimbre, 0, stroke); });
    double scaling = msOf([&] {
        (void)editNotes(notes, {}, kTimbre, 0, Part{0, 16000},
                        [](const Points& p, Part s) { return curveEdits::reshape(p, {s, s, 0, 1.3f, 1.3f}, 0); });
    });
    curveEdits::LiveShape wobble = curveEdits::placeShape(curveEdits::ShapeKind::Wobble, Part{0, 16000}, 7);
    double keep = msOf([&] { (void)bakeShape(notes, {}, kTimbre, 0, wobble); });
    MESSAGE("worst edit " << worst << " ms, stroke " << move << " ms, scale " << scaling << " ms, keep " << keep
                          << " ms");
    // The test build runs with address checks and little optimisation, about ten times slower than the plugin. Built
    // like the plugin (-O3), on 22 Dec: Smooth 1 ms, Simplify 11 to 18 ms, Quantize and Invert under 1 ms, a stroke or
    // Scale step 1 ms, keeping a wobble 4 ms. The limits keep the same order, with room for a busy machine.
    CHECK(worst < 300);
    CHECK(move < 40);
    CHECK(scaling < 40);
    CHECK(keep < 120);
}

TEST_CASE("note curve edits: a one-semitone vibrato survives Keep and Simplify on Pitch") {
    curveEdits::LiveShape vibrato = curveEdits::placeShape(curveEdits::ShapeKind::Wobble, Part{0, 960}, 1);
    vibrato.depth = 1.f / 96;
    vibrato.fadeIn = 0;
    float rest = restOf(expr::Curve::Pitch, 0);
    NoteList kept = bakeShape({note(1, 0, 960)}, {}, expr::Curve::Pitch, rest, vibrato);
    NoteList simple = editNotes(kept, {}, expr::Curve::Pitch, rest, Part{0, 960}, [&](const Points& p, Part s) {
        return curveEdits::apply(p, s, curveEdits::Change::Simplify, rest, 60, detailOf(expr::Curve::Pitch));
    });
    for (int k = 0; k <= 96; k++) {
        float pos = float(k) / 96;
        float exact = 96 * curveEdits::shapeAt(vibrato, pos * 960, rest);
        CHECK(std::fabs(expressionAt(kept.front().pitchExpr, pos, 0) - exact) < 0.1f);
        CHECK(std::fabs(expressionAt(simple.front().pitchExpr, pos, 0) - exact) < 0.1f);
    }
}

TEST_CASE("note curve edits: a point is added to one note of a chord, off the curve or on it") {
    constexpr expr::Curve kTimbre = expr::Curve::Timbre;
    NoteList chord{note(1, 480, 960), note(2, 480, 960, 64)};
    NoteList up = addPoint(chord, NoteId(1), kTimbre, 0, 960, 0.8f);
    CHECK(byId(up, 2) == byId(chord, 2));
    CHECK(byId(up, 1).timbreExpr.size() == 2); // its start stays at rest
    CHECK(timbreAt(byId(up, 1), 480) == doctest::Approx(0));
    CHECK(timbreAt(byId(up, 1), 960) == doctest::Approx(0.8f));

    // On the curve nothing it plays changes, and there is one more point to drag.
    NoteList on = addPoint(up, NoteId(1), kTimbre, 0, 720, std::nullopt);
    CHECK(byId(on, 1).timbreExpr.size() == 3);
    for (Tick t = 480; t <= 1440; t += 60)
        CHECK(timbreAt(byId(on, 1), t) == doctest::Approx(timbreAt(byId(up, 1), t)).epsilon(1e-3));

    // On a flat note the point rests on the line, and stays there to be dragged.
    NoteList flat = addPoint(chord, NoteId(2), kTimbre, 0, 960, std::nullopt);
    REQUIRE(byId(flat, 2).timbreExpr.size() == 2);
    CHECK(byId(flat, 2).timbreExpr[1].pos == doctest::Approx(0.5f));
    CHECK(byId(flat, 2).timbreExpr[1].value == doctest::Approx(0));
    CHECK(byId(flat, 1) == byId(chord, 1));
    CHECK(byId(addPoint(flat, NoteId(2), kTimbre, 0, 1200, std::nullopt), 2).timbreExpr.size() == 3); // the first stays

    // Outside the note, nothing.
    CHECK(addPoint(up, NoteId(1), kTimbre, 0, 1500, 0.5f) == up);
    CHECK(addPoint(up, NoteId(1), kTimbre, 0, 100, 0.5f) == up);
}

TEST_CASE("note curve edits: a stroke that stops just short of a note's edge goes on to it, a shorter one stays") {
    Note n = note(1, 480, 960);
    auto at = [](Tick t, float v) {
        AutoPoint p;
        p.t = t;
        p.value = v;
        return p;
    };
    Points near = reachEdges({at(490, 0.2f), at(1430, 0.8f)}, n, 20);
    REQUIRE(near.size() == 4);
    CHECK(near.front().t == 480);
    CHECK(near.front().value == doctest::Approx(0.2f));
    CHECK(near.back().t == 1440);
    CHECK(near.back().value == doctest::Approx(0.8f));
    CHECK(reachEdges({at(600, 0.2f), at(1200, 0.8f)}, n, 20).size() == 2);
    CHECK(reachEdges({}, n, 20).empty());
}

TEST_CASE("note curve edits: a box around one note stays inside it, around a chord it keeps its part") {
    NoteList chord{note(1, 480, 960), note(2, 480, 960, 64)};
    Boxed one = boxed(chord, {NoteId(1)}, Part{0, 960});
    CHECK(one.count == 1);
    CHECK(one.part == Part{480, 960});
    CHECK(one.bounds == Part{480, 1440});
    Boxed both = boxed(chord, {}, Part{0, 960});
    CHECK(both.count == 2);
    CHECK(both.part == Part{0, 960});
    CHECK(boxed(chord, {}, Part{0, 400}).count == 0);

    chord[0].timbreExpr = {{0, 0.2f}, {0.5f, 0.9f}, {1, 0.1f}};
    curveEdits::Extent e = extentOn(chord[0], expr::Curve::Timbre, 0, Part{480, 1440});
    CHECK(e.lo == doctest::Approx(0.1f));
    CHECK(e.hi == doctest::Approx(0.9f));
}

TEST_CASE("note curve edits: a change on picked points leaves the other points and the other notes alone") {
    constexpr expr::Curve kTimbre = expr::Curve::Timbre;
    NoteList chord{note(1, 480, 960), note(2, 480, 960, 64)};
    for (Note& n : chord)
        n.timbreExpr = {{0, 0.2f}, {0.25f, 0.9f}, {0.5f, 0.3f}, {1, 0.1f}};
    std::vector<expr::PointRef> picked{{NoteId(1), 0.25f, 0.9f}}, after;
    NoteList held = changePicked(chord, kTimbre, 0, picked, curveEdits::Change::Hold, 60, &after);
    CHECK(byId(held, 2) == byId(chord, 2));
    const std::vector<ExprPoint>& points = byId(held, 1).timbreExpr;
    REQUIRE(points.size() == 4);
    CHECK(points[0].curve == CurveType::Linear);
    CHECK(points[1].curve == CurveType::Hold);
    CHECK(points[2].curve == CurveType::Linear);
    CHECK(after == picked);

    NoteList flipped = changePicked(chord, kTimbre, 0, picked, curveEdits::Change::Invert, 60, &after);
    CHECK(byId(flipped, 1).timbreExpr[1].value == doctest::Approx(0.1f));
    REQUIRE(after.size() == 1);
    CHECK(pickedOn(byId(flipped, 1), kTimbre, after) == autoEdits::Selection{1});
    CHECK(pickedOn(byId(flipped, 2), kTimbre, after).empty());
}
