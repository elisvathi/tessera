#pragma once

#include "../EditorContext.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/SearchList.hpp"

#include <functional>
#include <vector>

namespace tessera {
class PianoRollView;
}

/// Find (docs/DECISIONS.md §226): one search for everything in the song and everything the editor can do.
namespace tessera::find {

/// Everything there is to find now: the song's tracks and clips, the commands, the devices and modulators that can be
/// added, and the automation lanes. `run` runs a command of the shortcut table; `roll` gives the note transforms.
std::vector<SearchItem> items(EditorContext& ctx, std::function<void(Action)> run, PianoRollView* roll);
/// Opens the list in the middle of the window.
void open(EditorContext& ctx, std::function<void(Action)> run, PianoRollView* roll);

} // namespace tessera::find
