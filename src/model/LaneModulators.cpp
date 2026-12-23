#include "LaneModulators.hpp"

#include "AutomationEdits.hpp"
#include "DeviceCommands.hpp"
#include "DeviceLookup.hpp"
#include "NoteCurves.hpp"
#include "Render.hpp"

#include <algorithm>

namespace tessera {

namespace {

/// Whether a route adds onto AUTO channel `channel` of `track`.
bool onChannel(const Modulation& r, TrackId track, int channel) {
    return r.kind == Modulation::Kind::AutoChannel && r.track == track && r.channel == channel;
}

/// Applies `command` to `work` and adds it to `all`, so each later step is built on the song as it will be.
void step(Song& work, CompoundCommand& all, CommandPtr command) {
    if (!command)
        return;
    command->apply(work);
    all.add(std::move(command));
}

/// Stops modulator `id` adding onto AUTO channel `channel` of `track`; it is deleted when that was all it moved.
void takeOff(Song& work, CompoundCommand& all, ModulatorId id, TrackId track, int channel) {
    const Modulator* m = findModulator(work, id);
    if (!m)
        return;
    if (std::all_of(m->routes.begin(), m->routes.end(),
                    [&](const Modulation& r) { return onChannel(r, track, channel); })) {
        step(work, all, removeModulator(work, id));
        return;
    }
    for (int i = int(m->routes.size()) - 1; i >= 0; i--)
        if (onChannel(findModulator(work, id)->routes[size_t(i)], track, channel))
            step(work, all, removeRoute(work, id, i));
}

/// Whether a lane of `track` other than `except` plays on AUTO channel `channel`.
bool otherLaneOn(const Song& song, TrackId track, AutomationId except, int channel) {
    const Track* t = song.findTrack(track);
    return t && std::any_of(t->automation.begin(), t->automation.end(), [&](const AutomationEnvelope& l) {
               return l.id != except && drivesOutput(l) && l.outputIndex == channel;
           });
}

} // namespace

std::vector<ModulatorId> laneModulators(const Song& song, TrackId track, int channel) {
    std::vector<ModulatorId> out;
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        for (const Modulation& r : m.routes)
            if (onChannel(r, track, channel)) {
                out.push_back(m.id);
                return;
            }
    });
    return out;
}

bool channelModulated(const Song& song, TrackId track, int channel) {
    bool found = false;
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        found = found || std::any_of(m.routes.begin(), m.routes.end(),
                                     [&](const Modulation& r) { return onChannel(r, track, channel); });
    });
    return found;
}

ModulatorId laneSoleMover(const Song& song, LaneOwner owner, AutomationId laneId) {
    const AutomationEnvelope* lane = findLane(song, owner, laneId);
    if (!lane || !owner.track.valid() || !drivesOutput(*lane) || lane->points.size() > 1)
        return ModulatorId();
    std::vector<ModulatorId> movers = laneModulators(song, owner.track, lane->outputIndex);
    if (movers.empty())
        return ModulatorId();
    if (lane->points.empty())
        return movers.front();
    for (ModulatorId id : movers)
        if (const Modulator* m = findModulator(song, id); m && m->type == ModulatorType::Curve)
            return id;
    return ModulatorId();
}

int freeLaneOutput(const Song& song, TrackId track) {
    const Track* t = song.findTrack(track);
    if (!t)
        return -1;
    int first = -1;
    for (int o = 0; o < kMaxAutomationLanes; o++) {
        if (autoChannelTaken(*t, o))
            continue;
        if (!channelModulated(song, track, o))
            return o;
        if (first < 0)
            first = o;
    }
    return first;
}

CommandPtr deleteLane(const Song& song, LaneOwner owner, AutomationId laneId) {
    const AutomationEnvelope* lane = findLane(song, owner, laneId);
    if (!lane)
        return nullptr;
    std::string name = "Delete " + lane->name;
    int channel = lane->outputIndex;
    bool carries = owner.track.valid() && drivesOutput(*lane) && !otherLaneOn(song, owner.track, laneId, channel);
    std::vector<ModulatorId> modulators;
    if (carries)
        modulators = laneModulators(song, owner.track, channel);
    if (modulators.empty())
        return removeLane(song, owner, laneId);
    auto all = std::make_unique<CompoundCommand>(name);
    Song work = song;
    step(work, *all, removeLane(work, owner, laneId));
    for (ModulatorId id : modulators)
        takeOff(work, *all, id, owner.track, channel);
    return all;
}

