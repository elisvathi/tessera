#include "doctest.h"

#include "../src/model/AutomationEdits.hpp"
#include "../src/model/DeviceTypes.hpp"
#include "../src/model/ExpressionEdits.hpp"
#include "../src/model/LaneModulators.hpp"
#include "../src/model/Modulators.hpp"
#include "../src/model/NoteCurves.hpp"
#include "../src/model/NoteFields.hpp"
#include "../src/model/Serialize.hpp"

using namespace tessera;

namespace {

/// One track with one clip of two notes, a lane on AUTO channel 1, and nothing else.
Song curveSong() {
    Song song;
    song.scenes.resize(1);
    Track t;
    t.id = song.newId<TrackId>();
    t.slots.resize(1);
    t.automation.push_back(makeLane(song.newId<AutomationId>(), 0, 0));
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.length = clip.loopEnd = 4 * kPpq;
    for (int i = 0; i < 2; i++) {
        Note n;
        n.id = song.newId<NoteId>();
        n.start = i * kPpq;
        n.length = kPpq;
        clip.notes.push_back(n);
    }
    t.slots[0].clip = clip.id;
    song.clips.emplace(clip.id, clip);
    song.tracks.push_back(t);
    return song;
}

std::vector<Note>& notesOf(Song& song) { return song.clips.begin()->second.notes; }

} // namespace

TEST_CASE("note curves: a new one takes the first free slot and AUTO channel, and undo takes it away") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    int slot = -1;
    CommandPtr add = addNoteCurve(song, track, &slot);
    REQUIRE(add);
    add->apply(song);
    REQUIRE(song.tracks[0].noteCurves.size() == 1);
    const NoteCurveDef& c = song.tracks[0].noteCurves[0];
    CHECK(slot == 0);
    CHECK(c.slot == 0);
    CHECK(c.name == "Curve 1");
    CHECK(c.outputIndex == 1); // AUTO 1 has a lane
    add->revert(song);
    CHECK(song.tracks[0].noteCurves.empty());
}

TEST_CASE("note curves: lanes and note curves never share an AUTO channel") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    addNoteCurve(song, track)->apply(song); // AUTO 2
    CHECK(autoChannelTaken(song.tracks[0], 1));
    CHECK(freeLaneOutput(song, track) == 2);
    AutomationId lane = song.tracks[0].automation[0].id;
    CHECK_FALSE(setLaneOutput(song, LaneOwner::ofTrack(track), lane, 1));
    CHECK_FALSE(setNoteCurveOutput(song, track, 0, 0));
    CommandPtr move = setNoteCurveOutput(song, track, 0, 5);
    REQUIRE(move);
    move->apply(song);
    CHECK(song.tracks[0].noteCurves[0].outputIndex == 5);
    CHECK(noteCurveOn(song.tracks[0], 5));

    for (int i = 1; i < kMaxNoteCurves; i++)
        if (CommandPtr more = addNoteCurve(song, track))
            more->apply(song);
    CHECK(song.tracks[0].noteCurves.size() == 7); // the lane keeps one of the eight channels
    CHECK(freeLaneOutput(song, track) == -1);
    CHECK_FALSE(addNoteCurve(song, track));
}

TEST_CASE("note curves: deleting one clears its points from the notes; a new one in its slot starts flat") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    addNoteCurve(song, track)->apply(song);
    notesOf(song)[0].curves = {{{0, 0.7f, 0}}};
    Song drawn = song;

    CommandPtr remove = deleteNoteCurve(song, track, 0);
    REQUIRE(remove);
    remove->apply(song);
    CHECK(song.tracks[0].noteCurves.empty());
    CHECK(notesOf(song)[0].curveIn(0).empty());
    remove->revert(song);
    CHECK(song.tracks[0] == drawn.tracks[0]);
    CHECK(notesOf(song)[0].curveIn(0).size() == 1);

    // Points left in a slot (a clip pasted from another track, say) don't show up on a new curve there.
    song.tracks[0].noteCurves.clear();
    addNoteCurve(song, track)->apply(song);
    CHECK(notesOf(song)[0].curveIn(0).empty());
}

