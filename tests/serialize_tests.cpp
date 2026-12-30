#include "doctest.h"

#include "../src/model/DeviceTypes.hpp"
#include "../src/model/Devices.hpp"
#include "../src/model/Json.hpp"
#include "../src/model/Serialize.hpp"
#include "../src/model/Swing.hpp"
#include "RandomSong.hpp"

#include <cstdlib>
#include <string>

using namespace tessera;

namespace {

/// Song -> JSON text -> Song, the same path a saved patch takes.
Song throughText(const Song& song) {
    json::Ref j(songToJson(song));
    char* text = json_dumps(j.get(), JSON_COMPACT);
    REQUIRE(text != nullptr);
    json_error_t error;
    json::Ref loaded(json_loads(text, 0, &error));
    free(text);
    REQUIRE(loaded.get() != nullptr);
    return songFromJson(loaded.get(), Song::kSchemaVersion);
}

json::Ref parse(const char* text) {
    json_error_t error;
    json::Ref j(json_loads(text, 0, &error));
    REQUIRE(j.get() != nullptr);
    return json::Ref(j.release());
}

} // namespace

TEST_CASE("random songs survive a save and load unchanged") {
    for (uint32_t seed = 1; seed <= 50; seed++) {
        CAPTURE(seed);
        Song original = testing::RandomSong(seed).make();
        Song loaded = throughText(original);
        REQUIRE(loaded == original);
    }
}

TEST_CASE("the default song survives a save and load unchanged") {
    Song song = makeDefaultSong();
    addDemoClip(song);
    normalize(song);
    CHECK(throughText(song) == song);
}

TEST_CASE("normalize is idempotent and leaves a valid song alone") {
    for (uint32_t seed = 1; seed <= 20; seed++) {
        Song song = testing::RandomSong(seed).make();
        Song again = song;
        normalize(again);
        CHECK(again == song);
    }
}

TEST_CASE("notes are stored as compact arrays, with defaults left out") {
    Song song;
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.length = clip.loopEnd = kPpq;
    Note plain;
    plain.id = song.newId<NoteId>();
    Note fancy = plain;
    fancy.id = song.newId<NoteId>();
    fancy.muted = true;
    fancy.colorTag = 3;
    fancy.ops.chance = 0.5f;
    clip.notes = {plain, fancy};

    json::Ref j(clipToJson(clip));
    const json_t* notes = json_object_get(j.get(), "notes");
    REQUIRE(json_array_size(notes) == 2);

    const json_t* first = json_array_get(notes, 0);
    CHECK(json_array_size(first) == 8); // no extras object
    CHECK(json::intAt(first, 6, -1) == 0);

    const json_t* second = json_array_get(notes, 1);
    REQUIRE(json_array_size(second) == 9);
    CHECK(json::intAt(second, 6, -1) == (1 | (3 << 8)));
    const json_t* ops = json_object_get(json_array_get(second, 8), "ops");
    CHECK(json_object_size(ops) == 1); // only the operator that differs from its default
    CHECK(json::getNumber(ops, "chance", 0) == doctest::Approx(0.5));
    CHECK(json_object_get(json_array_get(second, 8), "ch") == nullptr); // channel 1 is the default

    clip.notes[0].channel = 7;
    json::Ref k(clipToJson(clip));
    const json_t* withChannel = json_array_get(json_object_get(k.get(), "notes"), 0);
    CHECK(json::getInt(json_array_get(withChannel, 8), "ch", 0) == 7);
}

