#include "doctest.h"

#include "../src/model/AutomationEdits.hpp"
#include "../src/model/ClipAutomation.hpp"

using namespace tessera;

namespace {

/// A track with two clips in the launcher: clip 0 empty, clip 1 with whatever a test gives it.
struct TwoClips {
    Song song;
    ClipId first, second;

    TwoClips() {
        song.scenes.resize(2);
        Track t;
        t.id = song.newId<TrackId>();
        t.slots.resize(2);
        first = addClip(t, 0);
        second = addClip(t, 1);
        song.tracks.push_back(t);
    }
    Track& track() { return song.tracks[0]; }
    AutomationEnvelope lane(int output, const std::string& name) {
        AutomationEnvelope l = makeLane(song.newId<AutomationId>(), output, 0);
        l.name = name;
        return l;
    }
    std::vector<std::string> names(ClipId clip, bool sound = false) {
        std::vector<std::string> out;
        for (const ClipControl& c : clipControls(song, track().id, clip, sound))
            out.push_back(c.like.name);
        return out;
    }

  private:
    ClipId addClip(Track& t, size_t slot) {
        Clip c;
        c.id = song.newId<ClipId>();
        song.clips[c.id] = c;
        t.slots[slot].clip = c.id;
        return c.id;
    }
};

/// One point, enough for a lane to count as a curve.
std::vector<AutoPoint> onePoint() {
    AutoPoint p;
    p.value = 0.7f;
    return {p};
}

} // namespace

TEST_CASE("clip automation: every clip lists the same controls in the same order") {
    TwoClips s;
    s.track().automation = {s.lane(0, "Filter · Cutoff"), s.lane(1, "Mix")};
    AutomationEnvelope own = s.lane(2, "Wheel");
    own.points = onePoint();
    s.song.clips[s.second].automation = {own};
    std::vector<std::string> expected = {"Filter · Cutoff", "Mix", "Wheel", "Volume", "Pan"};
    CHECK(s.names(s.first, true) == expected);
    CHECK(s.names(s.second, true) == expected);
    CHECK(s.names(s.first, false).size() == 3); // no sound of its own: no fader to move

    ClipControl there = clipControls(s.song, s.track().id, s.second, true)[2];
    CHECK(there.curved);
    CHECK(there.lane == own.id);
    ClipControl here = clipControls(s.song, s.track().id, s.first, true)[2];
    CHECK_FALSE(here.curved);
    CHECK_FALSE(here.lane.valid());
}

TEST_CASE("clip automation: Volume stays last whether the track, a clip or nothing automates it") {
    TwoClips s;
    AutomationEnvelope volume = s.lane(0, "Volume");
    volume.drive = LaneDrive::Volume;
    s.track().automation = {volume, s.lane(0, "Mix")};
    CHECK(s.names(s.first, true) == std::vector<std::string>{"Mix", "Volume", "Pan"});
    s.track().automation.erase(s.track().automation.begin());
    volume.points = onePoint();
    s.song.clips[s.first].automation = {volume};
    CHECK(s.names(s.first, true) == std::vector<std::string>{"Mix", "Volume", "Pan"});
    CHECK(clipControls(s.song, s.track().id, s.first, true)[1].curved);
}

TEST_CASE("clip automation: a clip's lane takes what it moves from the track's, not its points or knobs") {
    TwoClips s;
    AutomationEnvelope mapped = s.lane(3, "Filter · Cutoff");
    mapped.rangeMin = -5;
    mapped.points = onePoint();
    ParamTarget knob;
    knob.moduleId = 7;
    knob.paramId = 2;
    mapped.targets = {knob};
    AutomationEnvelope lane = makeClipLane(AutomationId(99), mapped);
    CHECK(lane.id == AutomationId(99));
    CHECK(sameTarget(lane, mapped));
    CHECK(lane.rangeMin == -5);
    CHECK(lane.points.empty());
    CHECK(lane.targets.empty());
    CHECK(shortLaneName(lane.name) == "Cutoff");
    CHECK(shortLaneName("Mix") == "Mix");

    s.track().automation = {mapped};
    CHECK(laneTurning(s.track(), knob)->id == mapped.id);
    knob.paramId = 3;
    CHECK(laneTurning(s.track(), knob) == nullptr);
}

TEST_CASE("clip automation: a new control never lands on a channel another clip uses") {
    TwoClips s;
    s.track().automation = {s.lane(0, "A")};
    s.song.clips[s.second].automation = {s.lane(1, "B")};
    CHECK(freeClipOutput(s.song, s.track().id) == 2);
    for (int o = 2; o < kMaxAutomationLanes; o++)
        s.track().automation.push_back(s.lane(o, "more"));
    CHECK(freeClipOutput(s.song, s.track().id) == -1);
}
