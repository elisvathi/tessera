#include "NoteCurves.hpp"

#include "Automation.hpp"
#include "LaneModulators.hpp"
#include "Recording.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace tessera {

namespace {

/// Applies `command` to `work` and adds it to `all`, so each later step is built on the song as it will be.
void step(Song& work, CompoundCommand& all, CommandPtr command) {
    if (!command)
        return;
    command->apply(work);
    all.add(std::move(command));
}

/// Whether another track than `track` plays `clip` and has a note curve in `slot`, so the clip's points there are
/// that track's too.
bool sharedSlot(const Song& song, TrackId track, const Clip& clip, int slot) {
    for (const Track& t : song.tracks) {
        if (t.id == track || !findNoteCurve(t, slot))
            continue;
        std::vector<const Clip*> clips = clipsOf(song, t);
        if (std::find(clips.begin(), clips.end(), &clip) != clips.end())
            return true;
    }
    return false;
}

/// Clears the points of note curve slot `slot` from every note of the track's clips, one step per clip changed.
void clearSlot(Song& work, CompoundCommand& all, TrackId track, int slot, const std::string& name) {
    const Track* t = work.findTrack(track);
    if (!t)
        return;
    std::vector<ClipId> ids;
    for (const Clip* c : clipsOf(work, *t))
        ids.push_back(c->id);
    for (ClipId id : ids) {
        const Clip* clip = work.findClip(id);
        if (!clip || sharedSlot(work, track, *clip, slot))
            continue;
        std::vector<Note> after = clip->notes;
        for (Note& n : after)
            if (size_t(slot) < n.curves.size())
                n.curves[size_t(slot)].clear();
        step(work, all, replaceNotes(name, id, clip->notes, after));
    }
}

/// Moves the points of note curve slot `slot` in the track's clips to where they send the same volts in a new range.
void keepSlotVolts(Song& work, CompoundCommand& all, TrackId track, const NoteCurveDef& was, float bottom, float top,
                   const std::string& name) {
    const Track* t = work.findTrack(track);
    if (!t)
        return;
    std::vector<ClipId> ids;
    for (const Clip* c : clipsOf(work, *t))
        ids.push_back(c->id);
    for (ClipId id : ids) {
        const Clip* clip = work.findClip(id);
        if (!clip || sharedSlot(work, track, *clip, was.slot))
            continue;
        std::vector<Note> after = clip->notes;
        for (Note& n : after)
            if (was.slot < n.curves.size())
                for (ExprPoint& p : n.curves[was.slot])
                    p.value = sameVolts(p.value, was.rangeMin, was.rangeMax, bottom, top);
        step(work, all, replaceNotes(name, id, clip->notes, after));
    }
}

} // namespace

const NoteCurveDef* findNoteCurve(const Track& track, int slot) {
    for (const NoteCurveDef& c : track.noteCurves)
        if (c.slot == slot)
            return &c;
    return nullptr;
}

std::vector<std::string> noteCurveNames(const Track* track) {
    std::vector<std::string> names(kMaxNoteCurves);
    if (track)
        for (const NoteCurveDef& c : track->noteCurves)
            if (c.slot < kMaxNoteCurves)
                names[c.slot] = c.name;
    return names;
}

void matchNoteCurves(Note& note, const std::vector<std::string>& from, const Track* to) {
    if (!note.hasCurves())
        return;
    std::vector<std::vector<ExprPoint>> moved;
    for (int slot = 0; slot < int(note.curves.size()); slot++) {
        if (note.curves[size_t(slot)].empty() || slot >= int(from.size()) || from[size_t(slot)].empty() || !to)
            continue;
        const std::string& name = from[size_t(slot)];
        // The same slot first, so a paste into the track it came from keeps every curve even when two share a name.
        int target = -1;
        if (const NoteCurveDef* same = findNoteCurve(*to, slot); same && same->name == name)
            target = slot;
        for (size_t i = 0; target < 0 && i < to->noteCurves.size(); i++)
            if (to->noteCurves[i].name == name)
                target = to->noteCurves[i].slot;
        if (target < 0)
            continue;
        if (int(moved.size()) <= target)
            moved.resize(size_t(target) + 1);
        if (moved[size_t(target)].empty())
            moved[size_t(target)] = note.curves[size_t(slot)];
    }
    note.curves = std::move(moved);
}

const NoteCurveDef* noteCurveOn(const Track& track, int channel) {
    for (const NoteCurveDef& c : track.noteCurves)
        if (c.outputIndex == channel)
            return &c;
    return nullptr;
}

float curveRest(const Track* track, expr::Curve c) {
    if (int slot = expr::slotOf(c); slot >= 0)
        if (const NoteCurveDef* curve = track ? findNoteCurve(*track, slot) : nullptr)
            return restInRange(curve->rangeMin, curve->rangeMax);
    return expr::info(c).rest;
}