TEST_CASE("loading tolerates missing, wrong-typed and out-of-range fields") {
    json::Ref j = parse(R"({
        "timeSig": [7, 3],
        "swing": "lots",
        "loop": [960, 0],
        "nextId": 2,
        "clips": [
            {"id": 5, "length": 960, "notes": [[0, 0, 200, 2.0], [10], "junk", [100, 50, 60, 0.5, 0.5, 0, 0, 5]]},
            "not a clip"
        ],
        "tracks": [
            {"id": 9, "polyphony": 99, "slots": [5, null, 77], "arrangement": [{"clip": 404}]},
            {"id": 9, "name": "Duplicate id"}
        ],
        "scenes": [{}],
        "groups": [{"id": 3, "tracks": [9, 12345]}]
    })");
    Song s = songFromJson(j.get(), Song::kSchemaVersion);

    CHECK(s.timeSig.num == 7);
    CHECK(s.timeSig.den == 4); // 3 isn't a valid denominator
    CHECK(s.swing == 0);
    CHECK(s.loopEnd > s.loopStart);

    const Clip* clip = s.findClip(ClipId(5));
    REQUIRE(clip != nullptr);
    REQUIRE(clip->notes.size() == 2); // "[10]" and "junk" are dropped
    CHECK(clip->notes[0].length == 1);
    CHECK(clip->notes[0].pitch == 127);
    CHECK(clip->notes[0].velocity == 1.f);
    CHECK(clip->notes[0].id.valid());
    CHECK(clip->notes[1].id.value != 5); // a note can't share the clip's ID

    REQUIRE(s.tracks.size() == 2);
    CHECK(s.tracks[0].polyphony == kMaxVoices);
    CHECK(s.tracks[0].id != s.tracks[1].id);
    CHECK(s.scenes.size() == 3); // grown to the longest slot list
    CHECK(s.tracks[0].slots[0].clip == ClipId(5));
    CHECK_FALSE(s.tracks[0].slots[2].clip.has_value()); // clip 77 doesn't exist
    CHECK(s.tracks[1].slots.size() == 3);
    CHECK(s.tracks[0].arrangement.empty()); // instance of a missing clip
    CHECK(s.groups[0].tracks.size() == 1);

    // Fresh IDs never collide with loaded ones.
    CHECK(s.nextId > 9);
}

TEST_CASE("loading something that isn't a song gives a usable empty song") {
    json::Ref j(json_string("hello"));
    Song s = songFromJson(j.get(), Song::kSchemaVersion);
    CHECK(s.tracks.size() == 1);
    CHECK(s.scenes.size() == 1);
    CHECK(s.tracks[0].slots.size() == 1);
}

TEST_CASE("migration accepts current and older schemas, flags newer ones") {
    json::Ref j(json_object());
    CHECK(migrateSong(j.get(), 0));
    CHECK(migrateSong(j.get(), Song::kSchemaVersion));
    CHECK_FALSE(migrateSong(j.get(), Song::kSchemaVersion + 1));
}

TEST_CASE("schema 1 tracks saved with the old default of 8 voices become auto") {
    json::Ref j = parse(R"({"tracks": [{"id": 1, "polyphony": 8}, {"id": 2, "polyphony": 3}]})");
    Song s = songFromJson(j.get(), 1);
    CHECK(s.tracks[0].polyphony == kAutoVoices);
    CHECK(s.tracks[1].polyphony == 3);

    json::Ref current = parse(R"({"tracks": [{"id": 1, "polyphony": 8}]})");
    CHECK(songFromJson(current.get(), Song::kSchemaVersion).tracks[0].polyphony == 8);
}

TEST_CASE("songs saved before keys could be chosen have no key") {
    json::Ref j = parse(R"({"scale": {"root": 0, "scale": "major"}})");
    CHECK(songFromJson(j.get(), 2).scale == ScaleRef{});
    CHECK(ScaleRef{}.scale == "chromatic");
    CHECK(songFromJson(j.get(), Song::kSchemaVersion).scale == (ScaleRef{0, "major"}));
}

