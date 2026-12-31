#include "doctest.h"

#include "../src/model/Commands.hpp"
#include "../src/model/NoteOperators.hpp"
#include "../src/model/Serialize.hpp"
#include "../src/model/Ties.hpp"

#include <jansson.h>

using namespace tessera;
using namespace tessera::ties;

namespace {

/// A note for these tests, in clip ticks.
Note note(uint64_t id, Tick start, Tick length, int pitch, bool tied = false) {
    Note n;
    n.id = NoteId(id);
    n.start = start;
    n.length = length;
    n.pitch = int8_t(pitch);
    n.tied = tied;
    return n;
}

/// The note with `id` in `notes`.
const Note& byId(const NoteList& notes, uint64_t id) {
    for (const Note& n : notes)
        if (n.id.value == id)
            return n;
    FAIL("no such note");
    return notes.front();
}

constexpr Tick Q = kPpq; // a quarter note

} // namespace

TEST_CASE("Ties: a tied note continues the note that ends where it starts") {
    NoteList notes = {note(1, 0, Q, 48), note(2, Q, Q, 51, true), note(3, 3 * Q, Q, 55, true)};
    std::vector<int> p = partners(notes);
    CHECK(p[0] == -1);
    CHECK(p[1] == 0);
    CHECK(p[2] == -1); // a gap before it: the tie is broken and it plays as a normal note
}

TEST_CASE("Ties: overlapping notes tie, other channels and muted notes don't") {
    NoteList notes = {note(1, 0, Q + 10, 48), note(2, Q, Q, 51, true)};
    CHECK(partners(notes)[1] == 0);
    notes[0].channel = 2;
    CHECK(partners(notes)[1] == -1);
    notes[0].channel = 1;
    notes[0].muted = true;
    CHECK(partners(notes)[1] == -1);
}

TEST_CASE("Ties: chord to chord, each note continues the nearest pitch once") {
    NoteList notes = {note(1, 0, Q, 60),          note(2, 0, Q, 64),          note(3, 0, Q, 67),
                      note(4, Q, Q, 62, true),    note(5, Q, Q, 65, true),    note(6, Q, Q, 69, true)};
    std::vector<int> p = partners(notes);
    CHECK(p[3] == 0);
    CHECK(p[4] == 1);
    CHECK(p[5] == 2);
}

TEST_CASE("Ties: tying closes small gaps and trims overlaps") {
    NoteList notes = {note(1, 0, Q - 40, 48), note(2, Q, Q / 2, 51), note(3, Q + Q / 2 + 20, Q, 53)};
    IdSet tied;
    NoteList out = tie(notes, {NoteId(1), NoteId(2), NoteId(3)}, &tied);
    CHECK(tied.size() == 2);
    CHECK(byId(out, 1).end() == Q);
    CHECK(byId(out, 2).end() == Q + Q / 2 + 20);
    CHECK(byId(out, 2).tied);
    CHECK(byId(out, 3).tied);
    CHECK_FALSE(byId(out, 1).tied);

    // Far apart: nothing happens.
    NoteList apart = {note(1, 0, Q, 48), note(2, 3 * Q, Q, 51)};
    CHECK_FALSE(tie(apart, {NoteId(1), NoteId(2)})[1].tied);
}

TEST_CASE("Ties: one selected note ties to the note before it") {
    NoteList notes = {note(1, 0, Q + 30, 48), note(2, Q, Q, 51)};
    NoteList out = tie(notes, {NoteId(2)});
    CHECK(byId(out, 2).tied);
    CHECK(byId(out, 1).end() == Q);
    CHECK(allTied(out, {NoteId(2)}));
    CHECK_FALSE(allTied(notes, {NoteId(2)}));
}