TEST_CASE("note curves: renaming keeps the points, and a missing slot equals an empty one") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    addNoteCurve(song, track)->apply(song);
    CommandPtr rename = renameNoteCurve(song, track, 0, "Cutoff");
    REQUIRE(rename);
    rename->apply(song);
    CHECK(song.tracks[0].noteCurves[0].name == "Cutoff");
    CHECK_FALSE(renameNoteCurve(song, track, 0, "Cutoff"));
    CHECK_FALSE(renameNoteCurve(song, track, 0, ""));

    Note a, b;
    b.curves.resize(3);
    CHECK(a == b);
    b.curves[2] = {{0, 0.5f, 0}};
    CHECK_FALSE(a == b);
}

TEST_CASE("note curves: a note curve is a field like Timbre, and reading one never changes the note") {
    Note n;
    const Note& view = n;
    CHECK(fields::get(view, fields::curveField(4)) == 0);
    CHECK(fields::curveOf(view, fields::curveField(4))->empty());
    CHECK(n.curves.empty());
    fields::set(n, fields::curveField(4), 40);
    CHECK(fields::get(n, fields::curveField(4)) == doctest::Approx(40));
    CHECK(n.curveIn(4).size() == 1);
    CHECK(fields::curveSlot(fields::Field::Timbre) == -1);
    CHECK(expr::slotOf(expr::noteCurve(6)) == 6);
    CHECK(expr::slotOf(expr::Curve::Pressure) == -1);
    CHECK(&expr::points(n, expr::noteCurve(4)) == &n.curves[4]);
}

TEST_CASE("note curves: lengthening a note keeps its note curves where they were in time, like Timbre") {
    Note n;
    n.start = 0;
    n.length = kPpq;
    n.curves = {{{0, 0, 0}, {1, 1, 0}}};
    n.length = 2 * kPpq;
    expr::keepInTime(n, 0, kPpq);
    REQUIRE(n.curves[0].size() == 2);
    CHECK(n.curves[0][1].pos == doctest::Approx(0.5f));
}

TEST_CASE("note curves: they are saved with the track and the notes") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    addNoteCurve(song, track)->apply(song);
    renameNoteCurve(song, track, 0, "Cutoff")->apply(song);
    notesOf(song)[1].curves = {{}, {}, {{0, 0.25f, 0}, {1, 0.75f, 0.3f}}};

    json_t* j = songToJson(song);
    Song back = songFromJson(j, Song::kSchemaVersion);
    json_decref(j);
    CHECK(back.tracks[0].noteCurves == song.tracks[0].noteCurves);
    CHECK(back.clips.begin()->second.notes[1] == notesOf(song)[1]);
    CHECK(back.clips.begin()->second.notes[1].curveIn(2).size() == 2);
    CHECK(back.clips.begin()->second.notes[0].curves.empty());
}

TEST_CASE("note curves: a Note modulator saved before them still follows what it followed") {
    Song song = curveSong();
    const devices::ParamInfo& follows =
        devices::modulatorInfo(ModulatorType::Note).params[size_t(mods::knob::kFollows)];
    Modulator m;
    m.id = song.newId<ModulatorId>();
    m.type = ModulatorType::Note;
    m.params = {3.f / 4, 0}; // Timbre in the old list of five
    song.tracks[0].modulators.push_back(m);

    json_t* j = songToJson(song);
    Song old = songFromJson(j, 17);
    Song today = songFromJson(j, Song::kSchemaVersion);
    json_decref(j);
    CHECK(devices::display(follows, old.tracks[0].modulators[0].params[0]) == 3);
    CHECK(follows.choices[3] == "Timbre");
    CHECK(today.tracks[0].modulators[0].params[0] == doctest::Approx(3.f / 4)); // saved today: kept as it is
}