std::string curveValueText(const Track* track, expr::Curve c, float value) {
    char text[64];
    const NoteCurveDef* curve = track && expr::slotOf(c) >= 0 ? findNoteCurve(*track, expr::slotOf(c)) : nullptr;
    if (curve) {
        float volts = curve->rangeMin + value * (curve->rangeMax - curve->rangeMin);
        snprintf(text, sizeof(text), "%s %.2f V", curve->name.c_str(), double(std::fabs(volts) < 0.005f ? 0.f : volts));
    } else {
        snprintf(text, sizeof(text), "%s %d%%", curveName(track, c).c_str(), int(std::lround(value * 100)));
    }
    return text;
}

std::string curveName(const Track* track, expr::Curve c, bool inSentence) {
    if (int slot = expr::slotOf(c); slot >= 0) {
        const NoteCurveDef* curve = track ? findNoteCurve(*track, slot) : nullptr;
        return curve ? curve->name : std::string(inSentence ? "curve " : "Curve ") + std::to_string(slot + 1);
    }
    std::string name = expr::info(c).name;
    if (inSentence)
        for (char& ch : name)
            ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return name;
}

std::string fieldName(const Track* track, fields::Field f, bool inSentence) {
    if (int slot = fields::curveSlot(f); slot >= 0)
        return curveName(track, expr::noteCurve(slot), inSentence);
    return inSentence ? fields::lowerName(f) : std::string(fields::info(f).name);
}

bool autoChannelTaken(const Track& track, int channel) {
    return noteCurveOn(track, channel) ||
           std::any_of(track.automation.begin(), track.automation.end(),
                       [channel](const AutomationEnvelope& l) { return drivesOutput(l) && l.outputIndex == channel; });
}

CommandPtr addNoteCurve(const Song& song, TrackId track, int* added) {
    const Track* t = song.findTrack(track);
    if (!t || int(t->noteCurves.size()) >= kMaxNoteCurves)
        return nullptr;
    int channel = freeLaneOutput(song, track);
    if (channel < 0)
        return nullptr;
    int slot = 0;
    while (findNoteCurve(*t, slot))
        slot++;
    NoteCurveDef curve;
    curve.slot = uint8_t(slot);
    curve.name = "Curve " + std::to_string(slot + 1);
    curve.outputIndex = channel;
    std::vector<NoteCurveDef> curves = t->noteCurves;
    curves.push_back(curve);

    std::string name = "Add " + curve.name;
    auto all = std::make_unique<CompoundCommand>(name);
    Song work = song;
    clearSlot(work, *all, track, slot, name);
    step(work, *all, setTrackField(work, track, &Track::noteCurves, curves, name));
    if (added)
        *added = slot;
    return all;
}

CommandPtr renameNoteCurve(const Song& song, TrackId track, int slot, const std::string& name) {
    const Track* t = song.findTrack(track);
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve || name.empty() || curve->name == name)
        return nullptr;
    std::vector<NoteCurveDef> curves = t->noteCurves;
    for (NoteCurveDef& c : curves)
        if (c.slot == slot)
            c.name = name;
    return setTrackField(song, track, &Track::noteCurves, curves, "Rename " + curve->name);
}

CommandPtr setNoteCurveOutput(const Song& song, TrackId track, int slot, int channel) {
    const Track* t = song.findTrack(track);
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve || channel < 0 || channel >= kMaxAutomationLanes || curve->outputIndex == channel ||
        autoChannelTaken(*t, channel))
        return nullptr;
    std::vector<NoteCurveDef> curves = t->noteCurves;
    for (NoteCurveDef& c : curves)
        if (c.slot == slot)
            c.outputIndex = channel;
    return setTrackField(song, track, &Track::noteCurves, curves, "Set " + curve->name + " output");
}

CommandPtr setNoteCurveRange(const Song& song, TrackId track, int slot, float bottom, float top) {
    const Track* t = song.findTrack(track);
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve || !(bottom < top) || (curve->rangeMin == bottom && curve->rangeMax == top))
        return nullptr;
    std::vector<NoteCurveDef> curves = t->noteCurves;
    for (NoteCurveDef& c : curves)
        if (c.slot == slot) {
            c.rangeMin = bottom;
            c.rangeMax = top;
        }
    std::string name = "Set " + curve->name + " range";
    NoteCurveDef was = *curve;
    auto all = std::make_unique<CompoundCommand>(name);
    Song work = song;
    step(work, *all, setTrackField(work, track, &Track::noteCurves, curves, name));
    keepSlotVolts(work, *all, track, was, bottom, top, name);
    return all;
}

CommandPtr deleteNoteCurve(const Song& song, TrackId track, int slot) {
    const Track* t = song.findTrack(track);
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve)
        return nullptr;
    std::string name = "Delete " + curve->name;
    std::vector<NoteCurveDef> curves = t->noteCurves;
    curves.erase(std::remove_if(curves.begin(), curves.end(), [slot](const NoteCurveDef& c) { return c.slot == slot; }),
                 curves.end());
    auto all = std::make_unique<CompoundCommand>(name);
    Song work = song;
    step(work, *all, setTrackField(work, track, &Track::noteCurves, curves, name));
    clearSlot(work, *all, track, slot, name);
    return all;
}

} // namespace tessera
