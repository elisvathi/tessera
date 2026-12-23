#include "doctest.h"

#include "../src/model/AutomationEdits.hpp"
#include "../src/model/DeviceCommands.hpp"
#include "../src/model/DeviceLookup.hpp"
#include "../src/model/DeviceTypes.hpp"
#include "../src/model/LaneModulators.hpp"
#include "../src/model/Modulators.hpp"
#include "../src/model/Recording.hpp"
#include "../src/model/Render.hpp"

using namespace tessera;

namespace {

/// One empty track with one scene, and a lane on AUTO channel 2.
Song laneSong(AutomationId* lane) {
    Song song;
    song.scenes.resize(1);
    Track t;
    t.id = song.newId<TrackId>();
    t.slots.resize(1);
    AutomationEnvelope l = makeLane(song.newId<AutomationId>(), 2, 0);
    *lane = l.id;
    t.automation.push_back(l);
    song.tracks.push_back(t);
    return song;
}

/// An ID maker for commands that need one, counting on from the song's own.
NextId idsOf(Song& song) {
    return [&song] { return song.newId<ModulatorId>().value; };
}

} // namespace

TEST_CASE("lane modulators: a lane's modulator adds onto its AUTO channel and is found by the lane") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    CommandPtr add = addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &added);
    REQUIRE(add);
    add->apply(song);
    const Modulator* lfo = findModulator(song, added);
    REQUIRE(lfo);
    REQUIRE(lfo->routes.size() == 1);
    CHECK(lfo->routes[0].kind == Modulation::Kind::AutoChannel);
    CHECK(lfo->routes[0].channel == 2);
    CHECK(lfo->routes[0].amount == 1.f);
    // It goes only up, so over the empty lane it uses the whole range.
    CHECK_FALSE(mods::bipolar(lfo->type, lfo->params.data()));
    CHECK(laneModulators(song, track, 2) == std::vector<ModulatorId>{added});
    CHECK(laneModulators(song, track, 1).empty());
    CHECK(render::modulatedOutput(song, track, 2));

    add->revert(song);
    CHECK(song.tracks[0].modulators.empty());
}

TEST_CASE("lane modulators: a Curve on a lane is made so a point's height is the channel's value") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    ModulatorId added;
    CommandPtr add = addLaneModulator(song, song.tracks[0].id, 2, ModulatorType::Curve, idsOf(song), &added);
    REQUIRE(add);
    add->apply(song);
    CHECK(findModulator(song, added)->routes[0].amount == 0.5f);
}

TEST_CASE("lane modulators: a lane with nothing drawn is played by its modulator alone") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    LaneOwner owner = LaneOwner::ofTrack(track);
    AutomationEnvelope& lane = song.tracks[0].automation.back();
    REQUIRE(lane.id == laneId);
    lane.points.clear();
    CHECK_FALSE(laneSoleMover(song, owner, laneId).valid());

    ModulatorId lfo, curve;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &lfo)->apply(song);
    CHECK(laneSoleMover(song, owner, laneId) == lfo);

    // One point drawn under an LFO is a drawing; under a Curve it is where the lane rests.
    song.tracks[0].automation.back().points = {{0, 0.5f, CurveType::Linear}};
    CHECK_FALSE(laneSoleMover(song, owner, laneId).valid());
    addLaneModulator(song, track, 2, ModulatorType::Curve, idsOf(song), &curve)->apply(song);
    CHECK(laneSoleMover(song, owner, laneId) == curve);
    song.tracks[0].automation.back().points.push_back({960, 1.f, CurveType::Linear});
    CHECK_FALSE(laneSoleMover(song, owner, laneId).valid());
}