TEST_CASE("Ties: the glide runs from the first pitch to the second across the joint") {
    Note a = note(1, 0, Q, 48);
    Note b = note(2, Q, Q, 52, true);
    b.glideBefore = Q / 4;
    b.glideAfter = Q / 4;
    Glide g = glideOf(a, b);
    CHECK(g.from == Q - Q / 4);
    CHECK(g.to == Q + Q / 4);
    CHECK(pitchAt(g, 0) == doctest::Approx(48));
    CHECK(pitchAt(g, double(Q)) == doctest::Approx(50));
    CHECK(pitchAt(g, double(2 * Q)) == doctest::Approx(52));
    // Ends stay inside the two notes.
    b.glideBefore = 10 * Q;
    CHECK(glideOf(a, b).from == 0);
}

TEST_CASE("Ties: untie keeps the glide as the notes' own pitch curves, or drops it") {
    NoteList notes = {note(1, 0, Q, 48), note(2, Q, Q, 52, true)};
    notes[1].glideBefore = Q / 2;
    notes[1].glideAfter = Q / 2;
    NoteList kept = untie(notes, {NoteId(2)}, true);
    const Note& a = byId(kept, 1);
    const Note& b = byId(kept, 2);
    CHECK_FALSE(b.tied);
    CHECK(b.glideAfter == 0);
    // The first note starts moving halfway and reaches the middle (+2) at its end.
    CHECK(expressionAt(a.pitchExpr, 0.25f, 0) == doctest::Approx(0));
    CHECK(expressionAt(a.pitchExpr, 1.f, 0) == doctest::Approx(2));
    // The second starts 2 below its pitch and arrives halfway.
    CHECK(expressionAt(b.pitchExpr, 0.f, 0) == doctest::Approx(-2));
    CHECK(expressionAt(b.pitchExpr, 0.5f, 0) == doctest::Approx(0));
    CHECK(expressionAt(b.pitchExpr, 0.9f, 0) == doctest::Approx(0));

    NoteList dropped = untie(notes, {NoteId(2)}, false);
    CHECK(byId(dropped, 1).pitchExpr.empty());
    CHECK(byId(dropped, 2).pitchExpr.empty());
}

TEST_CASE("Ties: tying again turns a kept glide back into the tie's glide (issue #22)") {
    for (float shape : {0.f, 0.5f}) {
        NoteList notes = {note(1, 0, Q, 48), note(2, Q, Q, 52, true)};
        notes[1].glideBefore = Q / 2;
        notes[1].glideAfter = Q / 4;
        notes[1].glideShape = shape;
        NoteList again = tie(untie(notes, {NoteId(2)}, true), {NoteId(2)});
        const Note& b = byId(again, 2);
        CHECK(b.tied);
        CHECK(byId(again, 1).pitchExpr.empty());
        CHECK(b.pitchExpr.empty());
        CHECK(b.glideBefore == Q / 2);
        CHECK(b.glideAfter == Q / 4);
        CHECK(b.glideShape == doctest::Approx(shape).epsilon(0.01));
    }
}

TEST_CASE("Ties: a tie and its glide are saved and loaded") {
    Note n = note(7, Q, Q, 52, true);
    n.glideBefore = 120;
    n.glideAfter = 240;
    n.glideShape = 0.5f;
    Clip clip;
    clip.id = ClipId(3);
    clip.notes = {note(8, 0, Q, 60), n};
    json_t* j = clipToJson(clip);
    Clip back = clipFromJson(j);
    json_decref(j);
    REQUIRE(back.notes.size() == 2);
    CHECK(back.notes[1] == n);
    CHECK_FALSE(back.notes[0].tied);
}

TEST_CASE("Ties: an imported legato line gets ties at its hand-overs, chords stay chords") {
    NoteList line = {note(1, 0, Q + 30, 60), note(2, Q, Q + 20, 62), note(3, 2 * Q, Q, 64), note(4, 4 * Q, Q, 65)};
    NoteList out = tieHandovers(line);
    CHECK(byId(out, 1).end() == Q);
    CHECK(byId(out, 2).tied);
    CHECK(byId(out, 3).tied);
    CHECK_FALSE(byId(out, 4).tied); // played apart

    NoteList chords = {note(1, 0, Q, 60), note(2, 0, Q, 64), note(3, Q - 10, Q, 62)};
    NoteList same = tieHandovers(chords);
    for (const Note& n : same)
        CHECK_FALSE(n.tied);
}

