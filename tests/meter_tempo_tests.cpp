#include "doctest.h"

#include "../src/model/Json.hpp"
#include "../src/model/Serialize.hpp"
#include "../src/model/Song.hpp"
#include "../src/model/TempoMap.hpp"

#include <cmath>

using namespace tessera;

namespace {

constexpr Tick kBar44 = 4 * kPpq;

AutoPoint point(Tick t, float value, CurveType curve = CurveType::Linear) {
    AutoPoint p;
    p.t = t;
    p.value = value;
    p.curve = curve;
    return p;
}

Song throughJson(const Song& song) {
    json::Ref j(songToJson(song));
    return songFromJson(j.get(), Song::kSchemaVersion);
}

} // namespace

TEST_CASE("one time signature reads the same as plain bar maths") {
    Meter m(TimeSig{3, 4});
    CHECK_FALSE(m.changes());
    CHECK(m.barStart(2) == 6 * kPpq);
    CHECK(m.barIndex(6 * kPpq - 1) == 1);
    CHECK(m.barIndex(-1) == -1);
    BarBeatTick b = m.barBeatTick(7 * kPpq + 5);
    CHECK(b.bar == 3);
    CHECK(b.beat == 2);
    CHECK(b.tick == 5);
}

TEST_CASE("a time signature change starts new bars at its place") {
    // Two bars of 4/4, then 7/8.
    Meter m(TimeSig{4, 4}, {{2 * kBar44, TimeSig{7, 8}}});
    REQUIRE(m.changes());
    Tick bar78 = 7 * kPpq / 2;
    CHECK(m.at(2 * kBar44 - 1) == TimeSig{4, 4});
    CHECK(m.at(2 * kBar44) == TimeSig{7, 8});
    CHECK(m.barStart(2) == 2 * kBar44);
    CHECK(m.barStart(3) == 2 * kBar44 + bar78);
    CHECK(m.barIndex(2 * kBar44 + bar78 + 1) == 3);
    CHECK(m.nextBarLine(2 * kBar44 - 10) == 2 * kBar44);
    CHECK(m.isBarLine(2 * kBar44 + bar78));
    CHECK_FALSE(m.isBarLine(2 * kBar44 + kPpq * 2));
    // 7/8 beats are eighths.
    CHECK(m.isBeatLine(2 * kBar44 + kPpq / 2));
    BarBeatTick b = m.barBeatTick(2 * kBar44 + bar78 + kPpq);
    CHECK(b.bar == 4);
    CHECK(b.beat == 3);
}

TEST_CASE("a change inside a bar cuts that bar short") {
    Meter m(TimeSig{4, 4}, {{kBar44 + 2 * kPpq, TimeSig{3, 4}}});
    CHECK(m.barLength(kBar44) == 2 * kPpq);
    CHECK(m.barStart(2) == kBar44 + 2 * kPpq);
    CHECK(m.barBeatTick(kBar44 + 2 * kPpq).bar == 3);
}

TEST_CASE("bad time signature changes are dropped") {
    std::vector<MeterChange> c = {{kBar44, TimeSig{4, 4}}, // repeats the song's own
                                  {0, TimeSig{3, 4}},      // at the start: that is the song's signature
                                  {3 * kBar44, TimeSig{5, 3}}, // no such beat unit
                                  {2 * kBar44, TimeSig{3, 4}},
                                  {2 * kBar44, TimeSig{6, 8}}}; // the later at one place wins
    normalizeMeterChanges(c, TimeSig{4, 4});
    REQUIRE(c.size() == 1);
    CHECK(c[0].at == 2 * kBar44);
    CHECK(c[0].sig == TimeSig{6, 8});
}

TEST_CASE("time signature changes and a tempo lane survive saving") {
    Song s = makeDefaultSong();
    s.meterChanges = {{4 * kBar44, TimeSig{7, 8}}, {8 * kBar44, TimeSig{4, 4}}};
    AutomationEnvelope lane = makeTempoLane(s.newId<AutomationId>());
    lane.points = {point(0, 0.5f), point(4 * kBar44, 0.75f, CurveType::Hold)};
    s.master.automation.push_back(lane);
    normalize(s);
    Song back = throughJson(s);
    CHECK(back.meterChanges == s.meterChanges);
    const AutomationEnvelope* t = tempoLane(back);
    REQUIRE(t != nullptr);
    CHECK(t->points == lane.points);
    CHECK(t->rangeMax == kDefaultTempoSpan);
}

TEST_CASE("the master keeps one tempo lane, and tracks none") {
    Song s = makeDefaultSong();
    s.master.automation.push_back(makeTempoLane(s.newId<AutomationId>()));
    s.master.automation.push_back(makeTempoLane(s.newId<AutomationId>()));
    AutomationEnvelope onTrack = makeTempoLane(s.newId<AutomationId>());
    s.tracks[0].automation.push_back(onTrack);
    normalize(s);
    int tempo = 0;
    for (const AutomationEnvelope& l : s.master.automation)
        tempo += l.drive == LaneDrive::Tempo;
    CHECK(tempo == 1);
    CHECK(s.tracks[0].automation[0].drive == LaneDrive::Auto);
}