TEST_CASE("lane modulators: over a drawing or another modulator a new one moves gently, both ways") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    song.tracks[0].automation.back().points = {{0, 0.5f, CurveType::Linear}, {960, 0.8f, CurveType::Linear}};
    for (ModulatorType type : {ModulatorType::Lfo, ModulatorType::Steps, ModulatorType::Random, ModulatorType::Curve}) {
        Song work = song;
        ModulatorId added;
        addLaneModulator(work, track, 2, type, idsOf(work), &added)->apply(work);
        const Modulator* mod = findModulator(work, added);
        CHECK(mod->routes[0].amount == kGentleLaneAmount);
        CHECK(mods::bipolar(mod->type, mod->params.data()));
    }

    // The first on an empty lane fills the range; the next moves around it.
    song.tracks[0].automation.back().points.clear();
    ModulatorId first, second;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &first)->apply(song);
    addLaneModulator(song, track, 2, ModulatorType::Random, idsOf(song), &second)->apply(song);
    CHECK(findModulator(song, first)->routes[0].amount == 1.f);
    CHECK(findModulator(song, second)->routes[0].amount == kGentleLaneAmount);
}

TEST_CASE("lane modulators: no room on the track, no modulator") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    for (int i = 0; i < kMaxTrackModulators; i++)
        addLaneModulator(song, song.tracks[0].id, 2, ModulatorType::Random, idsOf(song))->apply(song);
    CHECK_FALSE(addLaneModulator(song, song.tracks[0].id, 2, ModulatorType::Random, idsOf(song)));
    CHECK_FALSE(addLaneModulator(song, song.tracks[0].id, 8, ModulatorType::Random, idsOf(song)));
}

TEST_CASE("lane modulators: Convert to points bakes the movement into the lane and deletes the modulator") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &added)->apply(song);
    Modulator* lfo = findModulator(song, added);
    lfo->params[size_t(mods::knob::kShape)] = 0; // the first shape, a sine
    Tick bar = ticksPerBar(song.timeSig);
    std::vector<Tick> ticks;
    for (Tick t = 0; t < 4 * bar; t += bar / 16)
        ticks.push_back(t);
    std::vector<float> before = render::modulationAt(song, track, 2, ticks);

    CommandPtr convert = convertToPoints(song, track, laneId, 4 * bar);
    REQUIRE(convert);
    Song original = song;
    convert->apply(song);
    CHECK(song.tracks[0].modulators.empty());
    const AutomationEnvelope* lane = findLane(song, LaneOwner::ofTrack(track), laneId);
    REQUIRE(lane);
    // Curved segments: about two points a cycle (the LFO makes one a bar), not a bead every few steps.
    CHECK(lane->points.size() >= 8);
    CHECK(lane->points.size() <= 12);
    // The lane alone now plays what the lane and its LFO played together.
    for (size_t i = 0; i < ticks.size(); i++)
        CHECK(evaluate(*lane, double(ticks[i])) == doctest::Approx(before[i]).epsilon(0.02));
    CHECK_FALSE(convertToPoints(song, track, laneId, 4 * bar));

    convert->revert(song);
    CHECK(song == original);
}

TEST_CASE("lane modulators: Convert to points keeps a modulator that moves something else, minus this lane") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    addLaneModulator(song, track, 2, ModulatorType::Random, idsOf(song), &added)->apply(song);
    Modulation other;
    other.kind = Modulation::Kind::AutoChannel;
    other.track = track;
    other.channel = 5;
    other.amount = 1;
    findModulator(song, added)->routes.push_back(other);

    convertToPoints(song, track, laneId, 4 * ticksPerBar(song.timeSig))->apply(song);
    const Modulator* left = findModulator(song, added);
    REQUIRE(left);
    REQUIRE(left->routes.size() == 1);
    CHECK(left->routes[0].channel == 5);
}

TEST_CASE("lane modulators: an LFO that starts again with each note can't be drawn or converted") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &added)->apply(song);
    Modulator* lfo = findModulator(song, added);
    lfo->params[size_t(mods::knob::kRestart)] = 1; // Each note
    CHECK_FALSE(render::followsSong(*lfo));
    CHECK_FALSE(convertToPoints(song, track, laneId, 4 * ticksPerBar(song.timeSig)));
    CHECK(laneModulators(song, track, 2).size() == 1);
}

TEST_CASE("lane modulators: deleting a lane deletes the modulators made for it, and undo brings both back") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song))->apply(song);
    addLaneModulator(song, track, 2, ModulatorType::Curve, idsOf(song))->apply(song);
    Song before = song;

    CommandPtr remove = deleteLane(song, LaneOwner::ofTrack(track), laneId);
    REQUIRE(remove);
    remove->apply(song);
    CHECK(song.tracks[0].automation.empty());
    CHECK(song.tracks[0].modulators.empty());
    CHECK_FALSE(channelModulated(song, track, 2));

    remove->revert(song);
    CHECK(song.tracks[0].automation == before.tracks[0].automation);
    CHECK(song.tracks[0].modulators == before.tracks[0].modulators);
}