TEST_CASE("an old Random with velocity and timing loads as Random plus Humanize, with its links moved") {
    // Before 13 Oct 2026 Random had five knobs; velocity (3) and timing (4) became the Humanize device.
    Song song = makeDefaultSong();
    Device r;
    r.id = song.newId<DeviceId>();
    r.type = DeviceType::Random;
    r.name = "Random";
    r.params = {0.25f, 1.f, 0.f, 0.5f, 0.4f};
    song.tracks[0].devices.push_back(r);
    Modulator lfo;
    lfo.id = song.newId<ModulatorId>();
    Modulation route;
    route.target = ParamRef{ParamRef::Kind::Device, r.id.value, 4};
    lfo.routes.push_back(route);
    song.modulators.push_back(lfo);
    AutomationEnvelope lane;
    lane.id = song.newId<AutomationId>();
    lane.paramTarget = ParamRef{ParamRef::Kind::Device, r.id.value, 3};
    song.tracks[0].automation.push_back(lane);

    Song loaded = throughText(song);
    const std::vector<Device>& devices = loaded.tracks[0].devices;
    REQUIRE(devices.size() == 2);
    CHECK(devices[0].type == DeviceType::Random);
    CHECK(devices[0].params == std::vector<float>{0.25f, 1.f, 0.f});
    CHECK(devices[1].type == DeviceType::Humanize);
    CHECK(devices[1].params == std::vector<float>{0.4f, 0.5f, 0.f});
    ParamRef target = loaded.modulators[0].routes[0].target;
    CHECK(target.owner == devices[1].id.value);
    CHECK(target.param == chain::knob::kHumanizeTiming);
    ParamRef lanes = loaded.tracks[0].automation[0].paramTarget;
    CHECK(lanes.owner == devices[1].id.value);
    CHECK(lanes.param == chain::knob::kHumanizeVelocity);

    // A Random that never used them just loses the two unused knobs.
    song.tracks[0].devices[0].params = {0.25f, 1.f, 0.f, 0.f, 0.f};
    CHECK(throughText(song).tracks[0].devices.size() == 1);
}

TEST_CASE("a timeline tile's old velocity scale goes into its notes, in a copy where the clip plays other ways too") {
    // Before 15 Nov 2026 a tile could scale its notes' velocity ("velScale", DECISIONS §160).
    Song song = makeDefaultSong();
    song.clips.clear();
    Track& track = song.tracks[0];
    for (ClipSlot& slot : track.slots)
        slot.clip.reset();
    auto addClip = [&](std::vector<float> velocities) {
        Clip c;
        c.id = song.newId<ClipId>();
        c.length = 4 * kPpq;
        for (size_t k = 0; k < velocities.size(); k++) {
            Note n;
            n.id = song.newId<NoteId>();
            n.start = Tick(k) * kPpq;
            n.velocity = velocities[k];
            c.notes.push_back(n);
        }
        song.clips.emplace(c.id, c);
        return c.id;
    };
    ClipId shared = addClip({0.8f, 0.5f}), alone = addClip({0.8f}), loud = addClip({0.9f});
    auto addTile = [&](ClipId clip, Tick at) {
        ArrangerClip a;
        a.id = song.newId<ArrangementId>();
        a.clip = clip;
        a.position = at;
        a.length = 4 * kPpq;
        track.arrangement.push_back(a);
        return a.id;
    };
    std::map<uint64_t, float> scales;
    scales[addTile(shared, 0).value] = 0.5f;         // shared with a tile at 100%: a copy
    addTile(shared, 4 * kPpq);                       // plays the clip as it is
    scales[addTile(shared, 8 * kPpq).value] = 0.5f;  // the same scale shares that copy
    scales[addTile(alone, 12 * kPpq).value] = 0.5f;  // only use at 50%: the clip itself
    scales[addTile(alone, 16 * kPpq).value] = 0.75f; // another scale on it: a copy
    scales[addTile(loud, 20 * kPpq).value] = 1.5f;   // stays at most full velocity
    json::Ref j(songToJson(song));
    size_t i;
    json_t* tile;
    json_array_foreach(json_object_get(json_array_get(json_object_get(j.get(), "tracks"), 0), "arrangement"), i, tile) {
        uint64_t id = uint64_t(json_integer_value(json_object_get(tile, "id")));
        json_object_set_new(tile, "velScale", json_real(scales.count(id) ? scales[id] : 1.0));
    }

    Song loaded = songFromJson(j.get(), 15);
    const std::vector<ArrangerClip>& tiles = loaded.tracks[0].arrangement;
    REQUIRE(tiles.size() == 6);
    auto velocities = [&](const ArrangerClip& a) {
        std::vector<float> v;
        for (const Note& n : loaded.findClip(a.clip)->notes)
            v.push_back(n.velocity);
        return v;
    };
    CHECK(tiles[0].clip != shared);
    CHECK(tiles[2].clip == tiles[0].clip);
    CHECK(tiles[1].clip == shared);
    CHECK(velocities(tiles[0]) == std::vector<float>{0.4f, 0.25f});
    CHECK(velocities(tiles[1]) == std::vector<float>{0.8f, 0.5f});
    CHECK(tiles[3].clip == alone);
    CHECK(velocities(tiles[3]) == std::vector<float>{0.4f});
    CHECK(tiles[4].clip != alone);
    REQUIRE(velocities(tiles[4]).size() == 1);
    CHECK(velocities(tiles[4])[0] == doctest::Approx(0.6f));
    CHECK(velocities(tiles[5]) == std::vector<float>{1.f});
    CHECK(loaded.clips.size() == 5); // three clips and two copies, none left unused
    // Saved again, nothing is scaled twice.
    Song again = throughText(loaded);
    CHECK(again.findClip(again.tracks[0].arrangement[0].clip)->notes[0].velocity == doctest::Approx(0.4f));
}