CommandPtr setLaneOutput(const Song& song, LaneOwner owner, AutomationId laneId, int output) {
    const AutomationEnvelope* lane = findLane(song, owner, laneId);
    if (!lane || output < 0 || output >= kMaxAutomationLanes || lane->outputIndex == output)
        return nullptr;
    if (const Track* t = owner.track.valid() ? song.findTrack(owner.track) : nullptr; t && noteCurveOn(*t, output))
        return nullptr; // that channel sends a note curve
    int from = lane->outputIndex;
    AutomationEnvelope moved = *lane;
    moved.outputIndex = output;
    bool carries = owner.track.valid() && drivesOutput(*lane) && !otherLaneOn(song, owner.track, laneId, from);
    std::vector<ModulatorId> modulators;
    if (carries)
        modulators = laneModulators(song, owner.track, from);
    if (modulators.empty())
        return replaceLane(song, owner, moved, "Set lane output");
    auto all = std::make_unique<CompoundCommand>("Set lane output");
    Song work = song;
    step(work, *all, replaceLane(work, owner, moved, "Set lane output"));
    for (ModulatorId id : modulators) {
        const Modulator* m = findModulator(work, id);
        if (!m)
            continue;
        bool there = std::any_of(m->routes.begin(), m->routes.end(),
                                 [&](const Modulation& r) { return onChannel(r, owner.track, output); });
        // Each old route moves with its amount; one already on the new channel makes the old one go.
        for (int i = int(m->routes.size()) - 1; i >= 0; i--) {
            Modulation route = findModulator(work, id)->routes[size_t(i)];
            if (!onChannel(route, owner.track, from))
                continue;
            step(work, *all, removeRoute(work, id, i));
            route.channel = int8_t(output);
            if (!there)
                step(work, *all, addRoute(work, id, route));
            there = true;
        }
    }
    return all;
}

Tick convertEnd(const Song& song) {
    Tick bar = ticksPerBar(song.timeSig);
    return std::max({render::rangeOf(song, render::Options()).second, song.loopEnd, 16 * bar});
}

CommandPtr convertToPoints(const Song& song, TrackId track, AutomationId laneId, Tick to) {
    const AutomationEnvelope* lane = findLane(song, LaneOwner::ofTrack(track), laneId);
    if (!lane || !drivesOutput(*lane) || to <= 0)
        return nullptr;
    int output = lane->outputIndex;
    std::vector<ModulatorId> converted;
    for (ModulatorId id : laneModulators(song, track, output))
        if (const Modulator* m = findModulator(song, id); m && render::followsSong(*m))
            converted.push_back(id);
    if (converted.empty())
        return nullptr;

    // Only this lane and the modulators go into the points: clip lanes on the channel keep playing on top of it.
    Song alone = song;
    for (auto& [id, clip] : alone.clips)
        clip.automation.erase(std::remove_if(clip.automation.begin(), clip.automation.end(),
                                             [output](const AutomationEnvelope& l) {
                                                 return drivesOutput(l) && l.outputIndex == output;
                                             }),
                              clip.automation.end());
    forEachModulator(alone, [&](Modulator& m, const ModulatorPlace&) {
        if (std::find(converted.begin(), converted.end(), m.id) == converted.end())
            m.routes.erase(std::remove_if(m.routes.begin(), m.routes.end(),
                                          [&](const Modulation& r) { return onChannel(r, track, output); }),
                           m.routes.end());
    });
    render::Options options;
    std::vector<std::pair<Tick, float>> samples = render::laneSamples(alone, track, output, options, 0, to);
    if (samples.empty())
        return nullptr;

    AutomationEnvelope next = *lane;
    next.points.clear();
    for (const auto& [tick, value] : samples) {
        // Samples come only where the value changes, so a flat stretch needs its end marked or it would slope.
        if (!next.points.empty() && tick - next.points.back().t > options.ccStep) {
            AutoPoint held = next.points.back();
            held.t = tick - options.ccStep;
            next.points.push_back(held);
        }
        AutoPoint p;
        p.t = tick;
        p.value = value;
        next.points.push_back(p);
    }
    next.points = autoEdits::fitCurves(next.points, 0.01f);

    auto all = std::make_unique<CompoundCommand>("Convert to points");
    Song work = song;
    step(work, *all, replaceLane(work, LaneOwner::ofTrack(track), next, "Convert to points"));
    for (ModulatorId id : converted)
        takeOff(work, *all, id, track, output);
    if (all->empty())
        return nullptr;
    return all;
}

} // namespace tessera
