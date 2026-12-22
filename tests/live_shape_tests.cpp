#include "doctest.h"

#include "../src/engine/Snapshot.hpp"
#include "../src/model/DeviceCommands.hpp"
#include "../src/model/LiveShapes.hpp"
#include "../src/model/NoteCurveEdits.hpp"
#include "../src/model/Serialize.hpp"

#include <chrono>
#include <string>

using namespace tessera;

namespace {

/// A track with one clip of `count` quarter notes on the timeline, and an AUTO lane at 5 V.
Song shapeSong(int count = 4) {
    Song song;
    Track track;
    track.id = song.newId<TrackId>();
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.length = clip.loopEnd = Tick(count) * kPpq;
    for (int i = 0; i < count; i++) {
        Note n;
        n.id = song.newId<NoteId>();
        n.start = Tick(i) * kPpq;
        n.length = kPpq;
        n.pitch = 60;
        clip.notes.push_back(n);
    }
    AutomationEnvelope lane;
    lane.id = song.newId<AutomationId>();
    lane.points = {{0, 0.5f, CurveType::Linear, 0}, {4 * kPpq, 0.5f, CurveType::Linear, 0}};
    track.automation.push_back(lane);
    track.slots.resize(1);
    track.slots[0].clip = clip.id;
    song.clips.emplace(clip.id, clip);
    song.tracks.push_back(track);
    return song;
}

/// The whole song as text, to see that nothing in it changed.
std::string textOf(const Song& song) {
    json_t* j = songToJson(song);
    char* text = json_dumps(j, JSON_SORT_KEYS);
    std::string out = text;
    free(text);
    json_decref(j);
    return out;
}

/// A wobble over the first bar.
curveEdits::LiveShape wobble() { return curveEdits::placeShape(curveEdits::ShapeKind::Wobble, {0, 4 * kPpq}, 1); }

} // namespace

TEST_CASE("live curve shapes: the edit Keep makes also reverts cleanly, so the engine can play it before Keep") {
    Song song = shapeSong();
    std::string before = textOf(song);
    LiveCurveShape live;
    live.shape = wobble();

    SUBCASE("on a track lane") {
        live.owner = LaneOwner::ofTrack(song.tracks[0].id);
        live.lane = song.tracks[0].automation[0].id;
        CommandPtr bake = bakeLiveShape(song, live, nullptr);
        REQUIRE(bake);
        bake->apply(song);
        CHECK(song.tracks[0].automation[0].points ==
              curveEdits::bakeShape({{0, 0.5f, CurveType::Linear, 0}, {4 * kPpq, 0.5f, CurveType::Linear, 0}},
                                    live.shape, 0));
        bake->revert(song);
    }
    SUBCASE("on one note only") {
        live.owner = LaneOwner::ofClip(song.clips.begin()->first);
        live.noteCurve = expr::Curve::Pitch;
        const Clip& clip = song.clips.begin()->second;
        live.notes = {clip.notes[1].id};
        live.track = song.tracks[0].id;
        CommandPtr bake = bakeLiveShape(song, live, nullptr);
        REQUIRE(bake);
        bake->apply(song);
        CHECK(expr::points(song.clips.begin()->second.notes[0], expr::Curve::Pitch).empty());
        CHECK_FALSE(expr::points(song.clips.begin()->second.notes[1], expr::Curve::Pitch).empty());
        bake->revert(song);
    }
    SUBCASE("on a lane the clip does not have yet") {
        PendingLane pending;
        pending.owner = live.owner = LaneOwner::ofClip(song.clips.begin()->first);
        pending.lane.id = live.lane = AutomationId(9999);
        pending.now = 0.4f;
        CHECK_FALSE(bakeLiveShape(song, live, nullptr));
        CommandPtr bake = bakeLiveShape(song, live, &pending);
        REQUIRE(bake);
        bake->apply(song);
        CHECK(song.clips.begin()->second.automation.size() == 1);
        bake->revert(song);
    }
    SUBCASE("nothing to play at depth 0, or once its lane is gone") {
        live.owner = LaneOwner::ofTrack(song.tracks[0].id);
        live.lane = AutomationId(777);
        CHECK_FALSE(bakeLiveShape(song, live, nullptr));
        live.lane = song.tracks[0].automation[0].id;
        live.shape.depth = 0;
        CHECK_FALSE(bakeLiveShape(song, live, nullptr));
    }
    CHECK(textOf(song) == before);
}

TEST_CASE("performance: playing a live shape on 500 notes costs a drag step well under a frame") {
    Song song = shapeSong(500);
    BusSlots slots;
    slots.sync(song);
    SnapshotBuilder builder;
    builder.build(song, slots, ChangeSet::all());
    LiveCurveShape live;
    live.owner = LaneOwner::ofClip(song.clips.begin()->first);
    live.noteCurve = expr::Curve::Pitch;
    live.track = song.tracks[0].id;
    live.shape = curveEdits::placeShape(curveEdits::ShapeKind::Wobble, {0, 500 * kPpq}, 1);
    double best = 1e9;
    for (int i = 0; i < 5; i++) {
        live.shape.depth += 0.001f;
        auto start = std::chrono::steady_clock::now();
        CommandPtr bake = bakeLiveShape(song, live, nullptr);
        REQUIRE(bake);
        bake->apply(song);
        builder.build(song, slots, bake->changes());
        bake->revert(song);
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000);
    }
    MESSAGE("one step: " << best << " ms");
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__)
    CHECK(best < 8);
#endif
}
