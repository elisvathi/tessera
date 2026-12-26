#include "../src/model/ShapeMemory.hpp"

#include "doctest.h"

using namespace tessera;
using curveEdits::Part;
using curveEdits::ShapeKind;
using Setting = ShapeMemory::Setting;

namespace {

/// A shape placed on a lane, or on the notes' pitch, over `beats`.
LiveCurveShape placed(ShapeKind kind, int beats, bool pitch = false) {
    LiveCurveShape live;
    live.shape = curveEdits::placeShape(kind, Part{kPpq, kPpq + beats * kPpq}, 1);
    if (pitch)
        live.noteCurve = expr::Curve::Pitch;
    return live;
}

/// A shape of the same kind placed next, with what `memory` holds.
LiveCurveShape next(const ShapeMemory& memory, ShapeKind kind, int beats, bool pitch = false) {
    LiveCurveShape live = placed(kind, beats, pitch);
    memory.apply(live);
    return live;
}

} // namespace

TEST_CASE("shapes memory: with nothing set, a shape starts as before") {
    for (ShapeKind kind : {ShapeKind::Wobble, ShapeKind::Ramp, ShapeKind::Swell, ShapeKind::Steps, ShapeKind::Jitter})
        CHECK(next(ShapeMemory(), kind, 4) == placed(kind, 4));
}

TEST_CASE("shapes memory: only what was set is kept, for that kind only") {
    ShapeMemory memory;
    LiveCurveShape live = placed(ShapeKind::Wobble, 4);
    live.shape.depth = -0.6f;
    live.shape.rate = 12; // changed, but not by the user's hand: not remembered
    memory.remember(live, Setting::Depth);
    LiveCurveShape after = next(memory, ShapeKind::Wobble, 8);
    CHECK(after.shape.depth == -0.6f);
    CHECK(after.shape.rate == placed(ShapeKind::Wobble, 8).shape.rate);
    CHECK(after.shape.fadeIn == placed(ShapeKind::Wobble, 8).shape.fadeIn);
    CHECK(next(memory, ShapeKind::Jitter, 8) == placed(ShapeKind::Jitter, 8));
}

TEST_CASE("shapes memory: the speed is per beat, the steps are a count, and both stay in their range") {
    ShapeMemory memory;
    LiveCurveShape live = placed(ShapeKind::Wobble, 2);
    live.shape.rate = 6;
    memory.remember(live, Setting::Rate);
    CHECK(next(memory, ShapeKind::Wobble, 2).shape.rate == 6);
    CHECK(next(memory, ShapeKind::Wobble, 4).shape.rate == 12);
    CHECK(next(memory, ShapeKind::Wobble, 400).shape.rate == 1024);
    LiveCurveShape steps = placed(ShapeKind::Steps, 2);
    steps.shape.rate = 7;
    memory.remember(steps, Setting::Rate);
    CHECK(next(memory, ShapeKind::Steps, 16).shape.rate == 7);
    // A speed set in tenths stays in tenths; a whole one stays whole on a part it doesn't divide into.
    CHECK(next(memory, ShapeKind::Wobble, 1).shape.rate == 3);
    live.shape.rate = 4.3;
    memory.remember(live, Setting::Rate);
    CHECK(next(memory, ShapeKind::Wobble, 2).shape.rate == doctest::Approx(4.3));
    CHECK(next(memory, ShapeKind::Wobble, 4).shape.rate == doctest::Approx(8.6));
    live.shape = curveEdits::placeShape(ShapeKind::Wobble, Part{0, 2 * kPpq}, 1);
    live.shape.rate = 5;
    memory.remember(live, Setting::Rate);
    CHECK(next(memory, ShapeKind::Wobble, 3).shape.rate == 8);
    LiveCurveShape slow = placed(ShapeKind::Jitter, 64);
    slow.shape.rate = 1;
    memory.remember(slow, Setting::Rate);
    CHECK(next(memory, ShapeKind::Jitter, 1).shape.rate == 1);
}

TEST_CASE("shapes memory: fades keep their share of the part and fit inside it") {
    ShapeMemory memory;
    LiveCurveShape live = placed(ShapeKind::Wobble, 4);
    live.shape.fadeIn = kPpq;
    live.shape.fadeOut = 3 * kPpq;
    memory.remember(live, Setting::Fades);
    for (int beats : {1, 3, 8}) {
        LiveCurveShape after = next(memory, ShapeKind::Wobble, beats);
        CHECK(after.shape.fadeIn == beats * kPpq / 4);
        CHECK(after.shape.fadeIn + after.shape.fadeOut == beats * kPpq);
    }
}

