#include "../src/model/Arrangement.hpp"
#include "../src/model/PasteNotes.hpp"
#include "../src/model/TrackCommands.hpp"
#include "doctest.h"

using namespace tessera;

namespace {

constexpr Tick kBar = kPpq * 4;

/// Two tracks with two slots each; the first has a two-bar clip with a note on beats 2 and 6.
struct PasteSong {
    Song song;
    TrackId from, to;
    ClipId clip;

    PasteSong() {
        for (TrackId* id : {&from, &to}) {
            Track t;
            t.id = song.newId<TrackId>();
            t.slots.resize(2);
            *id = t.id;
            song.tracks.push_back(t);
        }
        clip = addClip(2 * kBar);
        Clip& c = song.clips[clip];
        for (Tick at : {kPpq, 5 * kPpq}) {
            Note n;
            n.id = song.newId<NoteId>();
            n.start = at;
            n.length = kPpq;
            n.pitch = 60;
            c.notes.push_back(n);
        }
    }
    ClipId addClip(Tick length) {
        Clip c;
        c.id = song.newId<ClipId>();
        c.length = c.loopEnd = length;
        song.clips[c.id] = c;
        return c.id;
    }
    Track& track(TrackId id) { return *song.findTrack(id); }
    ArrangementId place(TrackId on, ClipId id, Tick at, Tick length, Tick offset = 0) {
        ArrangerClip a;
        a.id = song.newId<ArrangementId>();
        a.clip = id;
        a.position = at;
        a.length = length;
        a.offset = offset;
        track(on).arrangement.push_back(a);
        return a.id;
    }
    NextId ids() {
        return [this] { return song.nextId++; };
    }
    /// The clip's notes as the clipboard keeps them: from 0.
    edits::NoteList copied() {
        edits::NoteList out = song.clips[clip].notes;
        for (Note& n : out) {
            n.start -= kPpq;
            n.id = song.newId<NoteId>();
        }
        return out;
    }
    pasteNotes::Origin origin() {
        return pasteNotes::originOf(track(from), song.clips[clip], song.clips[clip].notes, nullptr);
    }
    pasteNotes::Result paste(pasteNotes::Target target) {
        return pasteNotes::atOriginalTime(song, origin(), copied(), target, ids());
    }
    /// What `on` plays on the timeline, as note starts.
    std::vector<Tick> plays(TrackId on) {
        std::vector<Tick> out;
        for (const ArrangerClip& a : track(on).arrangement) {
            std::vector<TimedNote> notes;
            renderInstance(song.clips[a.clip], a, notes);
            for (const TimedNote& n : notes)
                out.push_back(n.start);
        }
        std::sort(out.begin(), out.end());
        return out;
    }
};

} // namespace

TEST_CASE("paste notes: an empty track gets a clip like the copied one, at the same time") {
    PasteSong s;
    s.place(s.from, s.clip, 3 * kBar, 4 * kBar, kBar / 2); // starts half a bar in, and loops
    Song before = s.song;
    pasteNotes::Result r = s.paste({s.to, ClipId(), -1});
    REQUIRE(r.command);
    r.command->apply(s.song);
    CHECK(s.plays(s.to) == s.plays(s.from));
    CHECK(s.track(s.to).arrangement.size() == 1);
    CHECK(s.track(s.to).arrangement[0].position == 3 * kBar);
    CHECK(s.track(s.to).arrangement[0].length == 4 * kBar);
    CHECK(r.notes.size() == 2);
    r.command->revert(s.song);
    CHECK(s.track(s.to).arrangement.empty());
    CHECK(s.song.clips.size() == before.clips.size());
}

TEST_CASE("paste notes: a clip that is already at that time takes them, wherever it starts") {
    PasteSong s;
    s.place(s.from, s.clip, 4 * kBar, 2 * kBar);
    ClipId other = s.addClip(4 * kBar);
    s.place(s.to, other, 3 * kBar, 4 * kBar);
    pasteNotes::Result r = s.paste({s.to, other, -1});
    REQUIRE(r.command);
    CHECK(r.clip == other);
    r.command->apply(s.song);
    CHECK(s.plays(s.to) == s.plays(s.from));
    CHECK(s.track(s.to).arrangement.size() == 1);
}

TEST_CASE("paste notes: a new clip never covers or cuts the clips around it") {
    PasteSong s;
    s.place(s.from, s.clip, 4 * kBar, 2 * kBar);
    ClipId other = s.addClip(kBar);
    s.place(s.to, other, 3 * kBar, kBar + kPpq / 2); // reaches half a beat into the copied clip's place
    s.place(s.to, other, 5 * kBar, kBar);
    pasteNotes::Result r = s.paste({s.to, ClipId(), -1});
    REQUIRE(r.command);
    r.command->apply(s.song);
    REQUIRE(s.track(s.to).arrangement.size() == 3);
    const ArrangerClip* made = nullptr;
    for (const ArrangerClip& a : s.track(s.to).arrangement)
        if (a.id == r.instance)
            made = &a;
    REQUIRE(made);
    CHECK(made->position == 4 * kBar + kPpq / 2);
    CHECK(instanceEnd(*made) == 5 * kBar);
    CHECK(s.plays(s.to) == std::vector<Tick>{4 * kBar + kPpq});
}

TEST_CASE("paste notes: between slots they keep the scene and their place in the clip") {
    PasteSong s;
    s.track(s.from).slots[1].clip = s.clip;
    pasteNotes::Result r = s.paste({s.to, ClipId(), -1});
    REQUIRE(r.command);
    r.command->apply(s.song);
    CHECK_FALSE(s.track(s.to).slots[0].clip);
    REQUIRE(s.track(s.to).slots[1].clip);
    const Clip& made = s.song.clips[*s.track(s.to).slots[1].clip];
    CHECK(made.length == 2 * kBar);
    REQUIRE(made.notes.size() == 2);
    CHECK(made.notes[0].start == kPpq);
    CHECK(made.notes[1].start == 5 * kPpq);

    // A picked slot wins over the scene they came from.
    r = s.paste({s.to, ClipId(), 0});
    REQUIRE(r.command);
    r.command->apply(s.song);
    CHECK(s.track(s.to).slots[0].clip);
}

TEST_CASE("paste notes: on the notes they were copied from nothing is doubled, and audio tracks take none") {
    PasteSong s;
    s.place(s.from, s.clip, 0, 2 * kBar);
    pasteNotes::Result r = s.paste({s.from, s.clip, -1});
    CHECK(r.already);
    CHECK_FALSE(r.command);
    s.track(s.to).type = TrackType::Audio;
    CHECK_FALSE(s.paste({s.to, ClipId(), -1}).command);
}
