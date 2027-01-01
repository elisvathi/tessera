#include "Snapshot.hpp"

#include "../model/LaneModulators.hpp"
#include "../model/TempoMap.hpp"

#include "../model/Arrangement.hpp"
#include "../model/ArrangementEdits.hpp"
#include "../model/DeviceLookup.hpp"
#include "../model/Devices.hpp"
#include "../model/DrumKit.hpp"
#include "../model/Sends.hpp"
#include "../model/Swing.hpp"
#include "../model/Ties.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <functional>
#include <limits>
#include <map>

namespace tessera {

void BusSlots::sync(const Song& song) {
    for (TrackId& id : owner)
        if (id.valid() && !song.findTrack(id))
            id = TrackId();

    for (const Track& track : song.tracks) {
        if (slotOf(track.id) >= 0)
            continue;
        auto freeSlot = std::find(owner.begin(), owner.end(), TrackId());
        assert(freeSlot != owner.end() && "more tracks than kMaxTracks");
        if (freeSlot != owner.end())
            *freeSlot = track.id;
    }
}

int BusSlots::slotOf(TrackId id) const {
    for (size_t i = 0; i < owner.size(); i++)
        if (owner[i] == id)
            return int(i);
    return -1;
}

namespace {

/// Drum lanes keep their pitches: transposing a drum track would move notes onto other lanes.
int transposeOf(const Track& track) { return track.type == TrackType::Drum ? 0 : track.transpose; }

/// A note as the engine plays it, ending by `end`. A note a tie continues keeps its whole length, whatever the
/// gate length, and runs a hair past it (and past `end`, into the next pass) so its voice is still sounding when
/// the tied note takes it over.
NoteEvent noteEvent(const Note& note, const Track& track, Tick end, bool continued = false) {
    Tick length =
        continued ? note.length + ties::kTieOverlap : std::max<Tick>(1, Tick(note.length * track.gateLengthScale));
    NoteEvent e;
    e.start = note.start;
    e.end = std::min(note.start + length, continued ? end + ties::kTieOverlap : end);
    e.tied = note.tied;
    e.tieStep = note.tieStep;
    e.source = note.id.value;
    e.pitch = int8_t(std::clamp(note.pitch + transposeOf(track), 0, 127));
    e.velocity = note.velocity;
    e.releaseVelocity = note.releaseVelocity;
    e.channel = note.channel;
    return e;
}

/// Whether a lane with no points stays out of the way: a clip's lane, and a track lane that only maps a knob, leave
/// what they move alone until something is drawn (docs/DECISIONS.md §221). Other empty track lanes send their rest.
bool leavesAlone(const AutomationEnvelope& lane, bool ofClip) {
    return lane.points.empty() && (ofClip || !lane.targets.empty());
}

/// The lanes that play, ready for the engine. `modulated` says whether a modulator adds onto an AUTO channel: a
/// mapped lane without points still plays its rest then, for the modulator to move around.
std::vector<LanePlayback> flattenLanes(const std::vector<AutomationEnvelope>& lanes, bool ofClip,
                                       const std::function<bool(int)>& modulated = nullptr) {
    std::vector<LanePlayback> out;
    for (const AutomationEnvelope& l : lanes) {
        // Send lanes, and the levels and pans of a track's parts, play in the audio player beside what they move.
        if (l.mute || l.paramTarget.valid() || l.drive == LaneDrive::Send || l.part != 0)
            continue;
        if (leavesAlone(l, ofClip) && !(modulated && drivesOutput(l) && modulated(l.outputIndex)))
            continue;
        LanePlayback p;
        p.output = l.drive == LaneDrive::Pitch      ? kPitchLaneSlot
                   : l.drive == LaneDrive::Pressure ? kPressureLaneSlot
                   : l.drive == LaneDrive::Volume   ? kVolumeLaneSlot
                   : l.drive == LaneDrive::Pan      ? kPanLaneSlot
                                                    : std::clamp(l.outputIndex, 0, kMaxAutomationLanes - 1);
        p.rangeMin = l.rangeMin;
        p.rangeMax = l.rangeMax;
        p.rest = restValue(l);
        p.slewMs = l.slewMs;
        p.combine = l.combine;
        p.points = l.points;
        out.push_back(std::move(p));
    }
    return out;
}

bool hasExtras(const Note& n) {
    return !(n.ops == NoteOperators()) || n.microOffset != 0 || !n.pitchExpr.empty() || !n.timbreExpr.empty() ||
           !n.pressureExpr.empty() || n.hasCurves() || n.motion.valid() ||
           (n.tied && (n.glideBefore > 0 || n.glideAfter > 0));
}

/// The glide the tied note `b` starts inside `a`, which it continues; `joint` is where `b` starts, in ticks from
/// `a`'s start (the loop end for a tie round the loop).
NoteExtras::GlideOut glideOut(const Note& a, const Note& b, Tick joint) {
    NoteExtras::GlideOut g;
    if (b.pitch == a.pitch)
        return g;
    g.joint = double(joint);
    g.before = double(std::min<Tick>(std::max<Tick>(0, b.glideBefore), joint));
    g.after = double(std::min<Tick>(std::max<Tick>(0, b.glideAfter), b.length));
    g.semis = float(b.pitch - a.pitch);
    g.shape = b.glideShape;
    return g;
}

/// For each of `notes`, the glide a tied note after it starts inside it (none for most).
std::vector<NoteExtras::GlideOut> glidesOut(const std::vector<Note>& notes, const std::vector<int>& partners) {
    std::vector<NoteExtras::GlideOut> out(notes.size());
    for (size_t i = 0; i < notes.size(); i++) {
        int p = partners[i];
        if (p < 0)
            continue;
        const Note& a = notes[size_t(p)];
        const Note& b = notes[i];
        Tick joint = b.start > a.start ? b.start - a.start : a.length; // round the loop: at the loop end
        out[size_t(p)] = glideOut(a, b, joint);
    }
    return out;
}

/// Counts, for each event (sorted by start), the lower notes on its channel that start later but within
/// kTogether of it: a strummed chord's notes, which Reset allocation puts low to high.
void markStrums(std::vector<NoteEvent>& events) {
    constexpr Tick kTogether = kPpq / 8;
    for (size_t i = 0; i < events.size(); i++) {
        int n = 0;
        for (size_t j = i + 1; j < events.size() && events[j].start - events[i].start <= kTogether; j++)
            if (events[j].start > events[i].start && events[j].channel == events[i].channel &&
                events[j].pitch < events[i].pitch)
                n++;
        events[i].lowerLater = uint8_t(std::min(n, 255));
    }
}

/// Gives an event the extras of its note: an index into `extras`, and its start moved by the note's micro-timing
/// and early by the room timing spread needs. Inside a loop of [loopStart, loopStart + length) the moved start
/// wraps around (a note pushed before the loop start plays at the end of the previous pass).
/// The song's swing on one note (DESIGN.md §7), kept inside `limit` (a loop end).
void swingEvent(NoteEvent& e, float swing, Tick step, Tick limit) {
    if (swing <= 0)
        return;
    Tick start = Tick(std::llround(swung(double(e.start), swing, step)));
    Tick end = Tick(std::llround(swung(double(e.end), swing, step)));
    e.start = std::min(start, limit - 1);
    e.end = std::max(e.start + 1, std::min(end, limit));
}

void attachExtras(NoteEvent& e, const Note& note, std::vector<NoteExtras>& extras, const Clip& clip, Tick loopStart,
                  Tick length, bool looping, double stretch = 1, const NoteExtras::GlideOut& out = {}) {
    if ((!hasExtras(note) && !out.moves()) || extras.size() >= kNoExtras)
        return;
    double spread = operators::spreadTicks(note);
    Tick shift = Tick(std::llround(operators::microTicks(note) - spread));
    e.extras = uint16_t(extras.size());
    extras.push_back({note, clip.id.value, spread, stretch, clip.variation, out});
    if (shift == 0)
        return;
    Tick duration = e.end - e.start;
    e.start += shift;
    if (looping && length > 0) {
        Tick r = ((e.start - loopStart) % length + length) % length;
        e.start = loopStart + r;
        e.end = std::min(e.start + duration, loopStart + length);
    } else {
        e.start = std::max<Tick>(0, e.start);
        e.end = e.start + duration;
    }
    e.end = std::max(e.end, e.start + 1);
}

void sortEvents(std::vector<NoteEvent>& events) {
    std::stable_sort(events.begin(), events.end(),
                     [](const NoteEvent& a, const NoteEvent& b) { return a.start < b.start; });
}

/// The lanes that turn device settings, ready for the engine. `song` says where an empty lane rests; a clip's empty
/// lanes don't play, so a clip needs none.
std::vector<KnobLanePlayback> flattenKnobLanes(const Song* song, const std::vector<AutomationEnvelope>& lanes,
                                               bool ofClip) {
    std::vector<KnobLanePlayback> out;
    for (const AutomationEnvelope& l : lanes) {
        if (l.mute || !l.paramTarget.valid() || int(out.size()) >= kMaxKnobLanes || leavesAlone(l, ofClip))
            continue;
        KnobLanePlayback p;
        p.target = l.paramTarget;
        p.rest = song ? laneRest(*song, l) : restValue(l);
        p.combine = l.combine;
        p.points = l.points;
        out.push_back(std::move(p));
    }
    return out;
}

/// Whether any of the lanes plays into the voices instead of an AUTO channel.
bool playsIntoVoices(const std::vector<LanePlayback>& lanes) {
    return std::any_of(lanes.begin(), lanes.end(),
                       [](const LanePlayback& l) { return l.output >= kMaxAutomationLanes; });
}

/// Where live MIDI controls play while monitoring: the AUTO channel and range of the lanes that record them, on the
/// track or any of its clips.
void findLiveControls(const Song& song, const Track& track, TrackPlayback& tp) {
    auto scan = [&](const std::vector<AutomationEnvelope>& lanes) {
        for (const AutomationEnvelope& l : lanes) {
            if (l.midi.kind == MidiControl::Kind::Cc && drivesOutput(l) && tp.ccLive[l.midi.cc].output < 0)
                tp.ccLive[l.midi.cc] = {int8_t(std::clamp(l.outputIndex, 0, kMaxAutomationLanes - 1)), l.rangeMin,
                                        l.rangeMax};
            else if (l.midi.kind == MidiControl::Kind::PitchBend && l.drive == LaneDrive::Pitch)
                tp.bendLive = {int8_t(kPitchLaneSlot), l.rangeMin, l.rangeMax};
        }
    };
    std::array<bool, kMaxAutomationLanes> used{};
    auto visit = [&](const std::vector<AutomationEnvelope>& lanes) {
        scan(lanes);
        for (const AutomationEnvelope& l : lanes)
            if (drivesOutput(l))
                used[size_t(std::clamp(l.outputIndex, 0, kMaxAutomationLanes - 1))] = true;
    };
    visit(track.automation);
    for (const ClipSlot& slot : track.slots)
        if (slot.clip)
            if (const Clip* c = song.findClip(*slot.clip))
                visit(c->automation);
    for (const ArrangerClip& a : track.arrangement)
        if (const Clip* c = song.findClip(a.clip))
            visit(c->automation);
    for (int o = 0; o < kMaxAutomationLanes; o++)
        if (!used[size_t(o)])
            tp.freeAuto[size_t(tp.freeAutoCount++)] = int8_t(o);
}

int channelsOf(const std::vector<LanePlayback>& lanes) {
    int n = 0;
    for (const LanePlayback& l : lanes)
        if (l.output < kMaxAutomationLanes)
            n = std::max(n, l.output + 1);
    return n;
}

ClipPlayback flattenClip(const Clip& clip, const Track& track, float swing, Tick swingStep, uint8_t key) {
    ClipPlayback out;
    out.ownChain = clip.usesOwnChain() ? clip.id.value : 0;
    out.looping = clip.loopMode == LoopMode::Loop;
    out.loopStart = out.looping ? clip.loopStart : 0;
    out.loopEnd = out.looping ? clip.loopEnd : clip.contentEnd();
    std::tie(out.segmentStart, out.segmentLength) =
        playheadSpan(clip, track.type == TrackType::Drum ? &track.drumLanes : nullptr);

    // Drum lanes with their own loop length get their own list (polymeter).
    std::vector<int> ownLoopPitches;
    if (track.type == TrackType::Drum) {
        for (const DrumLane& lane : track.drumLanes) {
            if (!hasOwnLoop(lane, clip))
                continue;
            LaneRegion region = laneRegion(lane, clip);
            LaneLoop loop;
            loop.start = region.start;
            loop.length = region.length;
            for (const Note& note : clip.notes)
                if (!note.muted && note.pitch == lane.pitch && note.start >= region.start &&
                    note.start < region.start + region.length) {
                    loop.notes.push_back(noteEvent(note, track, region.start + region.length));
                    swingEvent(loop.notes.back(), swing, swingStep, region.start + region.length);
                    attachExtras(loop.notes.back(), note, out.extras, clip, region.start, region.length, true);
                }
            sortEvents(loop.notes);
            loop.notesByEnd = playheads::orderByEnd(loop.notes);
            playheads::markChordRoles(loop.notes, [](NoteEvent& n) -> uint8_t& { return n.role; });
            out.laneLoops.push_back(std::move(loop));
            ownLoopPitches.push_back(lane.pitch);
        }
    }

    // A clip that doesn't loop lasts its whole length when lanes repeat in it, not only up to its last note.
    if (!out.looping && !out.laneLoops.empty())
        out.loopEnd = std::max(out.loopEnd, laneLoopsEnd(clip));

    out.lanes = flattenLanes(clip.automation, true);
    out.knobLanes = flattenKnobLanes(nullptr, clip.automation, true);
    // Playheads read the piano roll as a canvas: every note where it is written, the loop's edges don't cut it.
    // The clip plays through the playheads then, so its own loop never reads this list.
    bool canvas = activePlayheads(track) != nullptr;
    Tick readEnd = canvas ? std::numeric_limits<Tick>::max() / 4 : out.loopEnd;
    bool wraps = out.looping && !canvas;
    std::vector<int> partners = ties::partners(clip.notes, wraps ? out.loopStart : 0, wraps ? out.loopEnd : 0);
    std::vector<char> continued = ties::continued(partners);
    std::vector<NoteExtras::GlideOut> glides = glidesOut(clip.notes, partners);
    for (size_t i = 0; i < clip.notes.size(); i++) {
        const Note& note = clip.notes[i];
        if (note.muted || (!canvas && (note.start < out.loopStart || note.start >= out.loopEnd)))
            continue;
        if (std::find(ownLoopPitches.begin(), ownLoopPitches.end(), note.pitch) != ownLoopPitches.end())
            continue;
        Tick limit = readEnd + (continued[i] ? ties::kTieOverlap : 0);
        out.notes.push_back(noteEvent(note, track, readEnd, continued[i]));
        if (partners[i] >= 0)
            out.notes.back().continues = clip.notes[size_t(partners[i])].id.value;
        swingEvent(out.notes.back(), swing, swingStep, limit);
        attachExtras(out.notes.back(), note, out.extras, clip, out.loopStart, out.loopLength(), out.looping, 1,
                     glides[i]);
    }
    // With lanes of their own length the clip loops their whole cycle, so every pass plays the same; its other notes
    // keep repeating its own loop inside it.
    if (out.looping && track.type == TrackType::Drum) {
        Tick cycle = laneCycle(clip, track.drumLanes);
        if (cycle > out.loopLength()) {
            out.pattern = out.loopLength();
            out.loopEnd = out.loopStart + cycle;
        }
    }
    // Clip notes are already sorted by start; stable keeps chords in pitch order.
    sortEvents(out.notes);
    markStrums(out.notes);
    out.notesByEnd = playheads::orderByEnd(out.notes);
    playheads::markChordRoles(out.notes, [](NoteEvent& n) -> uint8_t& { return n.role; });
    bool any = false;
    auto range = [&](const std::vector<NoteEvent>& list) {
        for (const NoteEvent& n : list) {
            out.lowest = any ? std::min(out.lowest, n.pitch) : n.pitch;
            out.highest = any ? std::max(out.highest, n.pitch) : n.pitch;
            any = true;
        }
    };
    range(out.notes);
    for (const LaneLoop& loop : out.laneLoops)
        range(loop.notes);
    for (NoteEvent& e : out.notes)
        e.key = key;
    for (LaneLoop& loop : out.laneLoops)
        for (NoteEvent& e : loop.notes)
            e.key = key;
    for (const NoteEvent& e : out.notes) {
        uint64_t motion = e.extras < out.extras.size() ? out.extras[e.extras].note.motion.value : 0;
        if (!motion)
            continue;
        auto it = std::find_if(out.motions.begin(), out.motions.end(),
                               [&](const ClipPlayback::MotionNotes& m) { return m.motion == motion; });
        if (it == out.motions.end())
            it = out.motions.insert(out.motions.end(), {motion, {}, {}});
        it->notes.push_back(e);
    }
    for (ClipPlayback::MotionNotes& m : out.motions)
        m.notesByEnd = playheads::orderByEnd(m.notes);
    return out;
}

void fillDrumLanes(TrackPlayback& tp, const Track& track) {
    tp.laneOfPitch.fill(-1);
    if (track.type != TrackType::Drum)
        return;
    tp.drum = true;
    bool anySolo =
        std::any_of(track.drumLanes.begin(), track.drumLanes.end(), [](const DrumLane& l) { return l.solo; });
    for (size_t i = 0; i < track.drumLanes.size(); i++) {
        const DrumLane& lane = track.drumLanes[i];
        DrumLanePlayback p;
        p.pitch = lane.pitch;
        p.output = std::clamp(lane.outputIndex, 0, kMaxDrumLanes - 1);
        p.gateMs = lane.gateLengthMs;
        p.gateNote = lane.gateFollowsNote;
        p.choke = lane.chokeGroup;
        p.audible = anySolo ? lane.solo : !lane.mute;
        tp.drumLanes.push_back(p);
        if (tp.laneOfPitch[size_t(lane.pitch)] < 0)
            tp.laneOfPitch[size_t(lane.pitch)] = int8_t(i);
        tp.drumChannels = std::max(tp.drumChannels, p.output + 1);
    }
}

std::vector<ClipId> slotClipsOf(const Track& track) {
    std::vector<ClipId> out;
    out.reserve(track.slots.size());
    for (const ClipSlot& slot : track.slots)
        out.push_back(slot.clip ? *slot.clip : ClipId());
    return out;
}

std::shared_ptr<const TrackPlayback> buildTrack(const Song& song, const Track& track, const BusSlots& slots,
                                                bool audible) {
    auto tp = std::make_shared<TrackPlayback>();
    tp->id = track.id;
    tp->busSlot = slots.slotOf(track.id);
    tp->polyphony = song.voicesOf(track);
    tp->allocation = track.allocation;
    std::vector<Song::VoiceBlock> blocks = song.voiceBlocks(track);
    tp->voiceBlockCount = int(std::min(blocks.size(), tp->voiceBlocks.size()));
    for (int b = 0; b < tp->voiceBlockCount; b++)
        tp->voiceBlocks[size_t(b)] = {blocks[size_t(b)].part, 0, uint8_t(blocks[size_t(b)].size)};
    tp->audible = audible;
    // An armed audio track records audio from its IN, never notes (§8.6).
    tp->armed = track.armed && track.type != TrackType::Audio;
    tp->monitor = track.monitor;
    tp->input = track.recordInput;
    tp->midiChannel = track.midiChannel;
    tp->listen = track.listen;
    tp->listenTrack = track.listenTrack;
    tp->slotClips = slotClipsOf(track);
    for (const ClipSlot& s : track.slots)
        tp->keepsPlaying.push_back(!s.clip && !s.stop);
    fillDrumLanes(*tp, track);
    // Clips with their own key get an entry in the track's key list, for devices that work in a key.
    std::map<ClipId, uint8_t> keyOf;
    auto keyIndex = [&](const Clip& clip) -> uint8_t {
        if (!clip.scaleOverride)
            return 0;
        auto it = keyOf.find(clip.id);
        if (it != keyOf.end())
            return it->second;
        if (tp->keys.size() >= 255)
            return 0;
        tp->keys.push_back(resolveScale(*clip.scaleOverride, song.customScales));
        return keyOf[clip.id] = uint8_t(tp->keys.size());
    };
    // A clip in several slots is flattened once and shared.
    std::map<ClipId, std::shared_ptr<const ClipPlayback>> built;
    for (ClipId id : tp->slotClips) {
        std::shared_ptr<const ClipPlayback> playback;
        if (const Clip* clip = id.valid() ? song.findClip(id) : nullptr) {
            auto it = built.find(id);
            if (it != built.end()) {
                playback = it->second;
            } else {
                auto flat = std::make_shared<ClipPlayback>(
                    flattenClip(*clip, track, songSwingFor(song, track), song.swingStep, keyIndex(*clip)));
                if (clip->launchQuantize)
                    flat->launchQuantize = launchQuantizeTicks(*clip->launchQuantize, song.timeSig);
                if (clip->next.any()) {
                    flat->next = clip->next;
                    // A clip that plays once does its next action when it ends, whatever the count.
                    Tick count = Tick(std::max<uint16_t>(clip->next.count, 1));
                    flat->nextSpan = !flat->looping                            ? flat->loopLength()
                                     : clip->next.unit == NextActionUnit::Bars ? count * ticksPerBar(song.timeSig)
                                                                               : count * flat->loopLength();
                }
                if (flat->loopLength() > 0)
                    playback = flat;
                built[id] = playback;
            }
        }
        tp->filled.push_back(playback != nullptr);
        tp->slots.push_back(playback);
    }

    tp->lanes =
        flattenLanes(track.automation, false, [&](int channel) { return channelModulated(song, track.id, channel); });
    tp->knobLanes = flattenKnobLanes(&song, track.automation, false);
    tp->autoChannels = channelsOf(tp->lanes);
    tp->voiceLanes = playsIntoVoices(tp->lanes);
    tp->noteCurveCount = 0;
    for (const NoteCurveDef& c : track.noteCurves) {
        if (tp->noteCurveCount >= kMaxNoteCurves)
            break;
        tp->noteCurves[size_t(tp->noteCurveCount++)] = {int8_t(c.slot), int8_t(c.outputIndex), c.rangeMin, c.rangeMax};
        tp->autoChannels = std::max(tp->autoChannels, c.outputIndex + 1);
    }
    for (const auto& slot : tp->slots)
        if (slot) {
            tp->autoChannels = std::max(tp->autoChannels, channelsOf(slot->lanes));
            tp->voiceLanes |= playsIntoVoices(slot->lanes);
        }
    if (tp->armed || tp->listen == ListenSource::External)
        findLiveControls(song, track, *tp);
    arrange::Layout mine;
    for (const ArrangerClip& a : track.arrangement)
        mine.push_back({track.id, a});
    arrange::Stacking stack = arrange::stackOf(mine, track.id);
    for (const ArrangerClip& a : track.arrangement) {
        const Clip* clip = song.findClip(a.clip);
        if (!clip || a.muted)
            continue;
        auto it = built.find(a.clip);
        std::shared_ptr<const ClipPlayback> playback =
            it != built.end() && it->second
                ? it->second
                : std::make_shared<ClipPlayback>(
                      flattenClip(*clip, track, songSwingFor(song, track), song.swingStep, keyIndex(*clip)));
        built[a.clip] = playback;
        ClipSpan span = clipSpan(*clip);
        InstanceLanes inst;
        inst.position = a.position;
        inst.end = instanceEnd(a);
        inst.offset = double(normalizeOffset(*clip, a.offset));
        inst.stretch = a.stretch > 0 ? double(a.stretch) : 1.0;
        inst.looping = span.looping;
        inst.spanStart = span.start;
        inst.spanEnd = span.end;
        inst.clip = playback;
        inst.row = stack.row.count(a.id) ? stack.row.at(a.id) : 0;
        inst.transpose = track.type == TrackType::Drum ? 0 : a.transpose;
        if (playback->loopLength() > 0)
            tp->instances.push_back(inst);
        if (clip->usesOwnChain())
            tp->arrangementChains.push_back({a.position, instanceEnd(a), clip->id.value});
        if (clip->automation.empty() || (playback->lanes.empty() && playback->knobLanes.empty()))
            continue;
        tp->arrangementLanes.push_back(inst);
        tp->autoChannels = std::max(tp->autoChannels, channelsOf(playback->lanes));
        tp->voiceLanes |= playsIntoVoices(playback->lanes);
    }

    std::vector<TimedNote> timed;
    for (const ArrangerClip& a : track.arrangement) {
        if (std::find(tp->arrangementClips.begin(), tp->arrangementClips.end(), a.clip) == tp->arrangementClips.end())
            tp->arrangementClips.push_back(a.clip);
        const Clip* clip = song.findClip(a.clip);
        if (!clip || a.muted)
            continue;
        size_t first = timed.size();
        uint8_t key = keyIndex(*clip);
        renderInstance(*clip, a, timed, transposeOf(track), track.gateLengthScale,
                       track.type == TrackType::Drum ? &track.drumLanes : nullptr);
        ClipSpan span = clipSpan(*clip);
        std::vector<int> partners =
            ties::partners(clip->notes, span.looping ? span.start : 0, span.looping ? span.end : 0);
        std::vector<char> continued = ties::continued(partners);
        std::vector<NoteExtras::GlideOut> glides = glidesOut(clip->notes, partners);
        tp->arrangement.reserve(timed.size());
        for (size_t i = first; i < timed.size(); i++) {
            const TimedNote& n = timed[i];
            NoteEvent e{n.start, n.end, n.pitch, n.velocity, n.releaseVelocity};
            e.pass = n.pass;
            e.key = key;
            e.channel = n.source ? n.source->channel : 1;
            size_t at = n.source ? size_t(n.source - clip->notes.data()) : clip->notes.size();
            bool known = at < clip->notes.size();
            e.tied = n.source && n.source->tied;
            e.tieStep = n.source ? n.source->tieStep : 0;
            e.source = n.source ? n.source->id.value : 0;
            if (known && partners[at] >= 0)
                e.continues = clip->notes[size_t(partners[at])].id.value;
            Tick limit = instanceEnd(a) + (known && continued[at] ? ties::kTieOverlap : 0);
            swingEvent(e, songSwingFor(song, track), song.swingStep, limit);
            attachExtras(e, *n.source, tp->arrangementExtras, *clip, 0, 0, false,
                         std::clamp(double(a.stretch), double(kMinStretch), double(kMaxStretch)),
                         known ? glides[at] : NoteExtras::GlideOut());
            tp->arrangement.push_back(e);
        }
    }
    sortEvents(tp->arrangement);
    markStrums(tp->arrangement);
    return tp;
}

/// Devices that pass notes through and their order, switch and drum setting: what notes in flight depend on.
uint64_t chainStructure(const std::vector<Device>& chain) {
    uint64_t h = 1469598103934665603ull;
    auto add = [&h](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    auto device = [&](const Device& d) {
        add(d.id.value);
        add(uint64_t(d.type));
        add(uint64_t(d.on) << 1 | uint64_t(d.affectDrumLanes));
    };
    for (const Device& d : chain) {
        device(d);
        for (const Playhead& p : d.playheads)
            for (const Device& b : p.branch)
                device(b);
    }
    return h;
}

/// Knob tables, chains and modulators for the engine (docs/DEVICES.md §5).
void buildModulation(const Song& song, Snapshot& snap, const ModulatorSlots& slots) {
    auto addOwner = [&snap](ParamRef::Kind kind, uint64_t id, const std::vector<float>& params) {
        int first = int(snap.knobs.size());
        int most = kind == ParamRef::Kind::Playhead    ? playheads::kMaxPlayheadParams
                   : kind == ParamRef::Kind::Modulator ? kMaxModulatorParams
                                                       : kMaxDeviceParams;
        int n = std::min<int>(int(params.size()), most);
        snap.knobs.insert(snap.knobs.end(), params.begin(), params.begin() + n);
        snap.owners.push_back({kind, id, first, n});
        return first;
    };

    auto arpSlot = [&snap](const Device& d) {
        if (d.type != DeviceType::Arpeggiator || int(snap.arpSlots.size()) >= kMaxArpSlots)
            return -1;
        int slot = int(snap.arpSlots.size());
        snap.arpSlots.push_back({d.id.value, slot});
        return slot;
    };
    auto buildChain = [&](const std::vector<Device>& devices, ChainPlayback& chain) {
        const Device* reader = activePlayheads(devices);
        bool beforeReader = reader != nullptr;
        for (const Device& d : devices) {
            if (&d == reader)
                beforeReader = false;
            if (d.type == DeviceType::Motion && beforeReader) {
                // Moves the notes the playheads read, so they read it, not the chain.
                int knobs = addOwner(ParamRef::Kind::Device, d.id.value, d.params);
                if (d.on)
                    chain.readMotions.push_back({d.id.value, knobs});
                continue;
            }
            if (d.type == DeviceType::Playheads) {
                int knobs = addOwner(ParamRef::Kind::Device, d.id.value, d.params);
                // On and off is its On setting, read as it plays (curves and lanes can move it); the solo is set.
                bool solo = playheads::soloDecides(d.playheads);
                for (size_t k = 0; k < d.playheads.size(); k++) {
                    const Playhead& p = d.playheads[k];
                    PlayheadPlayback pp;
                    pp.id = p.id.value;
                    pp.knobs = addOwner(ParamRef::Kind::Playhead, p.id.value, p.params);
                    pp.channel = p.channel;
                    pp.audible = !solo || p.solo;
                    pp.path = p.path;
                    pp.knobCount = std::min<int>(int(p.params.size()), playheads::kMaxPlayheadParams);
                    if (d.on)
                        chain.playheads.push_back(pp);
                    // Branch devices run first in the chain; each only touches its own playhead's notes.
                    for (const Device& b : p.branch) {
                        DevicePlayback bp;
                        bp.type = b.type;
                        bp.on = b.on && d.on;
                        bp.affectDrums = b.affectDrumLanes;
                        bp.id = b.id.value;
                        bp.variation = b.variation;
                        bp.line = b.line;
                        bp.knobs = addOwner(ParamRef::Kind::Device, b.id.value, b.params);
                        bp.arpSlot = arpSlot(b);
                        bp.lane = uint8_t(k + 1);
                        chain.devices.push_back(bp);
                        chain.active |= bp.on;
                    }
                }
                if (d.on)
                    chain.playheadKnobs = knobs;
                continue;
            }
            DevicePlayback dp;
            dp.type = d.type;
            dp.on = d.on;
            dp.affectDrums = d.affectDrumLanes;
            dp.id = d.id.value;
            dp.variation = d.variation;
            dp.line = d.line;
            dp.knobs = addOwner(ParamRef::Kind::Device, d.id.value, d.params);
            dp.arpSlot = arpSlot(d);
            chain.devices.push_back(dp);
            chain.active |= d.on;
        }
        chain.structure = chainStructure(devices);
    };
    snap.chains.resize(song.tracks.size());
    snap.trackChains = song.tracks.size();
    for (size_t i = 0; i < song.tracks.size(); i++)
        buildChain(song.tracks[i].devices, snap.chains[i]);
    // Then the own chains of the clips the tracks play, each once.
    for (const Track& track : song.tracks) {
        auto addClip = [&](ClipId id) {
            const Clip* clip = song.findClip(id);
            if (!clip || !clip->usesOwnChain() || snap.ownChainOf(id.value))
                return;
            snap.chains.emplace_back();
            snap.chains.back().clip = id.value;
            buildChain(clip->devices, snap.chains.back());
        };
        for (const ClipSlot& slot : track.slots)
            if (slot.clip)
                addClip(*slot.clip);
        for (const ArrangerClip& a : track.arrangement)
            addClip(a.clip);
    }

    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace& place) {
        int slot = slots.slotOf(m.id);
        if (slot < 0)
            return;
        ModulatorPlayback mp;
        mp.type = m.type;
        mp.id = m.id.value;
        mp.slot = slot;
        mp.variation = m.variation;
        mp.knobs = addOwner(ParamRef::Kind::Modulator, m.id.value, m.params);
        mp.track = place.level == ModLevel::Song ? -1 : song.trackIndex(place.track);
        mp.stepCount = int(std::min<size_t>(m.steps.size(), kMaxSteps));
        std::copy(m.steps.begin(), m.steps.begin() + mp.stepCount, mp.steps.begin());
        mp.length = m.length;
        mp.points = m.points;
        mp.segmentStart = m.segmentStart;
        mp.segmentEnd = m.segmentEnd;
        snap.modulators.push_back(mp);
        snap.turnsRackKnobs = snap.turnsRackKnobs ||
                              std::any_of(m.routes.begin(), m.routes.end(),
                                          [](const Modulation& r) { return r.kind == Modulation::Kind::RackKnob; });
        // A clip's modulators (and its devices' own) restart with the notes that go through its chain.
        ChainPlayback* own =
            place.clip.valid() ? const_cast<ChainPlayback*>(snap.ownChainOf(place.clip.value)) : nullptr;
        if (own)
            own->modulatorSlots.push_back(slot);
        else if (mp.track >= 0)
            snap.chains[size_t(mp.track)].modulatorSlots.push_back(slot);
    });
    // Curve modulators on playhead settings: the playheads read them where they read the clip.
    for (size_t mi = 0; mi < snap.modulators.size(); mi++) {
        const Modulator* m = findModulator(song, ModulatorId(snap.modulators[mi].id));
        if (!m || m->type != ModulatorType::Curve)
            continue;
        for (const Modulation& r : m->routes)
            if (r.kind == Modulation::Kind::Param && r.target.kind == ParamRef::Kind::Playhead)
                for (ChainPlayback& chain : snap.chains)
                    for (PlayheadPlayback& pp : chain.playheads)
                        if (pp.id == r.target.owner && r.target.param < pp.knobCount)
                            pp.exact.push_back({int(mi), r.target.param, r.amount});
    }
    assert(snap.knobs.size() <= size_t(kMaxKnobs));
    std::sort(snap.owners.begin(), snap.owners.end(),
              [](const KnobOwner& a, const KnobOwner& b) { return a.kind != b.kind ? a.kind < b.kind : a.id < b.id; });

    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        int slot = slots.slotOf(m.id);
        if (slot < 0)
            return;
        for (const Modulation& r : m.routes) {
            ModSource source{slot, r.amount};
            if (r.kind == Modulation::Kind::Param) {
                int knob = snap.knobIndex(r.target);
                if (knob < 0)
                    continue;
                auto it = std::find_if(snap.modulated.begin(), snap.modulated.end(),
                                       [knob](const KnobModulation& k) { return k.knob == knob; });
                if (it == snap.modulated.end()) {
                    snap.modulated.push_back({});
                    it = snap.modulated.end() - 1;
                    it->knob = knob;
                    const Device* owner =
                        r.target.kind == ParamRef::Kind::Device ? findDevice(song, DeviceId(r.target.owner)) : nullptr;
                    it->motion = owner && owner->type == DeviceType::Motion;
                }
                if (it->count < kMaxModulationsPerKnob)
                    it->sources[size_t(it->count++)] = source;
            } else if (r.kind == Modulation::Kind::AutoChannel) {
                int t = song.trackIndex(r.track);
                if (t < 0 || r.channel < 0 || r.channel >= kMaxAutomationLanes)
                    continue;
                ChainPlayback& chain = snap.chains[size_t(t)];
                chain.autoRoutes.push_back({r.channel, source});
                chain.autoChannels = std::max(chain.autoChannels, r.channel + 1);
            }
            // Rack knobs are turned by the module, which maps them itself.
        }
    });

    auto laneKnobs = [&snap](const std::vector<AutomationEnvelope>& lanes) {
        for (const AutomationEnvelope& l : lanes)
            if (l.paramTarget.valid() && !l.mute)
                if (int k = snap.knobIndex(l.paramTarget); k >= 0)
                    snap.laneKnobs.push_back(k);
    };
    for (const Track& t : song.tracks)
        laneKnobs(t.automation);
    for (const auto& [id, clip] : song.clips)
        laneKnobs(clip.automation);
    std::sort(snap.laneKnobs.begin(), snap.laneKnobs.end());
    snap.laneKnobs.erase(std::unique(snap.laneKnobs.begin(), snap.laneKnobs.end()), snap.laneKnobs.end());
}