TEST_CASE("shapes memory: pitch, the other note curves and lanes each have their own") {
    ShapeMemory memory;
    LiveCurveShape pitch = placed(ShapeKind::Wobble, 4, true), lane = placed(ShapeKind::Wobble, 4);
    pitch.shape.depth = 0.01f;
    lane.shape.depth = 0.8f;
    pitch.shape.rate = 9;
    memory.remember(pitch, Setting::Rate);
    memory.remember(pitch, Setting::Depth);
    LiveCurveShape timbre = placed(ShapeKind::Wobble, 4);
    timbre.noteCurve = expr::Curve::Timbre;
    LiveCurveShape plain = timbre;
    memory.apply(timbre);
    CHECK(timbre == plain);
    CHECK(next(memory, ShapeKind::Wobble, 4) == placed(ShapeKind::Wobble, 4));
    CHECK(next(memory, ShapeKind::Wobble, 4).shape.depth == placed(ShapeKind::Wobble, 4).shape.depth);
    memory.remember(lane, Setting::Depth);
    CHECK(next(memory, ShapeKind::Wobble, 4, true).shape.depth == 0.01f);
    CHECK(next(memory, ShapeKind::Wobble, 4).shape.depth == 0.8f);
}

TEST_CASE("shapes memory: a shape changed to another kind takes that kind's speed and keeps the rest") {
    ShapeMemory memory;
    LiveCurveShape jitter = placed(ShapeKind::Jitter, 4);
    jitter.shape.rate = 20;
    jitter.shape.depth = 0.9f;
    memory.remember(jitter, Setting::Rate);
    memory.remember(jitter, Setting::Depth);
    LiveCurveShape changed = placed(ShapeKind::Wobble, 4);
    changed.shape = curveEdits::changeShape(changed.shape, ShapeKind::Jitter);
    float depth = changed.shape.depth;
    memory.applyOwn(changed);
    CHECK(changed.shape.rate == 20);
    CHECK(changed.shape.depth == depth);
}

TEST_CASE("shapes memory: it goes through the settings file, and a damaged file is ignored") {
    ShapeMemory memory;
    LiveCurveShape live = placed(ShapeKind::Wobble, 4), pitch = placed(ShapeKind::Wobble, 4, true);
    live.shape.depth = -0.5f;
    live.shape.rate = 9;
    live.shape.fadeOut = kPpq;
    pitch.shape.depth = 0.02f;
    for (Setting s : {Setting::Depth, Setting::Rate, Setting::Fades})
        memory.remember(live, s);
    memory.remember(pitch, Setting::Depth);
    json_t* j = memory.toJson();
    ShapeMemory read = ShapeMemory::fromJson(j);
    json_decref(j);
    CHECK(next(read, ShapeKind::Wobble, 6) == next(memory, ShapeKind::Wobble, 6));
    CHECK(next(read, ShapeKind::Wobble, 6, true) == next(memory, ShapeKind::Wobble, 6, true));

    CHECK(next(ShapeMemory::fromJson(nullptr), ShapeKind::Wobble, 4) == placed(ShapeKind::Wobble, 4));
    json_t* bad = json_pack("{s:{s:{s:f,s:s,s:f}}}", "lanes", "Wobble", "depth", 40.0, "rate", "fast", "fadeIn", -3.0);
    CHECK(next(ShapeMemory::fromJson(bad), ShapeKind::Wobble, 4) == placed(ShapeKind::Wobble, 4));
    json_decref(bad);
}

TEST_CASE("shapes memory: a ramp turned round starts that way next time, through the settings too") {
    ShapeMemory memory;
    LiveCurveShape live = placed(ShapeKind::Ramp, 4);
    live.shape.falling = true;
    memory.remember(live, Setting::Direction);
    json_t* j = memory.toJson();
    ShapeMemory read = ShapeMemory::fromJson(j);
    json_decref(j);
    CHECK(next(read, ShapeKind::Ramp, 2).shape.falling);
    CHECK_FALSE(next(read, ShapeKind::Steps, 2).shape.falling);
    // Turned back, it rises again.
    live.shape.falling = false;
    read.remember(live, Setting::Direction);
    CHECK_FALSE(next(read, ShapeKind::Ramp, 2).shape.falling);
}
