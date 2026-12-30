#include "NoteClipboard.hpp"

#include "../../model/NoteCurves.hpp"

#include <algorithm>

namespace tessera {

NoteClipboard& NoteClipboard::get() {
    static NoteClipboard clipboard;
    return clipboard;
}

void NoteClipboard::copy(const edits::NoteList& source, std::vector<std::string> names, pasteNotes::Origin origin) {
    notes = source;
    from = std::move(origin);
    copiedLast = true;
    curveNames = std::move(names);
    if (notes.empty())
        return;
    Tick first = notes.front().start;
    for (const Note& n : notes)
        first = std::min(first, n.start);
    for (Note& n : notes)
        n.start -= first;
}

edits::NoteList NoteClipboard::pasteAt(Tick at, const edits::IdSource& newId, const Track* target) const {
    edits::NoteList out = notes;
    for (Note& n : out) {
        n.id = newId();
        n.start += std::max<Tick>(0, at);
        matchNoteCurves(n, curveNames, target);
    }
    return out;
}

} // namespace tessera
