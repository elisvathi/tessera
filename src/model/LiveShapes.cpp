#include "LiveShapes.hpp"

#include "DeviceCommands.hpp"
#include "DeviceLookup.hpp"
#include "NoteCurveEdits.hpp"
#include "NoteCurves.hpp"
#include "Ties.hpp"

namespace tessera {

namespace {

/// The shape on a clip's notes, each note taking the slice under it.
CommandPtr bakeOnNotes(const Song& song, const LiveCurveShape& live, const std::string& shape) {
    const Clip* clip = song.findClip(live.owner.clip);
    if (!clip)
        return nullptr;
    expr::Curve curve = *live.noteCurve;
    const Track* track = song.findTrack(live.track);
    float rest = noteCurves::restOf(curve, curveRest(track, curve));
    // A tie's glide is part of the pitch line the shape goes on.
    edits::NoteList before = curve == expr::Curve::Pitch ? ties::glidesAsCurves(clip->notes) : clip->notes;
    edits::NoteList after = noteCurves::bakeShape(before, live.notes, curve, rest, live.shape);
    std::string name = shape + " " + (curve == expr::Curve::Pitch ? "bend" : curveName(track, curve, true));
    return editNotes(song, name, clip->id, before, after);
}

/// The shape on a Curve modulator's drawing.
CommandPtr bakeOnModulator(const Song& song, const LiveCurveShape& live, const std::string& shape) {
    const Modulator* mod = findModulator(song, live.modulator);
    if (!mod)
        return nullptr;
    CurveDrawing d{mod->length, mod->points, mod->segmentStart, mod->segmentEnd};
    // A Curve rests in its middle: 0.5 leaves the setting as its knob is.
    d.points = curveEdits::bakeShape(mod->points, live.shape, 0.5f);
    return d.points == mod->points ? nullptr : setCurve(song, mod->id, d, shape + " curve");
}

/// The shape on a lane; a pending lane and its first curve are one undo step.
CommandPtr bakeOnLane(const Song& song, const LiveCurveShape& live, const PendingLane* pending,
                      const std::string& shape) {
    const AutomationEnvelope* lane = findLane(song, live.owner, live.lane);
    bool isPending = pending && pending->is(live.owner, live.lane);
    if (!lane && !isPending)
        return nullptr;
    AutomationEnvelope next = lane ? *lane : pending->lane;
    float rest = next.points.empty() && isPending ? pending->now : laneRest(song, next);
    curveEdits::Points points = curveEdits::bakeShape(next.points, live.shape, rest);
    if (points == next.points)
        return nullptr;
    next.points = std::move(points);
    std::string name = shape + " automation";
    if (lane)
        return replaceLane(song, live.owner, next, name);
    CommandPtr add = addLane(song, live.owner, next);
    if (!add)
        return nullptr;
    auto step = std::make_unique<CompoundCommand>(name);
    step->add(std::move(add));
    return step;
}

} // namespace

CommandPtr bakeLiveShape(const Song& song, const LiveCurveShape& live, const PendingLane* pending) {
    if (live.shape.depth == 0)
        return nullptr;
    std::string shape = curveEdits::shapeName(live.shape.kind);
    if (live.noteCurve)
        return bakeOnNotes(song, live, shape);
    if (live.modulator.valid())
        return bakeOnModulator(song, live, shape);
    return bakeOnLane(song, live, pending, shape);
}

} // namespace tessera