namespace {

/// The pitch the two notes play at clip tick t: note, own curve and the tie's glide together.
float heard(const NoteList& notes, Tick t) {
    const Note &a = byId(notes, 1), &b = byId(notes, 2);
    const Note& n = t < b.start ? a : b;
    Glide g = glideOf(a, b);
    float glide = b.tied && g.moves() ? float(pitchAt(g, double(t))) - float(n.pitch) : 0;
    return float(n.pitch) + expressionAt(n.pitchExpr, float(t - n.start) / float(n.length), 0) + glide;
}

/// Two tied notes with a glide of `shape` over the joint.
NoteList gliding(float shape) {
    NoteList notes = {note(1, 0, 4 * Q, 48), note(2, 4 * Q, 4 * Q, 60, true)};
    notes[1].glideBefore = notes[1].glideAfter = Q;
    notes[1].glideShape = shape;
    return notes;
}

} // namespace

TEST_CASE("Ties: a glide written as curves plays the same line, with few points") {
    for (float shape : {0.f, 0.5f, -0.8f}) {
        NoteList notes = gliding(shape), drawn = glidesAsCurves(notes);
        CHECK(byId(drawn, 2).tied);
        CHECK(byId(drawn, 2).glideBefore == 0);
        CHECK(byId(drawn, 1).pitchExpr.size() <= 5);
        for (Tick t = 0; t < 8 * Q; t += 30)
            CHECK(heard(drawn, t) == doctest::Approx(heard(notes, t)).epsilon(0.002));
        // Nothing drawn: the glide goes back to its tie.
        CHECK(oneLine(notes, drawn) == notes);
    }
}

TEST_CASE("Ties: one line moves the pitch of tied notes") {
    NoteList notes = gliding(0);
    SUBCASE("a curve drawn next to a glide takes the glide in, and sounds as both did") {
        NoteList both = notes;
        both[1].pitchExpr = {{0, 0, 0}, {0.5f, 1, 0}, {1, 0, 0}};
        NoteList out = oneLine(notes, both);
        CHECK(byId(out, 2).tied);
        CHECK(byId(out, 2).glideAfter == 0);
        for (Tick t = 0; t < 8 * Q; t += 30)
            CHECK(heard(out, t) == doctest::Approx(heard(both, t)).epsilon(0.002));
    }
    SUBCASE("an edit of the written-out line keeps it; a change elsewhere on the notes gives the glide back") {
        NoteList drawn = glidesAsCurves(notes);
        NoteList edited = drawn;
        edited[1].pitchExpr.back().value = 2;
        CHECK(oneLine(notes, edited) == edited);
        NoteList louder = drawn;
        louder[1].velocity = 0.3f;
        NoteList back = oneLine(notes, louder);
        CHECK(byId(back, 2).glideAfter == Q);
        CHECK(byId(back, 2).velocity == 0.3f);
        CHECK(byId(back, 1).pitchExpr.empty());
    }
    SUBCASE("a new glide takes the place of the curve across it, wider or narrower") {
        NoteList curved = notes;
        curved[1].pitchExpr = {{0.5f, 0, 0}, {0.75f, 1, 0}, {1, 0, 0}};
        curved = oneLine(notes, curved);
        for (Tick width : {2 * Q, Q / 2}) {
            NoteList dragged = curved;
            dragged[1].glideBefore = dragged[1].glideAfter = width;
            NoteList out = oneLine(curved, dragged);
            CHECK(byId(out, 2).glideAfter == 0);
            CHECK(heard(out, 4 * Q - width) == doctest::Approx(48).epsilon(0.002));
            CHECK(heard(out, 4 * Q) == doctest::Approx(54).epsilon(0.002));
            CHECK(heard(out, 4 * Q + width) == doctest::Approx(60).epsilon(0.002));
            CHECK(heard(out, 7 * Q) == doctest::Approx(61).epsilon(0.002));
        }
    }
    SUBCASE("tying notes with drawn curves that happen to meet keeps the drawing") {
        NoteList drawn = {note(1, 0, 4 * Q, 48), note(2, 4 * Q, 4 * Q, 50)};
        drawn[0].pitchExpr = {{0, 0, 0}, {0.3f, 5, 0}, {0.6f, -3, 0}, {1, 1, 0}};
        drawn[1].pitchExpr = {{0, -1, 0}, {0.5f, 4, 0}, {1, 2, 0}};
        NoteList tied = oneLine(drawn, tie(drawn, {NoteId(2)}));
        CHECK(byId(tied, 2).tied);
        CHECK(byId(tied, 1).pitchExpr == drawn[0].pitchExpr);
        CHECK(byId(tied, 2).pitchExpr == drawn[1].pitchExpr);
    }
}