template <typename IdT>
bool contains(const std::vector<IdT>& ids, IdT id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

void ModulatorSlots::sync(const Song& song) {
    std::unordered_map<uint64_t, int> kept;
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        auto it = slots.find(m.id.value);
        if (it != slots.end())
            kept[m.id.value] = it->second;
    });
    for (const auto& [id, slot] : slots)
        if (!kept.count(id))
            freeSlots.push_back(slot);
    slots = std::move(kept);
    forEachModulator(song, [&](const Modulator& m, const ModulatorPlace&) {
        if (slots.count(m.id.value))
            return;
        int slot;
        if (!freeSlots.empty()) {
            slot = freeSlots.back();
            freeSlots.pop_back();
        } else if (used < kMaxModulatorSlots) {
            slot = used++;
        } else {
            return;
        }
        slots[m.id.value] = slot;
    });
}

int ModulatorSlots::slotOf(ModulatorId id) const {
    auto it = slots.find(id.value);
    return it != slots.end() ? it->second : -1;
}

int Snapshot::knobIndex(const ParamRef& ref) const {
    auto it = std::lower_bound(owners.begin(), owners.end(), ref, [](const KnobOwner& o, const ParamRef& r) {
        return o.kind != r.kind ? o.kind < r.kind : o.id < r.owner;
    });
    if (it == owners.end() || it->kind != ref.kind || it->id != ref.owner || ref.param >= it->count)
        return -1;
    return it->knobs + ref.param;
}

