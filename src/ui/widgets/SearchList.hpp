#pragma once

#include <rack.hpp>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tessera {

/// One entry of a searchable list: its group heading, name, a few words on what it does, and other words people
/// search for. `pick` gets the chosen scope (0 when the list has none).
struct SearchItem {
    std::string group;
    std::string name;
    std::string description;
    std::string keywords;
    std::function<void(int scope)> pick;
    const char* icon = nullptr;    // a line icon before the name, instead of the name's first two letters
    std::optional<NVGcolor> color; // or a colour square there (a clip, a track)
    std::string right;             // at the right edge: the entry's shortcut
};

struct SearchListOptions {
    std::string placeholder = "Search…";
    std::string footer;              // e.g. "adds after Arpeggiator"
    std::vector<std::string> scopes; // optional chips above the list ("Song", "Track 1", "Arpeggiator")
    int scope = 0;                   // the chip lit at first
    std::string pickVerb = "add";    // what Enter does, for the line at the bottom
    /// A wide list in the middle of the window with one line per entry, the best fits first (Find). Nothing typed
    /// yet, each group shows only its first few.
    bool palette = false;
};

/// Opens a searchable list at the mouse (docs/DEVICES.md §1.1). Typing filters by name,
/// description and keywords; ↑ ↓ choose, Enter picks, Esc or a click outside closes.
void openSearchList(std::vector<SearchItem> items, SearchListOptions options);

} // namespace tessera
