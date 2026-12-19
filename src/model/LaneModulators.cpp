#include "LaneModulators.hpp"

#include "AutomationEdits.hpp"
#include "DeviceCommands.hpp"
#include "DeviceLookup.hpp"
#include "Render.hpp"

#include <algorithm>

namespace tessera {

std::vector<ModulatorId> laneModulators(const Song& song, TrackId track, int channel) {
    std::vector<ModulatorId> out;
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        for (const Modulation& r : m.routes)
            if (r.kind == Modulation::Kind::AutoChannel && r.track == track && r.channel == channel) {
                out.push_back(m.id);
                return;
            }
    });
    return out;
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
                                          [&](const Modulation& r) {
                                              return r.kind == Modulation::Kind::AutoChannel && r.track == track &&
                                                     r.channel == output;
                                          }),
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
    next.points = autoEdits::thin(next.points, 0.01f);

    auto all = std::make_unique<CompoundCommand>("Convert to points");
    Song work = song;
    auto step = [&](CommandPtr command) {
        if (!command)
            return;
        command->apply(work);
        all->add(std::move(command));
    };
    step(replaceLane(work, LaneOwner::ofTrack(track), next, "Convert to points"));
    for (ModulatorId id : converted) {
        const Modulator* m = findModulator(work, id);
        if (!m)
            continue;
        bool movesMore = std::any_of(m->routes.begin(), m->routes.end(), [&](const Modulation& r) {
            return !(r.kind == Modulation::Kind::AutoChannel && r.track == track && r.channel == output);
        });
        if (!movesMore) {
            step(removeModulator(work, id));
            continue;
        }
        for (int i = int(m->routes.size()) - 1; i >= 0; i--) {
            const Modulation& r = findModulator(work, id)->routes[size_t(i)];
            if (r.kind == Modulation::Kind::AutoChannel && r.track == track && r.channel == output)
                step(removeRoute(work, id, i));
        }
    }
    if (all->empty())
        return nullptr;
    return all;
}

} // namespace tessera
