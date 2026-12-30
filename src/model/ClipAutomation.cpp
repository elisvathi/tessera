#include "ClipAutomation.hpp"

#include "LaneModulators.hpp"

#include <algorithm>
#include <array>

namespace tessera {

namespace {

constexpr const char* kNameDivider = " · ";

/// Calls `visit` with each clip of the track once per place it is used, slots first.
template <typename Visit>
void forEachClip(const Song& song, const Track& track, Visit visit) {
    for (const ClipSlot& slot : track.slots)
        if (slot.clip)
            if (const Clip* c = song.findClip(*slot.clip))
                visit(*c);
    for (const ArrangerClip& a : track.arrangement)
        if (const Clip* c = song.findClip(a.clip))
            visit(*c);
}

/// Whether a clip can have its own lane for what `lane` moves: sends and the parts of a track are the track's alone.
bool clipCanMove(const AutomationEnvelope& lane) {
    return lane.drive != LaneDrive::Send && lane.drive != LaneDrive::Tempo && lane.part == 0;
}

} // namespace

std::vector<ClipControl> clipControls(const Song& song, TrackId trackId, ClipId clipId, bool sound) {
    std::vector<ClipControl> out;
    const Track* track = song.findTrack(trackId);
    if (!track)
        return out;
    auto add = [&](const AutomationEnvelope& lane) {
        if (!clipCanMove(lane))
            return;
        for (const ClipControl& c : out)
            if (sameTarget(c.like, lane))
                return;
        out.push_back({lane, AutomationId(), false});
    };
    AutomationEnvelope volume, pan;
    volume.name = "Volume";
    volume.drive = LaneDrive::Volume;
    pan.name = "Pan";
    pan.drive = LaneDrive::Pan;
    volume.rangeMax = pan.rangeMax = 1;
    // Volume and Pan always come last, so they never move when a lane is added.
    auto isMix = [&](const AutomationEnvelope& l) { return sameTarget(l, volume) || sameTarget(l, pan); };
    for (const AutomationEnvelope& l : track->automation)
        if (!isMix(l))
            add(l);
    forEachClip(song, *track, [&](const Clip& c) {
        for (const AutomationEnvelope& l : c.automation)
            if (!isMix(l))
                add(l);
    });
    if (sound) {
        add(volume);
        add(pan);
    }
    if (const Clip* clip = song.findClip(clipId)) {
        // A clip that isn't placed anywhere, or a fader lane on a track that lost its sound, still shows its lanes.
        for (const AutomationEnvelope& l : clip->automation)
            add(l);
        for (ClipControl& c : out)
            for (const AutomationEnvelope& l : clip->automation)
                if (!c.lane.valid() && sameTarget(c.like, l)) {
                    c.lane = l.id;
                    c.curved = !l.points.empty();
                }
    }
    return out;
}

AutomationEnvelope makeClipLane(AutomationId id, const AutomationEnvelope& like) {
    AutomationEnvelope lane;
    lane.id = id;
    lane.name = like.name;
    lane.outputIndex = like.outputIndex;
    lane.rangeMin = like.rangeMin;
    lane.rangeMax = like.rangeMax;
    lane.slewMs = like.slewMs;
    lane.paramTarget = like.paramTarget;
    lane.drive = like.drive;
    lane.midi = like.midi;
    return lane;
}

int freeClipOutput(const Song& song, TrackId trackId) {
    const Track* track = song.findTrack(trackId);
    if (!track)
        return -1;
    std::array<bool, kMaxAutomationLanes> used{};
    auto mark = [&](const std::vector<AutomationEnvelope>& lanes) {
        for (const AutomationEnvelope& l : lanes)
            if (drivesOutput(l) && l.outputIndex >= 0 && l.outputIndex < kMaxAutomationLanes)
                used[size_t(l.outputIndex)] = true;
    };
    mark(track->automation);
    forEachClip(song, *track, [&](const Clip& c) { mark(c.automation); });
    for (const NoteCurveDef& c : track->noteCurves)
        if (c.outputIndex >= 0 && c.outputIndex < kMaxAutomationLanes)
            used[size_t(c.outputIndex)] = true;
    int modulated = -1;
    for (int o = 0; o < kMaxAutomationLanes; o++) {
        if (used[size_t(o)])
            continue;
        if (!channelModulated(song, trackId, o))
            return o;
        if (modulated < 0)
            modulated = o;
    }
    return modulated;
}

const AutomationEnvelope* laneTurning(const Track& track, const ParamTarget& target) {
    for (const AutomationEnvelope& l : track.automation)
        for (const ParamTarget& t : l.targets)
            if (t.moduleId == target.moduleId && t.paramId == target.paramId)
                return &l;
    return nullptr;
}

std::string shortLaneName(const std::string& name) {
    size_t at = name.rfind(kNameDivider);
    std::string tail = at == std::string::npos ? name : name.substr(at + std::string(kNameDivider).size());
    return tail.empty() ? name : tail;
}

} // namespace tessera
