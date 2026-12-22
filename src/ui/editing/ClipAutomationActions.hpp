#pragma once

#include "../../model/ClipAutomation.hpp"
#include "../EditorContext.hpp"

/// What the clip automation view does (docs/DECISIONS.md §221).
namespace tessera::clipAutomation {

/// Shows the clip's automation in the lower lane with the curve toolbox, on what was shown last (or the first thing
/// the track can move).
void show(EditorContext& ctx);
/// Shows one thing the track can move, ready to draw.
void showControl(EditorContext& ctx, const ClipControl& control);
/// Everything the clips of `track` can move.
std::vector<ClipControl> controls(EditorContext& ctx, TrackId track, ClipId clip);
/// Where a control is now, 0..1 of its lane: the mapped knob, the device knob, the fader or the pan. A plain AUTO
/// channel has no knob to read, so it is where the lane rests.
float valueNow(EditorContext& ctx, TrackId track, const AutomationEnvelope& like);
/// Keeps EditorState::pendingLane on the lane the view edits: the clip's own, or one that is added when something is
/// drawn. Returns its ID; invalid when the track can move nothing.
AutomationId prepareLane(EditorContext& ctx, TrackId track, ClipId clip);
/// The Record icon: arms the track, launches the clip if it isn't playing and starts recording; while recording, stops.
void toggleRecord(EditorContext& ctx, TrackId track, ClipId clip);
/// Why the Record icon can't run ("Only clips in the clips panel can record automation"), or empty.
std::string recordProblem(EditorContext& ctx, TrackId track, ClipId clip);

} // namespace tessera::clipAutomation