TEST_CASE("a Transpose saved with the old ±48 semitone knob keeps its pitch") {
    // Before schema 6 Semitones went from -48 to +48, saved as 0..1 of that range.
    Song song = makeDefaultSong();
    auto transpose = [&](float semitones) {
        Device d = devices::makeDevice(DeviceType::Transpose, song.newId<DeviceId>());
        d.params[chain::knob::kSemitones] = (semitones + 48) / 96;
        song.tracks[0].devices.push_back(d);
        return d.id.value;
    };
    uint64_t up7 = transpose(7);
    transpose(36);
    Modulator lfo;
    lfo.id = song.newId<ModulatorId>();
    Modulation route;
    route.target = ParamRef{ParamRef::Kind::Device, up7, chain::knob::kSemitones};
    route.amount = 0.125f; // 12 of the old 96 semitones
    lfo.routes.push_back(route);
    song.modulators.push_back(lfo);
    AutomationEnvelope lane;
    lane.id = song.newId<AutomationId>();
    lane.paramTarget = route.target;
    lane.points = {AutoPoint{0, 0.5f}, AutoPoint{960, 0.625f}}; // 0 and +12 semitones
    song.tracks[0].automation.push_back(lane);
    json::Ref j(songToJson(song));

    Song loaded = songFromJson(j.get(), 5);
    const std::vector<Device>& d = loaded.tracks[0].devices;
    CHECK(d[0].params[chain::knob::kSemitones] * 48 - 24 == doctest::Approx(7));
    CHECK(d[0].params[chain::knob::kOctaves] * 8 - 4 == doctest::Approx(0));
    // Past +24 whole octaves move to the Octaves knob: +36 becomes +24 and one octave up.
    CHECK(d[1].params[chain::knob::kSemitones] * 48 - 24 == doctest::Approx(24));
    CHECK(d[1].params[chain::knob::kOctaves] * 8 - 4 == doctest::Approx(1));
    CHECK(loaded.modulators[0].routes[0].amount == doctest::Approx(0.25f));
    CHECK(loaded.tracks[0].automation[0].points[0].value == doctest::Approx(0.5f));
    CHECK(loaded.tracks[0].automation[0].points[1].value == doctest::Approx(0.75f));

    // A song saved at the current schema loads as it is.
    CHECK(songFromJson(j.get(), Song::kSchemaVersion).tracks[0].devices == song.tracks[0].devices);
}