TEST_CASE("Ties: a bend drawn between tied notes still meets at the joint when one of them moves up or down") {
    // Three notes, up and back down, with the glides written out as points (as in the user's song).
    NoteList glides = {note(1, 0, 4 * Q, 60), note(2, 4 * Q, 4 * Q, 62, true), note(3, 8 * Q, 4 * Q, 60, true)};
    for (size_t i : {1, 2})
        glides[i].glideBefore = glides[i].glideAfter = Q;
    glides[1].glideShape = 0.4f;
    NoteList drawn = glidesAsCurves(glides);
    auto joints = [](const NoteList& l) {
        for (size_t i = 0; i + 1 < l.size(); i++)
            CHECK(l[i].pitch + expressionAt(l[i].pitchExpr, 1, 0) ==
                  doctest::Approx(l[i + 1].pitch + expressionAt(l[i + 1].pitchExpr, 0, 0)).epsilon(0.0001));
    };
    auto moved = [](NoteList l, size_t i, int pitch) {
        l[i].pitch = int8_t(pitch);
        return l;
    };
    SUBCASE("it plays what the glide would") {
        for (int pitch : {67, 61, 55}) {
            NoteList out = oneLine(drawn, moved(drawn, 1, pitch));
            joints(out);
            NoteList want = moved(glides, 1, pitch);
            for (Tick t = 0; t < 7 * Q; t += 30)
                CHECK(std::abs(heard(out, t) - heard(want, t)) < 0.05f);
            CHECK(out[1].pitchExpr.size() == drawn[1].pitchExpr.size());
        }
    }
    SUBCASE("the first and the last note too, and a glide opened as a curve") {
        joints(oneLine(drawn, moved(drawn, 0, 48)));
        joints(oneLine(drawn, moved(drawn, 2, 72)));
        joints(oneLine(glides, moved(drawn, 1, 67)));
    }
    SUBCASE("through the same pitch and on, a step at a time") {
        NoteList now = drawn;
        for (int pitch : {61, 60, 59, 58, 64}) {
            now = oneLine(now, moved(now, 1, pitch));
            joints(now);
        }
        CHECK(heard(now, 2 * Q) == doctest::Approx(60));
        CHECK(heard(now, 6 * Q) == doctest::Approx(64));
    }
    SUBCASE("notes moved together keep their points, and so does a jump someone drew") {
        NoteList all = drawn;
        for (Note& n : all)
            n.pitch = int8_t(n.pitch + 3);
        CHECK(oneLine(drawn, all) == all);
        NoteList jump = drawn;
        jump[1].pitchExpr.front().value = 5;
        NoteList up = moved(jump, 1, 64);
        CHECK(oneLine(jump, up)[1].pitchExpr.front().value == 5);
    }
}