TEST_CASE("lane modulators: deleting a lane keeps a modulator that moves more, without its move on the lane") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    addLaneModulator(song, track, 2, ModulatorType::Random, idsOf(song), &added)->apply(song);
    Modulation other;
    other.kind = Modulation::Kind::AutoChannel;
    other.track = track;
    other.channel = 5;
    other.amount = 0.3f;
    findModulator(song, added)->routes.push_back(other);

    deleteLane(song, LaneOwner::ofTrack(track), laneId)->apply(song);
    const Modulator* left = findModulator(song, added);
    REQUIRE(left);
    REQUIRE(left->routes.size() == 1);
    CHECK(left->routes[0].channel == 5);
}

TEST_CASE("lane modulators: a lane with no modulators deletes as before; a second lane on the channel keeps them") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    CommandPtr plain = deleteLane(song, LaneOwner::ofTrack(track), laneId);
    REQUIRE(plain);
    plain->apply(song);
    CHECK(song.tracks[0].automation.empty());
    plain->revert(song);

    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song))->apply(song);
    AutomationEnvelope twin = makeLane(song.newId<AutomationId>(), 2, 0);
    song.tracks[0].automation.push_back(twin);
    deleteLane(song, LaneOwner::ofTrack(track), laneId)->apply(song);
    CHECK(song.tracks[0].automation.size() == 1);
    CHECK(laneModulators(song, track, 2).size() == 1);
}

TEST_CASE("lane modulators: moving a lane to another AUTO channel takes its modulators along") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    ModulatorId added;
    addLaneModulator(song, track, 2, ModulatorType::Lfo, idsOf(song), &added)->apply(song);
    findModulator(song, added)->routes[0].amount = 0.7f;
    Song before = song;

    CommandPtr move = setLaneOutput(song, LaneOwner::ofTrack(track), laneId, 6);
    REQUIRE(move);
    move->apply(song);
    CHECK(findLane(song, LaneOwner::ofTrack(track), laneId)->outputIndex == 6);
    CHECK(laneModulators(song, track, 2).empty());
    REQUIRE(laneModulators(song, track, 6) == std::vector<ModulatorId>{added});
    CHECK(findModulator(song, added)->routes[0].amount == 0.7f);

    move->revert(song);
    CHECK(song.tracks[0].automation == before.tracks[0].automation);
    CHECK(song.tracks[0].modulators == before.tracks[0].modulators);
    CHECK_FALSE(setLaneOutput(song, LaneOwner::ofTrack(track), laneId, 2));
}

TEST_CASE("lane modulators: a new lane skips a channel a modulator still moves, unless no other is free") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    song.tracks[0].automation.clear(); // a song saved with a modulator sent to AUTO 1 and no lane there
    addLaneModulator(song, track, 0, ModulatorType::Lfo, idsOf(song))->apply(song);
    CHECK(freeLaneOutput(song, track) == 1);

    for (int o = 1; o < kMaxAutomationLanes; o++)
        song.tracks[0].automation.push_back(makeLane(song.newId<AutomationId>(), o, 0));
    CHECK(freeLaneOutput(song, track) == 0);
    song.tracks[0].automation.push_back(makeLane(song.newId<AutomationId>(), 0, 0));
    CHECK(freeLaneOutput(song, track) == -1);
}

TEST_CASE("lane modulators: a recorded MIDI control's new lane skips a channel a modulator moves") {
    AutomationId laneId;
    Song song = laneSong(&laneId);
    TrackId track = song.tracks[0].id;
    song.tracks[0].automation.clear();
    addLaneModulator(song, track, 0, ModulatorType::Lfo, idsOf(song))->apply(song);
    MidiControl control;
    control.kind = MidiControl::Kind::Cc;
    control.cc = 1;
    CHECK(midiLaneOutput(song, song.tracks[0], control, {}) == 1);
}
