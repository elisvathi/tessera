#include "ClipAutomationActions.hpp"

#include "../../module/TesseraModule.hpp"
#include "../views/AutomationEditor.hpp"
#include "NoteCurveActions.hpp"

#include <algorithm>

namespace tessera::clipAutomation {

namespace {

/// The slot of `track` that holds `clip`, or -1.
int slotOf(const Track& track, ClipId clip) {
    for (size_t i = 0; i < track.slots.size(); i++)
        if (track.slots[i].clip && *track.slots[i].clip == clip)
            return int(i);
    return -1;
}

/// Where a knob on another module is within the target's own range, or nothing when its module is gone.
std::optional<float> knobNow(const ParamTarget& t) {
    rack::engine::Module* m = APP->engine->getModule(t.moduleId);
    if (!m || t.paramId < 0 || t.paramId >= int(m->paramQuantities.size()) || t.max == t.min)
        return std::nullopt;
    float scaled = m->paramQuantities[size_t(t.paramId)]->getScaledValue();
    return std::clamp((scaled - t.min) / (t.max - t.min), 0.f, 1.f);
}

} // namespace

std::vector<ClipControl> controls(EditorContext& ctx, TrackId track, ClipId clip) {
    TesseraModule* m = ctx.module();
    return m ? clipControls(m->song(), track, clip, m->soundIndex(track) >= 0) : std::vector<ClipControl>();
}

void show(EditorContext& ctx) {
    ctx.state().lowerLane = kClipAutomationLane;
    ctx.state().clipLaneFocus = true;
    noteCurveActions::leave(ctx);
}

void showControl(EditorContext& ctx, const ClipControl& control) {
    AutomationEditor::keepShape(ctx);
    ctx.state().showClipControl(control.like);
    show(ctx);
}

float valueNow(EditorContext& ctx, TrackId trackId, const AutomationEnvelope& like) {
    TesseraModule* m = ctx.module();
    const Track* track = m ? m->song().findTrack(trackId) : nullptr;
    if (!track)
        return restValue(like);
    if (like.paramTarget.valid())
        return std::clamp(m->liveKnob(like.paramTarget), 0.f, 1.f);
    if (like.drive == LaneDrive::Volume)
        return faderPosOfDb(track->channel.volumeDb);
    if (like.drive == LaneDrive::Pan)
        return (track->channel.pan + 1) / 2;
    if (drivesOutput(like))
        for (const AutomationEnvelope& l : track->automation)
            if (drivesOutput(l) && l.outputIndex == like.outputIndex && !l.targets.empty())
                if (std::optional<float> now = knobNow(l.targets.front()))
                    return *now;
    return restValue(like);
}

AutomationId prepareLane(EditorContext& ctx, TrackId track, ClipId clip) {
    TesseraModule* m = ctx.module();
    EditorState& state = ctx.state();
    std::vector<ClipControl> all = controls(ctx, track, clip);
    if (!m || all.empty() || !m->song().findClip(clip)) {
        state.pendingLane.reset();
        return AutomationId();
    }
    const ClipControl* picked = &all.front();
    if (state.clipControl)
        for (const ClipControl& c : all)
            if (sameTarget(c.like, *state.clipControl))
                picked = &c;
    LaneOwner owner = LaneOwner::ofClip(clip);
    std::optional<PendingLane>& pending = state.pendingLane;
    bool same = pending && pending->owner == owner && sameTarget(pending->lane, picked->like);
    // The same ID as before while it is the same clip and control: undoing its first curve keeps the selection.
    AutomationId id = picked->lane.valid() ? picked->lane : same ? pending->lane.id : m->newId<AutomationId>();
    if (!same || pending->lane.id != id)
        pending = PendingLane{owner, makeClipLane(id, picked->like), 0};
    pending->now = valueNow(ctx, track, picked->like);
    return id;
}

std::string recordProblem(EditorContext& ctx, TrackId trackId, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Track* track = m ? m->song().findTrack(trackId) : nullptr;
    if (!track)
        return "No track";
    return slotOf(*track, clip) < 0 ? "Only clips in the clips panel can record automation" : "";
}

void toggleRecord(EditorContext& ctx, TrackId trackId, ClipId clip) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    if (m->recording() || m->countingIn()) {
        m->toggleRecord();
        return;
    }
    const Track* track = m->song().findTrack(trackId);
    int slot = track ? slotOf(*track, clip) : -1;
    if (slot < 0)
        return;
    auto prepare = std::make_unique<CompoundCommand>("Record clip automation");
    if (!track->armed)
        prepare->add(setTrackField(m->song(), trackId, &Track::armed, true, "Arm"));
    // The fader, the pan and a device knob are read through the clip's own lane, so it has to be there first.
    const std::optional<PendingLane>& pending = ctx.state().pendingLane;
    if (pending && pending->owner == LaneOwner::ofClip(clip) &&
        !findLane(m->song(), pending->owner, pending->lane.id) && !drivesOutput(pending->lane))
        if (CommandPtr add = addLane(m->song(), pending->owner, pending->lane))
            prepare->add(std::move(add));
    if (!prepare->empty())
        m->perform(std::move(prepare));
    if (m->launcherStatus(trackId).playing != slot)
        m->launchSlot(trackId, slot);
    m->toggleRecord();
}

} // namespace tessera::clipAutomation