TEST_CASE("Ties: an edit of written-out glides is one step, and undo gives the ties their glides back") {
    Song song;
    Clip clip;
    clip.id = song.newId<ClipId>();
    clip.length = 8 * Q;
    clip.notes = gliding(0.3f);
    song.clips[clip.id] = clip;
    NoteList drawn = glidesAsCurves(clip.notes), edited = drawn;
    CHECK(editNotes(song, "Nothing", clip.id, drawn, drawn) == nullptr);
    edited[1].pitchExpr.back().value = 2;
    CommandPtr command = editNotes(song, "Draw bend", clip.id, drawn, edited);
    REQUIRE(command);
    command->apply(song);
    CHECK(song.clips[clip.id].notes == edited);
    command->revert(song);
    CHECK(song.clips[clip.id].notes == clip.notes);
}

TEST_CASE("Ties: two selected notes of a chord tie to each other, not to the nearest pitch") {
    // C4 and E4, then G4: E4 is nearer to G4, but the user selects C4 and G4.
    const NoteList chord = {note(1, 0, Q, 60), note(2, 0, Q, 64), note(3, Q, Q, 67)};
    NoteList tied = tie(chord, {NoteId(1), NoteId(3)});
    CHECK(byId(tied, 3).tied);
    CHECK(partners(tied)[2] == 0);
    CHECK(allTied(tied, {NoteId(1), NoteId(3)}));
    CHECK(allTied(tied, {NoteId(3)})); // J on the tied note alone still unties
    CHECK_FALSE(byId(untie(tied, {NoteId(3)}, false), 3).tied);
    // Selecting the other pair moves the tie instead of untying it.
    CHECK_FALSE(allTied(tied, {NoteId(2), NoteId(3)}));
    CHECK(partners(tie(tied, {NoteId(2), NoteId(3)}))[2] == 1);

    // It stays on that note when the two move apart in pitch, together with a chord or alone, and after a save.
    NoteList moved = tied;
    moved[2].pitch = 71;
    CHECK(partners(moved)[2] == 1); // on its own the rule would now pick E4
    CHECK(partners(oneLine(tied, moved))[2] == 0);
    moved = tied;
    for (Note& n : moved)
        n.pitch = int8_t(n.pitch + 5);
    CHECK(oneLine(tied, moved) == moved);
    CHECK(partners(moved)[2] == 0);
    // Taken away from it, the tie is free to find another.
    moved = tied;
    moved[0].length = Q / 2;
    CHECK(partners(oneLine(tied, moved))[2] == 1);
}

TEST_CASE("Ties: a chosen tie leaves the other ties of the chord where they were") {
    // D4 is tied on from E4 by the nearest-pitch rule; then C4 and G4 are tied by hand.
    NoteList chords = {note(1, 0, Q, 60), note(2, 0, Q, 64), note(3, 0, Q, 72), note(4, Q, Q, 65, true),
                       note(5, Q, Q, 67)};
    CHECK(partners(chords)[3] == 1);
    NoteList out = tie(chords, {NoteId(3), NoteId(5)});
    CHECK(partners(out)[3] == 1);
    CHECK(partners(out)[4] == 2);
    // A selection that already is tied, note by note, unties as a whole.
    IdSet all = {NoteId(2), NoteId(3), NoteId(4), NoteId(5)};
    CHECK(allTied(out, all));
}

TEST_CASE("Ties: the note a tie was made with is saved and loaded, and an old file keeps the nearest pitch") {
    Clip clip;
    clip.id = ClipId(3);
    clip.notes = tie({note(1, 0, Q, 60), note(2, 0, Q, 64), note(3, Q, Q, 67)}, {NoteId(1), NoteId(3)});
    json_t* j = clipToJson(clip);
    CHECK(clipFromJson(j).notes == clip.notes);
    json_decref(j);
    CHECK(partners({note(1, 0, Q, 60), note(2, 0, Q, 64), note(3, Q, Q, 67, true)})[2] == 1);
}