TEST_CASE("note curves: pasted notes find their curves by name in the track they go to") {
    Track from, to;
    from.noteCurves = {{0, "Cutoff", 0}, {1, "Fold", 1}};
    to.noteCurves = {{0, "Pan", 0}, {3, "Cutoff", 1}};
    Note n;
    n.curves = {{{0, 0.8f, 0}}, {{0, 0.3f, 0}}};
    matchNoteCurves(n, noteCurveNames(&from), &to);
    CHECK(n.curveIn(0).empty()); // Pan isn't moved by the copied Cutoff
    REQUIRE(n.curveIn(3).size() == 1);
    CHECK(n.curveIn(3)[0].value == doctest::Approx(0.8f));
    CHECK(n.curveIn(1).empty()); // no Fold there: dropped

    Track twins;
    twins.noteCurves = {{0, "Cutoff", 0}, {1, "Cutoff", 1}};
    Note back;
    back.curves = {{{0, 0.1f, 0}}, {{0, 0.9f, 0}}};
    Note same = back;
    matchNoteCurves(same, noteCurveNames(&twins), &twins);
    CHECK(sameCurves(same.curves, back.curves)); // pasted into its own track: every curve stays

    matchNoteCurves(back, noteCurveNames(&twins), nullptr);
    CHECK(back.curves.empty());
}

TEST_CASE("note curves: the range is one undo step, saved only when changed, and drag text shows volts") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    CommandPtr add = addNoteCurve(song, track);
    add->apply(song);
    const NoteCurveDef& c = song.tracks[0].noteCurves[0];
    CHECK(c.rangeMin == 0);
    CHECK(c.rangeMax == 10);
    CHECK(curveRest(&song.tracks[0], expr::noteCurve(c.slot)) == 0);
    CHECK_FALSE(setNoteCurveRange(song, track, c.slot, 0, 10)); // unchanged
    CHECK_FALSE(setNoteCurveRange(song, track, c.slot, 5, 5));  // bottom must be below top
    CHECK_FALSE(setNoteCurveRange(song, track, c.slot, 6, -6));
    CommandPtr range = setNoteCurveRange(song, track, c.slot, -5, 5);
    REQUIRE(range);
    range->apply(song);
    CHECK(song.tracks[0].noteCurves[0].rangeMin == -5);
    CHECK(song.tracks[0].noteCurves[0].rangeMax == 5);
    CHECK(curveRest(&song.tracks[0], expr::noteCurve(c.slot)) == doctest::Approx(0.5f));
    CHECK(curveValueText(&song.tracks[0], expr::noteCurve(c.slot), 0.75f) == "Curve 1 2.50 V");
    CHECK(curveValueText(&song.tracks[0], expr::Curve::Timbre, 0.4f) == "Timbre 40%");

    json_t* j = songToJson(song);
    Song back = songFromJson(j, Song::kSchemaVersion);
    json_decref(j);
    CHECK(back.tracks[0].noteCurves == song.tracks[0].noteCurves);

    range->revert(song);
    CHECK(song.tracks[0].noteCurves[0].rangeMax == 10);
    j = songToJson(song);
    const json_t* saved =
        json_array_get(json_object_get(json_array_get(json_object_get(j, "tracks"), 0), "noteCurves"), 0);
    CHECK(json_object_get(saved, "range") == nullptr); // 0 to 10 V, as files had before ranges
    json_decref(j);
}

TEST_CASE("note curves: a new range keeps the volts of what is drawn, in one undo step") {
    Song song = curveSong();
    TrackId track = song.tracks[0].id;
    addNoteCurve(song, track)->apply(song);
    expr::Curve curve = expr::noteCurve(song.tracks[0].noteCurves[0].slot);
    REQUIRE_FALSE(song.clips.empty());
    Clip& clip = song.clips.begin()->second;
    REQUIRE_FALSE(clip.notes.empty());
    std::vector<ExprPoint>& points = expr::points(clip.notes[0], curve);
    points = {ExprPoint{}, ExprPoint{}, ExprPoint{}};
    points[1].pos = 0.5f;
    points[1].value = 0.3f; // 3 V of 0 to 10 V
    points[2].pos = 1;
    points[2].value = 1; // 10 V
    std::vector<Note> before = clip.notes;

    CommandPtr range = setNoteCurveRange(song, track, 0, -5, 5);
    REQUIRE(range);
    range->apply(song);
    const std::vector<ExprPoint>& now = expr::points(song.clips.begin()->second.notes[0], curve);
    CHECK(now[0].value == doctest::Approx(0.5f)); // 0 V stays 0 V
    CHECK(now[1].value == doctest::Approx(0.8f)); // 3 V
    CHECK(now[2].value == 1);                     // 10 V is past the top: held at 5 V
    range->revert(song);
    CHECK(song.clips.begin()->second.notes == before);
    CHECK(song.tracks[0].noteCurves[0].rangeMin == 0);
}
