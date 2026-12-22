#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace tessera {

/// What the Inspector shows: the selected notes, the open clip or the selected track.
enum class InspectorTab : int { Note, Clip, Track };

/// Which tab the Inspector is on (docs/DECISIONS.md §223). It follows what the user selects: notes, a clip or a track.
/// Playback, a launch or a scene change never moves it, and a tab picked by hand stays until something else is
/// selected. Both editors share it.
class InspectorFocus {
  public:
    InspectorTab tab() const { return shown; }
    /// The user selected a clip or a track, or picked a tab.
    void show(InspectorTab t) { shown = t; }

    /// Tells it which notes are selected, each frame: how many, and a number that changes with the clip and the notes.
    /// New notes open the Note tab; with none left it goes back to the clip.
    void notes(size_t count, uint64_t mark) {
        bool changed = count != seenCount || mark != seenMark;
        seenCount = count;
        seenMark = mark;
        if (count == 0) {
            if (shown == InspectorTab::Note)
                shown = InspectorTab::Clip;
        } else if (changed) {
            shown = InspectorTab::Note;
        }
    }

    /// Whether a section is open: as it was last folded or unfolded, else `byDefault`.
    bool sectionOpen(const std::string& name, bool byDefault) const {
        auto it = sections.find(name);
        return it == sections.end() ? byDefault : it->second;
    }
    void setSection(const std::string& name, bool open) { sections[name] = open; }

    /// The sections folded or unfolded by hand; saved with the patch.
    std::map<std::string, bool> sections;

  private:
    InspectorTab shown = InspectorTab::Clip;
    size_t seenCount = 0;
    uint64_t seenMark = 0;
};

} // namespace tessera
