#pragma once

#include "Commands.hpp"
#include "NoteEdits.hpp"
#include "Song.hpp"
#include "TrackCommands.hpp"

#include <optional>
#include <string>
#include <vector>

/// Pasting notes at the time they were copied from, on any track (docs/DECISIONS.md §256).
namespace tessera::pasteNotes {

/// Where copied notes came from: enough to put them at the same time somewhere else, also once that clip is gone.
struct Origin {
    Clip frame;     // the clip's length and loop, without its contents
    Tick first = 0; // the earliest copied note, in clip ticks
    // Copied from a timeline clip: that clip, and the song tick the earliest note plays at.
    std::optional<ArrangerClip> instance;
    Tick song = 0;
    int slot = -1; // copied from a slot of the clips panel: its scene
};

/// Describes `notes` of `clip` on `track` for a later paste. `instance` is the timeline clip they were seen in; without
/// one, a clip that is only on the timeline counts as its first timeline clip there.
Origin originOf(const Track& track, const Clip& clip, const edits::NoteList& notes, const ArrangerClip* instance);

/// Where to paste. With `slot`, into that slot of the clips panel. Otherwise at the song time the notes came from, or,
/// when they or `clip` aren't on the timeline, at the same place in `clip` or in the slot of the same scene.
struct Target {
    TrackId track;
    ClipId clip;
    int slot = -1;
};

/// A paste ready to perform. `command` is null when nothing can be pasted; `already` says the notes are there now.
struct Result {
    CommandPtr command;
    ClipId clip;
    ArrangementId instance; // the timeline clip that holds them, if any
    edits::IdSet notes;
    bool already = false;
};

/// Pastes `notes` (starts relative to the earliest) at their original time. A clip that is there takes them; an empty
/// place gets a new clip with the length and loop of the copied one, cut to the free space so no other clip changes.
Result atOriginalTime(const Song& song, const Origin& origin, edits::NoteList notes, const Target& target,
                      const NextId& nextId);

} // namespace tessera::pasteNotes