TEST_CASE("lanes rest at 0 V, and an empty lane from an older file keeps sending what it did") {
    Song song = makeDefaultSong();
    auto lane = [&](float lo, float hi, std::vector<AutoPoint> points) {
        AutomationEnvelope l;
        l.id = song.newId<AutomationId>();
        l.rangeMin = lo;
        l.rangeMax = hi;
        l.points = std::move(points);
        song.tracks[0].automation.push_back(l);
    };
    lane(0, 10, {});                    // rested in the middle: 5 V
    lane(-5, 5, {});                    // rested at the bottom: -5 V
    lane(-5, 5, {});                    // rested in the middle: already 0 V
    lane(0, 10, {AutoPoint{0, 0.25f}}); // rested in the middle, but drawn
    lane(2, 8, {});                     // rested at the bottom: 2 V, the end nearest 0 V
    json::Ref j(songToJson(song));
    json_t* lanes = json_object_get(json_array_get(json_object_get(j.get(), "tracks"), 0), "automation");
    // Older files said for every lane whether it rested in the middle.
    for (size_t k = 0; k < 5; k++)
        json_object_set_new(json_array_get(lanes, k), "bipolar", json_boolean(k == 0 || k == 2 || k == 3));

    Song loaded = songFromJson(j.get(), Song::kSchemaVersion);
    const std::vector<AutomationEnvelope>& a = loaded.tracks[0].automation;
    auto volts = [&](size_t k) { return toVolts(a[k], evaluate(a[k], 480)); };
    CHECK(volts(0) == doctest::Approx(5));
    CHECK(volts(1) == doctest::Approx(-5));
    CHECK(volts(2) == doctest::Approx(0));
    CHECK(a[2].points.empty());
    CHECK(a[3].points.size() == 1);
    CHECK(volts(3) == doctest::Approx(2.5));
    CHECK(volts(4) == doctest::Approx(2));
    CHECK(a[4].points.empty());

    // A new file has no such flag, and loads as it was saved.
    json::Ref again(songToJson(loaded));
    json_t* first =
        json_array_get(json_object_get(json_array_get(json_object_get(again.get(), "tracks"), 0), "automation"), 0);
    CHECK(json_object_get(first, "bipolar") == nullptr);
    CHECK(throughText(loaded).tracks[0].automation == a);
}

TEST_CASE("a lane rests where 0 V falls in its range") {
    CHECK(restInRange(0, 10) == 0);
    CHECK(restInRange(-5, 5) == doctest::Approx(0.5f));
    CHECK(restInRange(-2, 8) == doctest::Approx(0.2f));
    CHECK(restInRange(2, 8) == 0);                          // 2 V, the end nearest 0 V
    CHECK(restInRange(-8, -2) == 1);                        // -2 V
    CHECK(restInRange(-120, 120) == doctest::Approx(0.5f)); // the tempo lane: 0 BPM added
}

TEST_CASE("what a track listens to is saved and loaded") {
    Song song = makeDefaultSong();
    REQUIRE(song.tracks.size() >= 2);
    song.tracks[1].listen = ListenSource::TrackBefore;
    song.tracks[1].listenTrack = song.tracks[0].id;
    song.tracks[0].listen = ListenSource::External;
    song.tracks[0].recordInput = RecordInput::Midi;
    Song loaded = throughText(song);
    CHECK(loaded == song);
    CHECK(loaded.tracks[1].listen == ListenSource::TrackBefore);
    CHECK(loaded.tracks[1].listenTrack == song.tracks[0].id);
    CHECK(loaded.tracks[0].listen == ListenSource::External);
    CHECK(loaded.tracks[2].listen == ListenSource::None); // left out of the file, and None on loading
}

