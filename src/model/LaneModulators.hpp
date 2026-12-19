#pragma once

#include "Commands.hpp"
#include "Song.hpp"
#include "TrackCommands.hpp"

#include <vector>

/// Automation lanes and the modulators sent to their AUTO channel (docs/DECISIONS.md §211): a lane's channel is what
/// leaves Tessera, its points and its modulators add up on it.
namespace tessera {

/// The modulators that add onto AUTO channel `channel` of `track`, from any level, in the order the strip shows them.
std::vector<ModulatorId> laneModulators(const Song& song, TrackId track, int channel);

/// Where "Convert to points" stops when the song has nothing on its timeline: the song's end, its loop's end, or 16
/// bars, whichever is last.
Tick convertEnd(const Song& song);

/// Puts what the modulators sent to the lane's AUTO channel add into the lane's own points, over [0, to), and stops
/// them adding there, as one undo step. A modulator left with nothing to move is deleted. Modulators that don't
/// follow the song (render::followsSong) stay as they are. Null when none can be converted.
CommandPtr convertToPoints(const Song& song, TrackId track, AutomationId lane, Tick to);

} // namespace tessera
