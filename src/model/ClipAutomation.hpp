#pragma once

#include "AutomationEdits.hpp"
#include "Song.hpp"

#include <string>
#include <vector>

/// What a clip's automation view lists (docs/DECISIONS.md §221): everything the clip's track can already move, whether
/// or not this clip moves it.
namespace tessera {

/// One thing a clip can move, in the row above its automation.
struct ClipControl {
    /// What it plays: a lane of the track, else of one of its clips, else made here (Volume, Pan). Its ID and points
    /// are not the clip's.
    AutomationEnvelope like;
    /// The clip's own lane for it, or an invalid ID while the clip has none.
    AutomationId lane;
    /// The clip has a curve for it: a lane with points.
    bool curved = false;
};

/// Everything `track` can move, in the same order for every clip: the track's lanes, what only its clips move, then
/// Volume and Pan when the track makes sound (`sound`). Never two that play the same thing.
std::vector<ClipControl> clipControls(const Song& song, TrackId track, ClipId clip, bool sound);

/// An empty lane for a clip that moves what `like` moves: its name, output, range and slew, none of its points,
/// mapped knobs or settings that belong to a track's lane.
AutomationEnvelope makeClipLane(AutomationId id, const AutomationEnvelope& like);

/// The first AUTO channel neither the track's lanes and note curves nor any of its clips use; -1 when all 8 are taken.
int freeClipOutput(const Song& song, TrackId track);

/// The track's lane that turns `target`, or nullptr.
const AutomationEnvelope* laneTurning(const Track& track, const ParamTarget& target);

/// A chip's short name for a lane: a mapped knob's own name without its module's ("Filter · Cutoff" is "Cutoff").
std::string shortLaneName(const std::string& name);

} // namespace tessera
