#pragma once

#include "../EditorContext.hpp"

/// Pasting copied notes at the time they came from (docs/DECISIONS.md §256).
namespace tessera::pasteActions {

/// Puts the copied notes on `track` at their original time, making a clip where there is none, then selects them and
/// opens their clip. `clip` is the clip the piano roll shows there, if any; `slot` asks for that slot of the clips
/// panel (-1: the timeline, or the scene they came from). Says so when they can't be pasted.
void atOriginalTime(EditorContext& ctx, TrackId track, ClipId clip = ClipId(), int slot = -1);

/// Whether Paste in the song pane means notes: they were copied last, after any clips.
bool notesCopiedLast();

/// Paste in the song pane when notes were copied last: on the selected track, or in the picked slot when the clips
/// panel has the keys.
void onSelectedTrack(EditorContext& ctx);

} // namespace tessera::pasteActions
