#include "doctest.h"

#include "../src/model/AutomationEdits.hpp"
#include "../src/model/DeviceCommands.hpp"
#include "../src/model/DeviceLookup.hpp"
#include "../src/model/DeviceTypes.hpp"
#include "../src/model/LaneModulators.hpp"
#include "../src/model/Modulators.hpp"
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
    std::vector<Tick> ticks = {0, bar / 4, bar / 2, bar * 3 / 4};
    std::vector<float> before = render::modulationAt(song, track, 2, ticks);

    CommandPtr convert = convertToPoints(song, track, laneId, 4 * bar);
    REQUIRE(convert);
    Song original = song;
    convert->apply(song);
    CHECK(song.tracks[0].modulators.empty());
    const AutomationEnvelope* lane = findLane(song, LaneOwner::ofTrack(track), laneId);
    REQUIRE(lane);
    CHECK(lane->points.size() > 8);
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