double InstanceLanes::clipTime(double tick) const {
    double rel = tick - double(position);
    if (rel < 0 || tick >= double(end) || spanEnd <= spanStart)
        return NAN;
    double u = offset + rel / stretch;
    if (u < double(spanEnd))
        return u;
    if (!looping)
        return NAN;
    return double(spanStart) + std::fmod(u - double(spanEnd), double(spanEnd - spanStart));
}

std::unique_ptr<Snapshot> SnapshotBuilder::build(const Song& song, const BusSlots& slots, const ChangeSet& changes) {
    // Soloing one track changes whether every other track is heard.
    bool anySolo = song.anySolo();
    bool everything = changes.everything || anySolo != lastAnySolo;
    lastAnySolo = anySolo;

    auto snap = std::make_unique<Snapshot>();
    snap->timeSig = song.timeSig;
    snap->meter = song.meter();
    if (const AutomationEnvelope* tempo = playingTempoLane(song)) {
        snap->tempoLane = tempo->points;
        snap->tempoMin = tempo->rangeMin;
        snap->tempoMax = tempo->rangeMax;
    }
    snap->loopStart = song.loopStart;
    snap->loopEnd = song.loopEnd;
    snap->launchQuantize = launchQuantizeTicks(song.launchQuantize, song.timeSig);
    snap->key = resolveScale(song.scale, song.customScales);
    snap->seed = song.seed;
    for (const Scene& scene : song.scenes)
        snap->sceneTempos.push_back(scene.tempo);
    snap->tracks.reserve(song.tracks.size());

    std::unordered_map<TrackId, std::shared_ptr<const TrackPlayback>> next;
    rebuilt = 0;
    std::vector<TrackId> feedingSolo = tracksFeedingSolo(song);
    for (const Track& track : song.tracks) {
        bool audible = song.isAudible(track) || contains(feedingSolo, track.id);
        // A cached track is stale when it was edited, a slot now holds another clip, one of its clips changed, or an
        // edit of another track (its solo, mute or sends) changed whether this one plays.
        auto cached = cache.find(track.id);
        bool reuse = !everything && cached != cache.end() && !contains(changes.tracks, track.id) &&
                     cached->second->audible == audible && cached->second->slotClips == slotClipsOf(track);
        if (reuse)
            for (const std::vector<ClipId>* used : {&cached->second->slotClips, &cached->second->arrangementClips})
                for (ClipId id : *used)
                    if (id.valid() && contains(changes.clips, id))
                        reuse = false;
        std::shared_ptr<const TrackPlayback> tp = reuse ? cached->second : buildTrack(song, track, slots, audible);
        if (!reuse)
            rebuilt++;
        next[track.id] = tp;
        snap->tracks.push_back(std::move(tp));
    }
    cache = std::move(next);

    chain::warmUp();
    modSlots.sync(song);
    buildModulation(song, *snap, modSlots);
    return snap;
}

std::unique_ptr<Snapshot> buildSnapshot(const Song& song, const BusSlots& slots) {
    SnapshotBuilder builder;
    return builder.build(song, slots, ChangeSet::all());
}

} // namespace tessera
