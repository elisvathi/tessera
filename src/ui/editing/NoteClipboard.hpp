#pragma once

#include "../../model/NoteEdits.hpp"
#include "../../model/Track.hpp"

#include <string>
#include <vector>

namespace tessera {

/// Copied notes, shared by every Tessera and editor in the session (copy in one clip, paste in another).
/// Notes are stored relative to the earliest one, so pasting keeps their timing (EDITOR_UX §4.3).
class NoteClipboard {
  public:
    static NoteClipboard& get();

    /// Keeps `notes`, and the names of the note curves of the track they came from (noteCurveNames).
    void copy(const edits::NoteList& notes, std::vector<std::string> curveNames);
    bool empty() const { return notes.empty(); }

    /// The clipboard's notes placed at `at`, with fresh IDs. Their note curves go to `target`'s curves of the same
    /// names; points with no such curve are dropped (docs/DECISIONS.md §212).
    edits::NoteList pasteAt(Tick at, const edits::IdSource& newId, const Track* target) const;

  private:
    edits::NoteList notes; // starts relative to the first note
    std::vector<std::string> curveNames;
};

} // namespace tessera
