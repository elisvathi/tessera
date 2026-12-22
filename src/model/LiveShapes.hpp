#pragma once

#include "AutomationEdits.hpp"
#include "Commands.hpp"
#include "CurveEdits.hpp"
#include "ExpressionEdits.hpp"
#include "NoteEdits.hpp"

#include <optional>

namespace tessera {

/// A shape placed on a lane, its handles still live (docs/design/CURVES.md step 3). It is not in the song until
/// Keep, a click elsewhere or another tool turns it into points, as one undo step; Esc or ✕ drops it. The engine
/// already plays it (TesseraModule::publishSnapshot).
struct LiveCurveShape {
    LaneOwner owner;
    AutomationId lane;
    curveEdits::LiveShape shape;
    std::optional<expr::Curve> noteCurve; // set: the shape goes on this curve of the clip's notes, not on a lane
    edits::IdSet notes;                   // with noteCurve: the notes it reaches (none: every note under it)
    ModulatorId modulator;                // set: the shape goes on this Curve modulator's drawing
    TrackId track;                        // with noteCurve: the track whose range says where the curve rests

    bool operator==(const LiveCurveShape& o) const {
        return owner == o.owner && lane == o.lane && shape == o.shape && noteCurve == o.noteCurve && notes == o.notes &&
               modulator == o.modulator && track == o.track;
    }
};

/// The lane the clip automation view edits while the song has none for it: the first edit adds it. `lane` keeps its ID,
/// so undoing that edit goes on editing the same curve. Session only.
struct PendingLane {
    LaneOwner owner;
    AutomationEnvelope lane;
    float now = 0; // where what it moves is now, 0..1: an empty lane rests there, not at 0 V

    bool is(LaneOwner o, AutomationId id) const { return owner == o && lane.id == id; }
};

/// The edit that puts a live shape into the song as points: what Keep performs, and what the engine plays until then.
/// `pending`: a lane not in the song yet, or null. Null when the shape changes nothing or its curve is gone.
CommandPtr bakeLiveShape(const Song& song, const LiveCurveShape& live, const PendingLane* pending);

} // namespace tessera