TEST_CASE("a clip's picked colour is saved; the colour old songs stored with a clip stays unused") {
    Song song = makeDefaultSong();
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.ownColor = 0x65A7FA;
    clip.color = 0xEF806F; // what clips stored before they showed their track's colour
    song.clips.emplace(clip.id, clip);
    Song loaded = throughText(song);
    const Clip& back = loaded.clips.at(clip.id);
    CHECK(back.ownColor == 0x65A7FA);
    CHECK(back.shownColor(0x2DC08E) == 0x65A7FA);

    // An older file has only "color": the clip shows its track's colour.
    json::Ref j(songToJson(song));
    json_t* clips = json_object_get(j.get(), "clips");
    json_object_del(json_array_get(clips, json_array_size(clips) - 1), "ownColor");
    Song old = songFromJson(j.get(), Song::kSchemaVersion);
    CHECK(old.clips.at(clip.id).shownColor(0x2DC08E) == 0x2DC08E);
}

TEST_CASE("an empty slot without a stop button is saved and loaded") {
    Song song = makeDefaultSong();
    REQUIRE(song.tracks[0].slots.size() >= 2);
    song.tracks[0].slots[1].stop = false;
    Song loaded = throughText(song);
    CHECK_FALSE(loaded.tracks[0].slots[1].stop);
    CHECK(loaded.tracks[0].slots[0].stop);
    CHECK(loaded == song);
}

TEST_CASE("a timeline clip's stacking layer is saved and loaded") {
    Song song = makeDefaultSong();
    Clip clip;
    clip.id = song.newId<ClipId>();
    song.clips.emplace(clip.id, clip);
    ArrangerClip a;
    a.id = song.newId<ArrangementId>();
    a.clip = clip.id;
    a.length = kPpq * 4;
    a.layer = 2;
    song.tracks[0].arrangement.push_back(a);
    CHECK(throughText(song).tracks[0].arrangement[0].layer == 2);
}

TEST_CASE("the swing grid is saved, and swing on 1/8s moves the off-beat 1/8") {
    Song song = makeDefaultSong();
    song.swingStep = kPpq / 2;
    CHECK(throughText(song).swingStep == kPpq / 2);
    CHECK(swung(double(kPpq / 2), 1.f, kPpq / 2) == doctest::Approx(double(kPpq / 2 + kPpq / 4)));
}

/// A song with one Arpeggiator whose saved line holds `raw` steps as they were written then, migrated from `version`.
Device arpFromOldLine(const std::vector<int>& raw, int version, float inKey = 0) {
    Song song = makeDefaultSong();
    Device arp = devices::makeDevice(DeviceType::Arpeggiator, song.newId<DeviceId>());
    arp.params[chain::knob::kArpMoveUnit] = inKey; // then a switch: 0 or 1
    song.tracks[0].devices.push_back(arp);
    json::Ref j(songToJson(song));
    json_t* line = json_array();
    for (int v : raw)
        json_array_append_new(line, json_integer(v));
    json_t* devicesJ = json_object_get(json_array_get(json_object_get(j.get(), "tracks"), 0), "devices");
    json_object_set_new(json_array_get(devicesJ, 0), "line", line);
    REQUIRE(migrateSong(j.get(), version));
    return songFromJson(j.get(), Song::kSchemaVersion).tracks[0].devices[0];
}