TEST_CASE("the tempo lane moves the knob's tempo, and seconds follow it") {
    AutomationEnvelope lane = makeTempoLane(AutomationId(1));
    // 120 BPM, then a step up by 20 at bar 2 (lane span is 40 each way).
    lane.points = {point(0, 0.5f, CurveType::Hold), point(kBar44, 0.75f, CurveType::Hold)};
    TempoMap map(120, &lane);
    CHECK(map.bpmAt(kBar44 - 1) == doctest::Approx(120));
    CHECK(map.bpmAt(kBar44) == doctest::Approx(140));
    // A 4/4 bar at 120 lasts 2 s; the next at 140 lasts 12/7 s.
    CHECK(map.secondsAt(kBar44) == doctest::Approx(2.0));
    CHECK(map.secondsAt(2 * kBar44) == doctest::Approx(2.0 + 12.0 / 7.0));
    CHECK(map.tickAt(2.0 + 12.0 / 7.0) == doctest::Approx(double(2 * kBar44)));

    // Turning the knob shifts the whole lane.
    TempoMap faster(130, &lane);
    CHECK(faster.bpmAt(kBar44) == doctest::Approx(150));
}

TEST_CASE("a tempo ramp takes the time a straight tempo line takes") {
    AutomationEnvelope lane = makeTempoLane(AutomationId(1));
    lane.rangeMin = -60;
    lane.rangeMax = 60;
    // 120 to 180 over one bar.
    lane.points = {point(0, 0.5f), point(kBar44, 1.0f)};
    TempoMap map(120, &lane);
    CHECK_FALSE(map.steady());
    CHECK(map.bpmAt(kBar44 / 2) == doctest::Approx(150));
    double expected = 60.0 / (kPpq * (60.0 / kBar44)) * std::log(180.0 / 120.0);
    CHECK(map.secondsAt(kBar44) == doctest::Approx(expected));
    double mid = map.secondsAt(kBar44 / 3);
    CHECK(map.tickAt(mid) == doctest::Approx(double(kBar44 / 3)).epsilon(1e-9));
    CHECK(map.steadyOver(kBar44, 4 * kBar44));
    CHECK_FALSE(map.steadyOver(0, kBar44));
}

TEST_CASE("a tempo lane stays within the knob's range") {
    AutomationEnvelope lane = makeTempoLane(AutomationId(1));
    lane.points = {point(0, 0.0f)};
    TempoMap map(40, &lane);
    CHECK(map.bpmAt(0) == doctest::Approx(kMinTempo));
    CHECK(map.steady());
}

TEST_CASE("a muted tempo lane leaves the knob's tempo") {
    AutomationEnvelope lane = makeTempoLane(AutomationId(1));
    lane.points = {point(0, 1.0f)};
    lane.mute = true;
    TempoMap map(100, &lane);
    CHECK(map.bpmAt(5000) == doctest::Approx(100));
    CHECK(map.secondsAt(kPpq) == doctest::Approx(0.6));
}

TEST_CASE("a time signature's numbers step by drag or wheel, and typed ones are read") {
    CHECK(stepBeats({4, 4}, 3) == TimeSig{7, 4});
    CHECK(stepBeats({2, 4}, -5) == TimeSig{1, 4});
    CHECK(stepBeats({30, 8}, 5) == TimeSig{kMaxBeatsPerBar, 8});
    CHECK(stepBeatUnit({7, 4}, 1) == TimeSig{7, 8});
    CHECK(stepBeatUnit({7, 4}, 2) == TimeSig{7, 16});
    CHECK(stepBeatUnit({7, 4}, -9) == TimeSig{7, 1});
    CHECK(stepBeatUnit({7, 16}, 9) == TimeSig{7, 32});
    CHECK(stepBeatUnit({7, 3}, 1) == TimeSig{7, 8}); // a unit Tessera can't play steps on from a quarter

    TimeSig now{4, 4};
    CHECK(parseTimeSig("7/8", now) == TimeSig{7, 8});
    CHECK(parseTimeSig(" 12 / 16 ", now) == TimeSig{12, 16});
    CHECK(parseTimeSig("5 8", now) == TimeSig{5, 8});
    CHECK(parseTimeSig("3:2", now) == TimeSig{3, 2});
    CHECK(parseTimeSig("6", TimeSig{3, 8}) == TimeSig{6, 8});
    CHECK_FALSE(parseTimeSig("7/6", now));
    CHECK_FALSE(parseTimeSig("0/4", now));
    CHECK_FALSE(parseTimeSig("33/4", now));
    CHECK_FALSE(parseTimeSig("", now));
    CHECK_FALSE(parseTimeSig("4/4/4", now));
    CHECK_FALSE(parseTimeSig("four", now));
    CHECK_FALSE(parseTimeSig("99999999999/4", now));
}
