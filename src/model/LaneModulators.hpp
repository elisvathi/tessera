#pragma once

#include "AutomationEdits.hpp"
#include "Commands.hpp"
#include "Song.hpp"
#include "TrackCommands.hpp"

#include <vector>

/// Automation lanes and the modulators sent to their AUTO channel (docs/DECISIONS.md §211): a lane's channel is what
/// leaves Tessera, its points and its modulators add up on it.
namespace tessera {

/// The modulators that add onto AUTO channel `channel` of `track`, from any level, in the order the strip shows them.
std::vector<ModulatorId> laneModulators(const Song& song, TrackId track, int channel);

/// Whether any modulator adds onto AUTO channel `channel` of `track`.
bool channelModulated(const Song& song, TrackId track, int channel);

/// The modulator that plays a track lane by itself: the lane has nothing drawn of its own (a Curve's lane may have the
/// one point it rests on). Invalid for a lane with a drawing, and for one no modulator moves.
ModulatorId laneSoleMover(const Song& song, LaneOwner owner, AutomationId lane);

/// The AUTO channel a new lane or note curve of `track` takes: the first with no lane, note curve or modulator sent to
/// it, else the first with no lane or note curve (a modulator sent there before then shows on the new lane). -1 when
/// all 8 channels are taken.
int freeLaneOutput(const Song& song, TrackId track);

/// Deletes a lane, as one undo step. A track lane takes the modulators sent to its AUTO channel with it: one that
/// moves nothing else is deleted, one that does stops adding there. They stay when another lane of the track plays
/// on that channel.
CommandPtr deleteLane(const Song& song, LaneOwner owner, AutomationId lane);

/// Moves a lane to AUTO channel `output`, as one undo step. A track lane's modulators move with it, unless another
/// lane of the track stays on the old channel. Null when nothing changes, or a note curve of the track uses `output`.
CommandPtr setLaneOutput(const Song& song, LaneOwner owner, AutomationId lane, int output);

/// Where "Convert to points" stops when the song has nothing on its timeline: the song's end, its loop's end, or 16
/// bars, whichever is last.
Tick convertEnd(const Song& song);

/// Puts what the modulators sent to the lane's AUTO channel add into the lane's own points, over [0, to), and stops
/// them adding there, as one undo step. A modulator left with nothing to move is deleted. Modulators that don't
/// follow the song (render::followsSong) stay as they are. Null when none can be converted.
CommandPtr convertToPoints(const Song& song, TrackId track, AutomationId lane, Tick to);

} // namespace tessera