TEST_CASE("Pattern lines saved before version 15 become sets of rows, and in key becomes Move by key steps") {
    // Version 14: rows 1 to 8 and 9 for all, with the octave bits of then (16).
    Device d = arpFromOldLine({1 | 16, 5 | 16, 9 | 16, 0 | 16}, 14, 1);
    CHECK(d.line == std::vector<uint8_t>{chain::stepOf(1), chain::stepOf(5), chain::kFullStep, 0});
    const devices::ParamInfo& unit = *devices::paramInfo(DeviceType::Arpeggiator, chain::knob::kArpMoveUnit);
    CHECK(devices::display(unit, d.params[chain::knob::kArpMoveUnit]) == doctest::Approx(float(chain::ArpMove::Key)));
    // Version 13: 5 was all.
    CHECK(arpFromOldLine({1 | 16, 5 | 16, 4 | 16}, 13).line ==
          std::vector<uint8_t>{chain::stepOf(1), chain::kFullStep, chain::stepOf(4)});
    // A device saved with fewer settings gets the new ones at their defaults.
    CHECK(d.params.size() == devices::deviceInfo(DeviceType::Arpeggiator).params.size());

    SUBCASE("a line saved now keeps its chords") {
        Song now = makeDefaultSong();
        Device a = devices::makeDevice(DeviceType::Arpeggiator, now.newId<DeviceId>());
        a.line = {chain::stepOf(5), chain::stepOf(8), chain::kFullStep, uint8_t(chain::stepOf(1) | chain::stepOf(3))};
        now.tracks[0].devices.push_back(a);
        json::Ref saved(songToJson(now));
        REQUIRE(migrateSong(saved.get(), Song::kSchemaVersion));
        CHECK(songFromJson(saved.get(), Song::kSchemaVersion).tracks[0].devices[0].line == a.line);
    }
}

TEST_CASE("a Pattern line saved before version 13 keeps its octaves and its gate") {
    Song song = makeDefaultSong();
    const auto& info = devices::deviceInfo(DeviceType::Arpeggiator).params;
    Device arp = devices::makeDevice(DeviceType::Arpeggiator, song.newId<DeviceId>());
    arp.params.resize(7); // the settings it had then
    arp.params[chain::knob::kGate] = devices::normalize(info[chain::knob::kGate], 120);
    arp.line = {1 | 2 << 4, 2 | 0 << 4, 3 | 1 << 4}; // rows 1 2 3, octaves +1 -1 0, as written then
    song.tracks[0].devices.push_back(arp);
    json::Ref j(songToJson(song));
    REQUIRE(migrateSong(j.get(), 12));
    Song loaded = songFromJson(j.get(), Song::kSchemaVersion);
    const Device& d = loaded.tracks[0].devices[0];
    REQUIRE(d.params.size() == info.size());
    auto shown = [&](int k) { return devices::display(info[size_t(k)], d.params[size_t(k)]); };
    using chain::ArpLane;
    CHECK(shown(chain::arpLaneFirst(ArpLane::Octave)) == doctest::Approx(1));
    CHECK(shown(chain::arpLaneFirst(ArpLane::Octave) + 1) == doctest::Approx(-1));
    CHECK(shown(chain::arpLaneFirst(ArpLane::Octave) + 2) == doctest::Approx(0));
    CHECK(shown(chain::arpLaneFirst(ArpLane::Gate) + 5) == doctest::Approx(120));
    CHECK(shown(chain::arpLaneFirst(ArpLane::Velocity)) == doctest::Approx(100));
    CHECK(d.line == std::vector<uint8_t>{chain::stepOf(1), chain::stepOf(2), chain::stepOf(3)});
}

TEST_CASE("a setting an old file didn't have loads at its default, not as a choice on the shorter list") {
    Song song;
    Track track;
    track.id = song.newId<TrackId>();
    Device echo = devices::makeDevice(DeviceType::Echo, song.newId<DeviceId>());
    Device repeat = devices::makeDevice(DeviceType::NoteRepeat, song.newId<DeviceId>());
    track.devices = {echo, repeat};
    song.tracks.push_back(track);
    for (int schema : {8, 11, 16}) {
        json::Ref j(songToJson(song));
        json_t* devicesJ = json_object_get(json_array_get(json_object_get(j.get(), "tracks"), 0), "devices");
        for (size_t i = 0; i < 2; i++)
            json_array_clear(json_object_get(json_array_get(devicesJ, i), "params"));
        Song loaded = songFromJson(j.get(), schema);
        CHECK(loaded.tracks[0].devices[0].params == echo.params);
        CHECK(loaded.tracks[0].devices[1].params == repeat.params);
    }
}
