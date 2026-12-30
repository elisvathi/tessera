#pragma once

#include "../../model/NoteEdits.hpp"
#include "../../model/PasteNotes.hpp"
#include "../../model/Track.hpp"

#include <string>
#include <vector>

namespace tessera {

/// Copied notes, shared by every Tessera and editor in the session (copy in one clip, paste in another).
/// Notes are stored relative to the earliest one, so pasting keeps their timing (EDITOR_UX §4.3).
class NoteClipboard {
  public:
    static NoteClipboard& get();

    /// Keeps `notes`, the names of the note curves of the track they came from (noteCurveNames), and where they were.
    void copy(const edits::NoteList& notes, std::vector<std::string> curveNames, pasteNotes::Origin origin);
    bool empty() const { return notes.empty(); }
    /// Where the notes were when they were copied, for pasting them at the same time (docs/DECISIONS.md §256).
    const pasteNotes::Origin& origin() const { return from; }
    /// Whether notes were copied after any clips, so Paste in the song pane knows which of the two is meant.
    bool newest() const { return copiedLast; }
    /// Clips were copied: they are what the song pane pastes now.
    void clipsCopied() { copiedLast = false; }

    /// The clipboard's notes placed at `at`, with fresh IDs. Their note curves go to `target`'s curves of the same
    /// names; points with no such curve are dropped (docs/DECISIONS.md §212).
    edits::NoteList pasteAt(Tick at, const edits::IdSource& newId, const Track* target) const;

  private:
    edits::NoteList notes; // starts relative to the first note
    std::vector<std::string> curveNames;
    pasteNotes::Origin from;
    bool copiedLast = false;
};

} // namespace tessera
