#include "Engine.hpp"

#include "../model/DeviceTypes.hpp"
#include "../model/Recording.hpp"
#include "../model/Ties.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera {

namespace {

/// True when a multiple of `period` lies in [from, to).
bool crossesMultiple(double from, double to, double period) { return std::ceil(from / period) * period < to; }

double positiveMod(double x, double m) {
    double r = std::fmod(x, m);
    return r < 0 ? r + m : r;
}

/// Whether a note carries any expression curve (pitch, timbre or pressure) for the outputs to play.
bool hasCurves(const NoteExtras* ex) {
    return ex && (!ex->note.pitchExpr.empty() || !ex->note.timbreExpr.empty() || !ex->note.pressureExpr.empty() ||
                  ex->note.hasCurves());
}

} // namespace

Engine::Engine()
    : playheadClocks(std::make_unique<std::array<std::array<PlayheadClock, playheads::kMaxPlayheads>, kMaxTracks>>()),
      trackStore(std::make_unique<std::array<TrackState, kMaxTracks>>()),
      previousStore(std::make_unique<std::array<TrackState, kMaxTracks>>()), tracks(*trackStore),
      previous(*previousStore), chains(std::make_unique<std::array<ChainRuntime, kChainRuntimes>>()),
      knobValues(std::make_unique<float[]>(size_t(kMaxKnobs))),
      modStates(std::make_unique<std::array<mods::State, kMaxModulatorSlots>>()),
      liveKnobs(new std::atomic<float>[size_t(kMaxKnobs)]()), liveBases(new std::atomic<float>[size_t(kMaxKnobs)]()),
      liveModulators(new std::atomic<float>[size_t(kMaxModulatorSlots)]()) {
    indexOfSlot.fill(-1);
    for (std::atomic<int64_t>& step : liveArpSteps)
        step.store(-1, std::memory_order_relaxed);
    for (std::atomic<int>& held : liveArpHeld)
        held.store(0, std::memory_order_relaxed);
    setSampleRate(sampleRate);
}

/// Where chain notes leave: the engine's voices.
class Engine::ChainSink : public chain::Output {
  public:
    ChainSink(Engine& engine, const TrackPlayback& track, TrackState& state)
        : engine(engine), track(track), state(state) {}
    void on(const chain::ChainNote& note) override { engine.sound(track, state, note); }
    void end(uint32_t id) override { engine.endNote(track, state, id); }

  private:
    Engine& engine;
    const TrackPlayback& track;
    TrackState& state;
};

void Engine::setSampleRate(double sr) {
    sampleRate = sr;
    setTempo(bpm);
    retriggerGap = int(std::ceil(sampleRate * 0.001)); // >= 1 ms so envelopes retrigger
    for (TrackState& t : tracks) {
        t.voices.setRetriggerGap(retriggerGap);
        t.drums.setRetriggerGap(retriggerGap);
        t.slewMs.fill(-1); // slew coefficients depend on the sample rate: work them out again
    }
}

void Engine::setTempo(double newBpm) {
    knobBpm = std::clamp(newBpm, kMinBpm, kMaxBpm);
    updateTempo();
}

void Engine::updateTempo() {
    double b = knobBpm;
    if (tempoFromLane()) {
        float v = evaluateAt(snapshot->tempoLane, songTick, tempoCursor, 0.5f);
        b += double(snapshot->tempoMin) + double(v) * double(snapshot->tempoMax - snapshot->tempoMin);
    }
    bpm = std::clamp(b, kMinBpm, kMaxBpm);
    ticksPerSample = bpm * kPpq / 60.0 / sampleRate;
}

double Engine::untilLaunchLine(double q) const {
    if (q <= 0)
        return 0;
    if (!snapshot || !snapshot->meter.changes())
        return std::ceil(songTick / q) * q - songTick;
    return snapshot->meter.nextLine(songTick, q) - songTick;
}

namespace {

/// Whether something moves a playhead's On while it plays (a curve, another modulator, a knob lane): then the
/// playheads see it switch where they read, not when the snapshot arrives.
bool onIsDriven(const Snapshot& s, const PlayheadPlayback& p) {
    int k = p.knobs + playheads::knob::kOn;
    return std::binary_search(s.laneKnobs.begin(), s.laneKnobs.end(), k) ||
           std::any_of(s.modulated.begin(), s.modulated.end(), [k](const KnobModulation& m) { return m.knob == k; }) ||
           std::any_of(p.exact.begin(), p.exact.end(),
                       [](const PlayheadPlayback::Exact& x) { return x.param == playheads::knob::kOn; });
}

} // namespace

void Engine::setSnapshot(const Snapshot* s) {
    controlBlock++;
    wakeAll();
    frameEpoch++;
    activeMask = 0;
    clearUnused = 2;
    // Carry each track's voices over by track ID, so editing while playing never cuts sounding notes.
    // Voices know their own end tick, so nothing can hang. Tracks that left the snapshot are dropped,
    // which silences them: their bus slot is no longer written.
    previous = tracks;
    size_t previousCount = trackCount;
    snapshot = s;
    tempoCursor = 0;
    updateTempo();
    trackCount = s ? std::min(s->tracks.size(), tracks.size()) : 0;
    slotUsed.fill(false);
    indexOfSlot.fill(-1);
    for (size_t i = 0; i < trackCount; i++)
        if (s->tracks[i]->busSlot >= 0 && s->tracks[i]->busSlot < kMaxTracks)
            indexOfSlot[size_t(s->tracks[i]->busSlot)] = int(i);

    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *s->tracks[i];
        TrackState& state = tracks[i];
        state = TrackState();
        for (size_t j = 0; j < previousCount; j++) {
            if (previous[j].id == tp.id) {
                state = previous[j];
                break;
            }
        }
        state.id = tp.id;
        // Extras live in the old snapshot, which is about to be freed: drop them, then find sounding notes' curves
        // again in the new one.
        std::array<uint64_t, kMaxTrackVoices> clips = state.voiceClip, notes = state.voiceNote;
        clearPending(state);
        state.voiceClip = clips;
        state.voiceNote = notes;
        state.voices.setRetriggerGap(retriggerGap);
        state.voices.setAllocation(tp.allocation);
        state.drums.setRetriggerGap(retriggerGap);
        // A new layout of voices (a playhead added, removed or moved) carries every sounding note to its channel's
        // new place; what the engine keeps per voice goes along.
        std::array<int8_t, kMaxTrackVoices> moved;
        if (state.voices.setBlocks(tp.voiceBlocks.data(), tp.voiceBlockCount, &moved))
            moveVoiceState(state, moved);
        reattachCurves(tp, state);
        state.chainInfo = i < s->chains.size() ? &s->chains[i] : nullptr;
        // A launched clip plays through its own chain if it has one now; on the timeline the chain follows the song
        // (fireArrangement), and one that is gone gives way to the track's.
        if (const ClipPlayback* launched = tp.slot(state.playing))
            state.ownClip = launched->ownChain;
        state.ownInfo = s->ownChainOf(state.ownClip);
        if (!state.ownInfo)
            state.ownClip = 0;
        renumberReaders(state);
        state.autoChannels = std::max(tp.autoChannels, state.chainInfo ? state.chainInfo->autoChannels : 0);
        // Lanes may have come or gone: live controls find their channels again when they next move.
        state.liveAutoMask = 0;
        state.liveCcOutput.fill(-1);
        state.liveCcCount = 0;
        resolveSlots(tp, state);
        if (tp.busSlot >= 0 && tp.busSlot < kMaxTracks)
            slotUsed[tp.busSlot] = true;
        state.busSlot = tp.busSlot >= 0 && tp.busSlot < kMaxTracks ? tp.busSlot : -1;
    }
    listening.fill(false);
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *s->tracks[i];
        if ((tp.listen != ListenSource::TrackAfter && tp.listen != ListenSource::TrackBefore) || tp.busSlot < 0 ||
            tp.busSlot >= kMaxTracks)
            continue;
        // Follow the sources; reaching this track again is a loop.
        bool loops = false;
        TrackId at = tp.listenTrack;
        for (size_t step = 0; step <= trackCount && !loops; step++) {
            if (at == tp.id) {
                loops = true;
                break;
            }
            const TrackPlayback* next = nullptr;
            for (size_t j = 0; j < trackCount; j++)
                if (s->tracks[j]->id == at)
                    next = s->tracks[j].get();
            if (!next || (next->listen != ListenSource::TrackAfter && next->listen != ListenSource::TrackBefore))
                break;
            at = next->listenTrack;
        }
        listening[size_t(tp.busSlot)] = !loops;
    }
    // A silent track still runs its clips while an audible track listens to it, through a few listeners in a row.
    feeds.fill(false);
    for (int pass = 0; pass < kMaxForwardDepth; pass++)
        for (size_t i = 0; i < trackCount; i++) {
            const TrackPlayback& tp = *s->tracks[i];
            if (!listens(tp) || !runs(tp))
                continue;
            for (size_t j = 0; j < trackCount; j++) {
                const TrackPlayback& from = *s->tracks[j];
                if (from.id == tp.listenTrack && j != i && from.busSlot >= 0 && from.busSlot < kMaxTracks)
                    feeds[size_t(from.busSlot)] = true;
            }
        }
    for (size_t i = trackCount; i < tracks.size(); i++) {
        tracks[i].chain = tracks[i].ownChain = -1;
        tracks[i].ownInfo = nullptr;
        tracks[i].ownClip = 0;
    }
    // Tracks moved to new indices: wakeAll() above brought every voice clock to now (new tracks start there).
    clockOf.fill(clockAt);
    assignChains();
    anyCvOut = false;
    for (size_t i = 0; i < trackCount; i++)
        anyCvOut = anyCvOut || movesWhileStopped(tracks[i]);
    anyCvOut = anyCvOut || s->turnsRackKnobs;
    knobSetsLeft = true;
    for (size_t i = 0; i < trackCount; i++) {
        if (!s->tracks[i]->audible) {
            releaseAll(tracks[i]);
            continue;
        }
        // A playhead turned off (its dot, Shift+M, another one soloed) stops its notes now, not when they end.
        // One a curve or a lane turns off stops when the playheads next read (Engine::playPlayheads).
        if (const ChainPlayback* chain = tracks[i].readInfo()) {
            auto& clocks = (*playheadClocks)[i];
            for (size_t k = 0; k < chain->playheads.size() && k < clocks.size(); k++) {
                const PlayheadPlayback& p = chain->playheads[k];
                bool on = p.knobCount <= playheads::knob::kOn || playheads::playsNow(&s->knobs[size_t(p.knobs)]) ||
                          onIsDriven(*s, p);
                if (!p.audible || !on) {
                    silencePlayhead(tracks[i], uint8_t(k + 1));
                    clocks[k].heard = false;
                }
            }
        }
    }
    knobsDirty = true;
    seekAll();
}

void Engine::assignChains() {
    // Runtimes stay with their chain (by its track's or clip's ID), so notes in flight carry over an edit.
    std::array<bool, kChainRuntimes> taken{};
    auto kept = [&](uint64_t key) {
        for (size_t r = 0; key && r < chains->size(); r++)
            if ((*chains)[r].owner == key) {
                taken[r] = true;
                return int(r);
            }
        return -1;
    };
    auto fresh = [&](uint64_t key, const ChainPlayback* info) {
        for (size_t r = 0; r < chains->size(); r++) {
            if (taken[r])
                continue;
            taken[r] = true;
            ChainRuntime& rt = (*chains)[r];
            rt.owner = key;
            rt.structure = info ? info->structure : 0;
            rt.idCount = -1;
            rt.chain.clear();
            return int(r);
        }
        return -1;
    };
    for (size_t i = 0; i < trackCount; i++) {
        TrackState& state = tracks[i];
        state.chain = kept(state.id.value);
        state.ownChain = state.ownInfo ? kept(state.ownClip) : -1;
    }
    for (size_t i = 0; i < trackCount; i++) {
        TrackState& state = tracks[i];
        if (state.chain < 0)
            state.chain = fresh(state.id.value, state.chainInfo);
        if (state.ownInfo && state.ownChain < 0)
            state.ownChain = fresh(state.ownClip, state.ownInfo);
        if (state.ownChain < 0) {
            state.ownInfo = nullptr;
            state.ownClip = 0;
        }
        for (auto [runtime, info] :
             {std::pair<int, const ChainPlayback*>{state.chain, state.chainInfo}, {state.ownChain, state.ownInfo}}) {
            if (runtime < 0)
                continue;
            ChainRuntime& rt = (*chains)[size_t(runtime)];
            // Expression curves live in the old snapshot, which is about to be freed.
            rt.chain.dropExtras();
            uint64_t structure = info ? info->structure : 0;
            std::array<uint64_t, kMaxDevices> ids{};
            std::array<bool, kMaxDevices> ons{};
            int idCount = info ? std::min<int>(int(info->devices.size()), kMaxDevices) : 0;
            for (int k = 0; k < idCount; k++) {
                ids[size_t(k)] = info->devices[size_t(k)].id;
                ons[size_t(k)] = info->devices[size_t(k)].on;
            }
            if (rt.structure != structure) {
                rt.structure = structure;
                if (rt.idCount >= 0) {
                    // Devices came, went, moved or were switched: each one that stays keeps what it holds, so the
                    // track plays on through the edit (a live set changes its chain while it plays).
                    ChainSink sink(*this, *snapshot->tracks[i], state);
                    rt.chain.restructure(rt.ids.data(), rt.ons.data(), rt.idCount, ids.data(), ons.data(), idCount,
                                         freeTick, sink);
                } else {
                    rt.chain.clear();
                    releaseOpenVoices(state);
                }
            }
            rt.ids = ids;
            rt.ons = ons;
            rt.idCount = idCount;
        }
    }
    for (size_t r = 0; r < chains->size(); r++)
        if (!taken[r])
            (*chains)[r].owner = 0;
}

int Engine::claimRuntime(uint64_t key, uint64_t structure) {
    for (size_t r = 0; r < chains->size(); r++)
        if ((*chains)[r].owner == key)
            return int(r);
    for (size_t r = 0; r < chains->size(); r++) {
        ChainRuntime& rt = (*chains)[r];
        if (rt.owner != 0)
            continue;
        rt.owner = key;
        rt.structure = structure;
        rt.idCount = -1;
        rt.chain.clear();
        return int(r);
    }
    return -1;
}

void Engine::useOwnChain(TrackState& state, uint64_t clip) {
    const ChainPlayback* info = snapshot ? snapshot->ownChainOf(clip) : nullptr;
    if (!info)
        clip = 0;
    if (clip == state.ownClip)
        return;
    if (state.ownChain >= 0) {
        // Switching clips cuts what the old chain still held, as a launch does; its notes already sounding end as
        // they would, and open ones end now.
        ChainRuntime& old = (*chains)[size_t(state.ownChain)];
        old.chain.clear();
        old.owner = 0;
        releaseOpenVoices(state);
    }
    state.ownClip = clip;
    state.ownInfo = info;
    state.ownChain = info ? claimRuntime(clip, info->structure) : -1;
    if (state.ownChain < 0) {
        state.ownInfo = nullptr;
        state.ownClip = 0;
    }
    // Another chain may have other playheads: they read again from now.
    renumberReaders(state);
    rewindPlayheads(state);
}

double Engine::chainDue(const TrackState& state) const {
    double due = INFINITY;
    for (int runtime : {state.chain, state.ownChain})
        if (runtime >= 0)
            due = std::min(due, (*chains)[size_t(runtime)].chain.nextDue());
    return due;
}

void Engine::releaseOpenVoices(TrackState& state) {
    for (int v = 0; v < state.voices.polyphony(); v++) {
        const VoiceAllocator::Voice& voice = state.voices.voice(v);
        if (voice.held && !std::isfinite(voice.endTick) && state.audition[size_t(v)] < 0)
            state.voices.release(v);
    }
}

int Engine::chainOverflows() const {
    int n = 0;
    for (const ChainRuntime& rt : *chains)
        n += rt.chain.overflowCount();
    return n;
}

void Engine::resolveSlots(const TrackPlayback& tp, TrackState& state) {
    // Slots are found again by clip, so inserting a scene or moving a clip doesn't change what plays.
    auto find = [&tp](int slot, ClipId clip) {
        if (tp.slot(slot) && tp.slotClips[size_t(slot)] == clip)
            return slot;
        for (size_t j = 0; j < tp.slots.size(); j++)
            if (tp.slots[j] && tp.slotClips[j] == clip)
                return int(j);
        return kNoSlot;
    };
    if (state.playing != kNoSlot) {
        state.playing = find(state.playing, state.playingClip);
        if (state.playing == kNoSlot) {
            state.playingClip = ClipId();
            releaseClipVoices(state);
        }
    }
    if (state.queued >= 0) {
        state.queued = find(state.queued, state.queuedClip);
        if (state.queued == kNoSlot)
            state.queued = kNothingQueued;
    }
    // A next action set or taken off while the clip plays: it counts from the loop the clip is in now, or the launch
    // it picked is called off.
    const ClipPlayback* clip = tp.slot(state.playing);
    if (clip && clip->nextSpan > 0) {
        if (!std::isfinite(state.actionFrom)) {
            double loop = double(clip->loopLength());
            double played = playTick - state.launchTick;
            state.actionFrom =
                clip->looping && loop > 0 ? state.launchTick + std::floor(played / loop) * loop : state.launchTick;
            state.actionKept = false;
        }
    } else {
        state.actionFrom = NAN;
        if (state.queuedByAction) {
            state.queued = kNothingQueued;
            state.queuedByAction = false;
        }
    }
}

void Engine::seek(double tick) {
    wakeAll();
    // A take can't jump on the timeline: what comes after the jump is a take of its own.
    bool wasRecording = recordingOn;
    if (wasRecording)
        stopRecording();
    pendingSeekTo = NAN;
    songTick = std::max(0.0, tick);
    loopShift = 0;
    windowStart = songTick;
    // Notes of the old position stop; the arrangement picks up from the new one.
    for (size_t i = 0; i < trackCount; i++)
        if (followsArrangement(tracks[i]))
            releaseClipVoices(tracks[i]);
    seekAll();
    if (wasRecording)
        startRecording();
}

void Engine::seekInTime(double tick) {
    tick = std::max(0.0, tick);
    double q = snapshot ? double(snapshot->launchQuantize) : 0;
    double wait = playing && q > 0 ? waitForPhase(tick, q) : 0;
    if (wait <= 0) {
        seek(tick);
        return;
    }
    pendingSeekTo = tick;
    pendingSeekAt = playTick + wait;
}

double Engine::waitForPhase(double phase, double q) const {
    double wait = positiveMod(phase - songTick, q);
    // Rounding can leave a hair short of a whole step: that is "now", not a step later.
    return wait > q - 1e-6 ? 0 : wait;
}

void Engine::setPlayMode(PlayMode m) {
    // The module sets the mode on every sample, so only a change may wake the tracks.
    if (m == mode)
        return;
    wakeAll();
    mode = m;
    // A track sent back to the timeline in Clips mode: in Timeline mode every track is; back in Clips none is.
    for (size_t i = 0; i < trackCount; i++)
        tracks[i].onTimeline = false;
    for (size_t i = 0; i < trackCount; i++) {
        if (m == PlayMode::Arranger)
            backToArrangement(*snapshot->tracks[i], tracks[i]);
        else if (!tracks[i].overridden)
            releaseClipVoices(tracks[i]); // the arrangement goes quiet; launched clips play on
    }
    // Over to the clips with none launched: the picked scene comes in, on the launch line while playing.
    if (m == PlayMode::Launcher && snapshot && nothingLaunched())
        launch({LaunchEvent::Kind::Scene, 0, pickedScene, false, false});
}

bool Engine::nothingLaunched() const {
    for (size_t i = 0; i < trackCount; i++)
        if (tracks[i].playing != kNoSlot || tracks[i].queued != kNothingQueued || tracks[i].onTimeline)
            return false;
    return true;
}

void Engine::toTimeline(const TrackPlayback& tp, TrackState& state, double at) {
    backToArrangement(tp, state);
    state.onTimeline = mode == PlayMode::Launcher;
    // From the launch line itself, so a note right on it still plays.
    state.arrangementCursor = arrangementIndex(tp, songTickAt(at));
}

void Engine::queueTimeline(const TrackPlayback& tp, TrackState& state, bool immediate) {
    if (followsArrangement(state) && state.queued == kNothingQueued)
        return;
    double q = double(snapshot->launchQuantize);
    double wait = untilLaunchLine(q);
    if (!playing || immediate || wait <= 0) {
        toTimeline(tp, state, playTick);
        return;
    }
    state.queued = kBackToTimeline;
    state.queuedByAction = false;
    state.queuedClip = ClipId();
    state.queuedAt = playTick + wait;
    state.queuedClipTime = NAN;
}

void Engine::start() {
    if (playing)
        return;
    if (mode == PlayMode::Launcher && snapshot && nothingLaunched())
        launch({LaunchEvent::Kind::Scene, 0, pickedScene, true, false});
    play();
}

void Engine::backToArrangement(const TrackPlayback& tp, TrackState& state) {
    if (state.overridden || state.playing != kNoSlot)
        releaseClipVoices(state);
    if (state.playing != kNoSlot)
        pushCaptureStop(tp);
    state.playing = kNoSlot;
    state.playingClip = ClipId();
    state.queued = kNothingQueued;
    state.queuedByAction = false;
    state.actionFrom = NAN;
    state.overridden = false;
    seekTrack(tp, state);
}

void Engine::setCapture(CaptureQueue* queue, bool on) {
    captureQueue = queue;
    if (on && !capturing) {
        capturing = true;
        // Clips already playing are recorded from here.
        for (size_t i = 0; i < trackCount; i++)
            if (tracks[i].playing != kNoSlot)
                pushCapture(*snapshot->tracks[i], tracks[i], playTick);
    }
    capturing = on;
}

double Engine::songTickAt(double at) const {
    double t;
    if (at >= playTick)
        t = songTick + (at - playTick);
    else if (spanCount == 2 && at >= windowPlay + (spans[0][1] - spans[0][0]))
        t = spans[1][0] + (at - windowPlay - (spans[0][1] - spans[0][0]));
    else
        t = spans[0][0] + (at - windowPlay);
    if (loopOn && snapshot && snapshot->loopEnd > snapshot->loopStart && t >= double(snapshot->loopEnd))
        t = double(snapshot->loopStart) + (t - double(snapshot->loopEnd));
    return t;
}

double Engine::clipTimeAt(const TrackPlayback& tp, const TrackState& state, double at) const {
    const ClipPlayback* clip = tp.slot(state.playing);
    if (!clip)
        return 0;
    double a = at - state.launchTick;
    if (clip->looping)
        return double(clip->loopStart) + positiveMod(a, double(clip->loopLength()));
    return double(clip->loopStart) + a;
}

void Engine::pushCapture(const TrackPlayback& tp, const TrackState& state, double at) {
    if (!capturing || !captureQueue)
        return;
    CaptureEvent e;
    e.track = tp.id.value;
    e.songTick = songTickAt(at);
    if (state.playing >= 0) {
        e.clip = tp.slotClips[size_t(state.playing)].value;
        e.clipTick = clipTimeAt(tp, state, at);
    }
    captureQueue->push(e);
}

void Engine::pushCaptureStop(const TrackPlayback& tp) {
    if (!capturing || !captureQueue)
        return;
    CaptureEvent e;
    e.track = tp.id.value;
    e.songTick = songTick;
    captureQueue->push(e);
}

void Engine::releaseAll(TrackState& state) {
    for (int runtime : {state.chain, state.ownChain})
        if (runtime >= 0)
            (*chains)[size_t(runtime)].chain.clear();
    clearPending(state);
    state.voices.releaseAll();
    state.drums.releaseAll();
    state.glide.fill(VoiceGlide());
    state.glidingVoices = 0;
    holdDrumCurves(state);
    state.audition.fill(-1);
    state.auditions = 0;
}

void Engine::renumberReaders(TrackState& state) {
    // Playheads are numbered by their place: one added or removed before another renumbers it, and what it sounds
    // follows it by its ID (so turning another off never stops its notes).
    std::array<uint8_t, playheads::kMaxPlayheads + 1> now{};
    std::array<uint64_t, playheads::kMaxPlayheads> ids{};
    if (const ChainPlayback* reader = state.readInfo())
        for (size_t k = 0; k < reader->playheads.size() && k < ids.size(); k++)
            ids[k] = reader->playheads[k].id;
    for (size_t old = 0; old < state.readerIds.size(); old++)
        for (size_t k = 0; k < ids.size() && state.readerIds[old] != 0; k++)
            if (ids[k] == state.readerIds[old])
                now[old + 1] = uint8_t(k + 1);
    for (uint8_t& r : state.voiceReader)
        r = r <= playheads::kMaxPlayheads ? now[r] : 0;
    for (uint8_t& r : state.laneReader)
        r = r <= playheads::kMaxPlayheads ? now[r] : 0;
    state.readerIds = ids;
}

void Engine::silencePlayhead(TrackState& state, uint8_t lane) {
    if (lane == 0)
        return;
    int kept = 0;
    for (int i = 0; i < state.pendingCount; i++)
        if (state.pending[size_t(i)].lane != lane)
            state.pending[size_t(kept++)] = state.pending[size_t(i)];
    state.pendingCount = kept;
    for (int runtime : {state.chain, state.ownChain})
        if (runtime >= 0)
            (*chains)[size_t(runtime)].chain.dropLane(lane);
    for (int v = 0; v < kMaxTrackVoices; v++) {
        if (state.voiceReader[size_t(v)] != lane)
            continue;
        state.voiceReader[size_t(v)] = 0;
        if (state.audition[size_t(v)] < 0 && state.voices.voice(v).held) {
            state.voices.release(v);
            setVoiceCurves(state, v, nullptr);
        }
    }
    for (int l = 0; l < kMaxDrumLanes; l++)
        if (state.laneReader[size_t(l)] == lane) {
            state.laneReader[size_t(l)] = 0;
            state.drums.cut(l); // a retrigger waiting to rise goes too
        }
}

void Engine::endAudition(TrackState& state, int voice) {
    state.audition[size_t(voice)] = -1;
    state.auditions--;
}

void Engine::moveVoiceState(TrackState& state, const std::array<int8_t, kMaxTrackVoices>& moved) {
    for (int v = 0; v < kMaxTrackVoices; v++)
        if (moved[size_t(v)] < 0 && state.audition[size_t(v)] >= 0)
            endAudition(state, v);
    auto move = [&](auto& list, auto empty) {
        auto old = list;
        list.fill(empty);
        for (int v = 0; v < kMaxTrackVoices; v++)
            if (moved[size_t(v)] >= 0)
                list[size_t(moved[size_t(v)])] = old[size_t(v)];
    };
    move(state.audition, int32_t(-1));
    move(state.voiceExtras, static_cast<const NoteExtras*>(nullptr));
    move(state.voiceStart, 0.0);
    move(state.voiceLength, 0.0);
    move(state.voiceScale, 1.0);
    move(state.voicePart, uint8_t(0));
    move(state.voiceReader, uint8_t(0));
    move(state.voiceClip, uint64_t(0));
    move(state.voiceNote, uint64_t(0));
    move(state.liveBend, 0.f);
    move(state.liveTimbre, 0.f);
    move(state.livePress, 0.f);
    move(state.glide, VoiceGlide());
    state.glidingVoices =
        int(std::count_if(state.glide.begin(), state.glide.end(), [](const VoiceGlide& g) { return g.any(); }));
    for (int v = 0; v < kMaxTrackVoices; v++)
        markCurves(state, v);
}

void Engine::advanceAuditions(TrackState& state) {
    for (int v = 0; v < kMaxTrackVoices; v++) {
        int32_t& left = state.audition[size_t(v)];
        if (left > 0 && --left == 0) {
            state.voices.release(v);
            endAudition(state, v);
        }
    }
}

void Engine::audition(const AuditionEvent& event) {
    wakeAll();
    for (size_t i = 0; i < trackCount; i++) {
        TrackState& state = tracks[i];
        if (state.id.value != event.track)
            continue;
        const TrackPlayback& tp = *snapshot->tracks[i];
        if (tp.drum) {
            // A drum lane plays its trigger or gate by itself; only a held "note length" gate waits for the
            // note-off, which drops it low.
            if (event.on) {
                chain::ChainNote n;
                n.start = playTick;
                n.end = event.seconds > 0 ? playTick + event.seconds * bpm * kPpq / 60.0
                                          : std::numeric_limits<double>::infinity();
                n.pitch = event.pitch;
                n.velocity = event.velocity;
                hitDrum(tp, state, n);
            } else {
                releaseDrum(tp, state, event.pitch);
            }
            return;
        }
        if (event.on) {
            constexpr double kInf = std::numeric_limits<double>::infinity();
            // On one voice, a key pressed while another is held plays legato, as in sound(): a track with no
            // devices plays live keys here, and they must not retrigger either (issue #12).
            int v = -1;
            if ((event.id & chain::kLiveNote) && state.voices.sizeFor(0) == 1) {
                int held = state.voices.continued(event.pitch, 0, freeTick, 1e-6);
                if (held >= 0 && (state.voices.voice(held).id & chain::kLiveNote))
                    v = held;
            }
            if (v >= 0)
                state.voices.takeOver(v, event.pitch, event.velocity, 0.5f, kInf, event.id, freeTick);
            else
                v = state.voices.noteOn(event.pitch, event.velocity, 0.5f, kInf, event.id, 0, freeTick);
            clearLiveVoice(state, v);
            if (state.audition[size_t(v)] < 0)
                state.auditions++;
            state.audition[size_t(v)] = event.seconds > 0 ? std::max(1, int(event.seconds * sampleRate)) : 0;
        } else {
            for (int v = 0; v < state.voices.polyphony(); v++) {
                if (state.audition[size_t(v)] >= 0 && state.voices.voice(v).pitch == event.pitch) {
                    state.voices.release(v);
                    endAudition(state, v);
                }
            }
        }
        return;
    }
}

// ---- Recording ----------------------------------------------------------------------------------------------

void Engine::toggleRecord(int countInBars) {
    if (recordingOn || countInLength > 0) {
        stopRecording();
        countInLength = 0;
        return;
    }
    if (playing) {
        startRecording();
        return;
    }
    if (countInBars > 0) {
        TimeSig ts = snapshot ? snapshot->timeSig : TimeSig();
        countInLength = double(countInBars * ticksPerBar(ts));
        countInPos = 0;
        return;
    }
    play();
    startRecording();
}

void Engine::startRecording() {
    recordingOn = true;
    RecordEvent e;
    e.kind = RecordEvent::Kind::PunchIn;
    pushRecord(e);
}

void Engine::stopRecording() {
    if (!recordingOn)
        return;
    RecordEvent e;
    e.kind = RecordEvent::Kind::PunchOut;
    pushRecord(e);
    recordingOn = false;
}

void Engine::pushRecord(RecordEvent e) {
    if (!recordQueue)
        return;
    e.recording = recordingOn;
    e.playing = playing;
    e.playTick = playTick;
    e.songTick = songTick;
    e.freeTick = freeTick;
    recordQueue->push(e);
}

bool Engine::takesInput(const TrackPlayback& track, LiveSource source, int channel) {
    // Armed tracks take the input to record it; a track listening to the external inputs takes it always.
    if (!track.armed && track.listen != ListenSource::External)
        return false;
    if (!track.armed && source == LiveSource::Keyboard)
        return false; // the computer keyboard plays the armed tracks only
    // Playing the computer keyboard is meant for the armed tracks, whatever their input is set to.
    if (source == LiveSource::Keyboard)
        return true;
    switch (track.input) {
    case RecordInput::Cv:
        return source == LiveSource::Cv;
    case RecordInput::Midi:
        return source == LiveSource::Midi && (track.midiChannel == 0 || track.midiChannel == channel + 1);
    case RecordInput::Any:
    default:
        return source == LiveSource::Cv || track.midiChannel == 0 || track.midiChannel == channel + 1;
    }
}

void Engine::liveNote(const LiveNote& note) {
    wakeAll();
    if (!snapshot || note.pitch < 0)
        return;
    size_t src = size_t(note.source);
    size_t ch = note.channel & 15;
    size_t in = size_t(note.pitch) & 127;
    int part = note.partChannel >= 0 ? note.partChannel & 15 : int(ch);
    uint64_t& routed = liveTracks[src][ch][in];
    if (note.on) {
        if (routed != 0) // the same key again without a release: end the old note first
            liveNote(LiveNote{note.source, note.channel, note.pitch, 0, false, note.partChannel});
        livePitch[src][ch][in] = int8_t(liveToKey ? snapshot->key.snap(note.pitch) : note.pitch);
        for (size_t i = 0; i < trackCount; i++) {
            const TrackPlayback& tp = *snapshot->tracks[i];
            if (tp.busSlot >= 0 && takesInput(tp, note.source, part))
                routed |= uint64_t(1) << tp.busSlot;
        }
    }
    int8_t pitch = livePitch[src][ch][in];

    // The channel a recorded or forwarded note keeps: MIDI's own; CV's poly channels are voices, not parts.
    uint8_t noteChannel = note.source == LiveSource::Midi ? uint8_t(std::clamp(part + 1, 1, 16)) : 1;
    RecordEvent e;
    e.pitch = pitch;
    e.inPitch = note.pitch;
    e.velocity = note.velocity;
    e.channel = noteChannel;
    e.on = note.on;
    pushRecord(e); // the capture buffer's copy
    for (size_t i = 0; i < trackCount && routed != 0; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        if (tp.busSlot < 0 || !(routed >> tp.busSlot & 1))
            continue;
        TrackState& state = tracks[i];
        // Drum tracks play the incoming note as is: it picks the lane.
        int8_t played = tp.drum ? note.pitch : pitch;
        uint32_t id = liveId(src, ch, in);
        // Armed, monitoring decides; a track that listens without being armed always plays what comes in.
        bool hear = hearsInput(tp);
        bool listened = tp.busSlot >= 0 && tp.busSlot < kMaxTracks && hasListeners(tp);
        if (hear) {
            if (note.on && (chainActive(state) || listened)) {
                chain::ChainNote n;
                n.start = n.origin = freeTick;
                n.pitch = played;
                n.velocity = note.velocity;
                n.channel = noteChannel;
                n.id = id;
                deliver(tp, state, n);
            } else if (note.on) {
                audition({tp.id.value, played, note.velocity, 0, true, id});
            } else {
                // Whichever way the key went in (the chain may have come or gone since), it ends both ways.
                if (state.chainInfo)
                    for (int slot : state.chainInfo->modulatorSlots)
                        mods::releaseNote((*modStates)[size_t(slot)]);
                endInput(tp, state, id);
                audition({tp.id.value, played, note.velocity, 0, false});
            }
        }
        if (!recordingOn || !tp.armed)
            continue;
        RecordEvent r = e;
        r.pitch = tp.drum ? note.pitch : pitch;
        pushTrackRecord(tp, state, r);
    }
    if (!note.on)
        routed = 0;
}

void Engine::liveValue(const LiveValue& lv) {
    wakeAll();
    if (!snapshot)
        return;
    size_t src = size_t(lv.source);
    size_t ch = lv.channel & 15;
    int part = lv.partChannel >= 0 ? lv.partChannel & 15 : int(ch);
    RecordEvent e;
    e.channel = uint8_t(part + 1);
    e.value = lv.value;
    if (!lv.perNote) {
        e.kind = RecordEvent::Kind::ChannelValue;
        e.control = lv.control;
        bool bend = lv.control.kind == MidiControl::Kind::PitchBend;
        // Lanes keep 0..1; pitch bend comes in as -1..1 around the middle.
        e.value = bend ? (lv.value + 1) / 2 : lv.value;
        pushRecord(e); // the capture buffer's copy
        for (size_t i = 0; i < trackCount; i++) {
            const TrackPlayback& tp = *snapshot->tracks[i];
            if (tp.busSlot < 0 || !takesInput(tp, lv.source, part))
                continue;
            TrackState& state = tracks[i];
            auto volts = [&](const TrackPlayback::LiveControl& c) { return c.low + e.value * (c.high - c.low); };
            switch (lv.control.kind) {
            case MidiControl::Kind::PitchBend:
                state.liveChannelBend = volts(tp.bendLive);
                break;
            case MidiControl::Kind::Pressure:
                state.liveChannelPress = e.value * 10.f;
                break;
            case MidiControl::Kind::Cc: {
                size_t cc = lv.control.cc & 127;
                TrackPlayback::LiveControl c = tp.ccLive[cc];
                if (c.output < 0 && newControlLanes && !isSetupControl(lv.control)) {
                    if (state.liveCcOutput[cc] < 0 && state.liveCcCount < tp.freeAutoCount)
                        state.liveCcOutput[cc] = tp.freeAuto[size_t(state.liveCcCount++)];
                    c.output = state.liveCcOutput[cc];
                }
                if (c.output >= 0) {
                    state.liveAuto[size_t(c.output)] = volts(c);
                    state.liveAutoMask |= uint8_t(1u << c.output);
                }
                break;
            }
            case MidiControl::Kind::None:
                break;
            }
            state.autoChanges++;
            if (recordingOn && tp.armed)
                pushTrackRecord(tp, state, e);
        }
        return;
    }
    e.kind = RecordEvent::Kind::NoteValue;
    e.curve = lv.curve;
    size_t first = lv.pitch < 0 ? 0 : size_t(lv.pitch & 127);
    size_t last = lv.pitch < 0 ? 127 : first;
    for (size_t in = first; in <= last; in++) {
        uint64_t routed = liveTracks[src][ch][in];
        if (routed == 0)
            continue;
        uint32_t id = liveId(src, ch, in);
        e.pitch = livePitch[src][ch][in];
        pushRecord(e); // the capture buffer's copy
        for (size_t i = 0; i < trackCount; i++) {
            const TrackPlayback& tp = *snapshot->tracks[i];
            if (tp.busSlot < 0 || !(routed >> tp.busSlot & 1) || tp.drum)
                continue;
            TrackState& state = tracks[i];
            int v = state.voices.find(id);
            if (v >= 0) {
                std::array<float, kMaxTrackVoices>& target = lv.curve == NoteCurve::Pitch    ? state.liveBend
                                                             : lv.curve == NoteCurve::Timbre ? state.liveTimbre
                                                                                             : state.livePress;
                target[size_t(v)] = lv.value;
                state.autoChanges++;
            }
            if (recordingOn && tp.armed)
                pushTrackRecord(tp, state, e);
        }
    }
}

void Engine::pushTrackRecord(const TrackPlayback& tp, const TrackState& state, RecordEvent e) {
    e.track = tp.id.value;
    if (tp.slot(state.playing)) {
        e.slot = state.playing;
        e.clipStart = state.launchTick;
        e.clipTick = clipTimeAt(tp, state, playTick);
    }
    pushRecord(e);
}

void Engine::stop() {
    wakeAll();
    countInLength = 0;
    if (playing)
        for (size_t i = 0; i < trackCount; i++)
            if (tracks[i].playing != kNoSlot)
                pushCaptureStop(*snapshot->tracks[i]);
    playing = false;
    // After `playing` drops, so the recorder knows the take ended with the transport (its clip shouldn't play on).
    stopRecording();
    applyQueued();
    if (std::isfinite(pendingSeekTo))
        seek(pendingSeekTo);
    for (TrackState& t : tracks) {
        releaseAll(t);
        t.voices.forgetUse(); // each playhead channel sends one voice again until it needs more
    }
    // Their chains went quiet: no Pattern step plays now (a key played while stopped reports again).
    for (std::atomic<int64_t>& step : liveArpSteps)
        step.store(-1, std::memory_order_relaxed);
}

void Engine::reset() {
    wakeAll();
    bool wasRecording = recordingOn;
    if (wasRecording)
        stopRecording();
    songTick = (loopOn && snapshot) ? double(snapshot->loopStart) : 0.0;
    loopShift = 0;
    playTick = 0;
    pendingSeekTo = NAN;
    applyQueued();
    for (TrackState& t : tracks) {
        t.launchTick = 0;
        if (std::isfinite(t.actionFrom))
            t.actionFrom = 0;
        releaseAll(t);
    }
    for (std::atomic<int64_t>& step : liveArpSteps)
        step.store(-1, std::memory_order_relaxed);
    seekAll();
    resetPending = true;
    if (wasRecording)
        startRecording();
}

void Engine::applyQueued() {
    for (size_t i = 0; i < trackCount; i++)
        if (tracks[i].queued != kNothingQueued)
            switchQueued(*snapshot->tracks[i], tracks[i], playTick);
    if (pendingTempo > 0)
        pendingTempoAt = playTick;
}

void Engine::releaseClipVoices(TrackState& state) {
    // Live notes in the chain lose what the devices held for them; their key release still ends them.
    for (int runtime : {state.chain, state.ownChain})
        if (runtime >= 0)
            (*chains)[size_t(runtime)].chain.clear();
    rewindPlayheads(state);
    state.pendingCount = 0;
    state.drums.releaseAll();
    for (int v = 0; v < state.voices.polyphony(); v++)
        if (state.audition[size_t(v)] < 0)
            state.voices.cut(v);
}

void Engine::launch(const LaunchEvent& e) {
    wakeAll();
    if (!snapshot)
        return;
    bool startsSomething = false;
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        TrackState& state = tracks[i];
        switch (e.kind) {
        case LaunchEvent::Kind::Slot:
            if (state.id.value == e.track && (std::isfinite(e.at) || std::isfinite(e.clipTime))) {
                // In time with an earlier start: pick up the clip where it would be by now. Or from a chosen point.
                if (const ClipPlayback* clip = tp.slot(e.index)) {
                    if (std::isfinite(e.clipTime) && playing && !e.immediate) {
                        // A click on the clip's ruler waits for its place in the launch grid, as the song's does.
                        double q = double(clip->launchQuantize >= 0 ? clip->launchQuantize : snapshot->launchQuantize);
                        double wait = q > 0 ? waitForPhase(e.clipTime - double(clip->loopStart), q) : 0;
                        if (wait > 0) {
                            state.queued = e.index;
                            state.queuedByAction = false;
                            state.queuedClip = tp.slotClips[size_t(e.index)];
                            state.queuedAt = playTick + wait;
                            state.queuedClipTime = e.clipTime;
                            break;
                        }
                    }
                    double at = std::isfinite(e.clipTime) ? playTick - (e.clipTime - double(clip->loopStart)) : e.at;
                    releaseClipVoices(state);
                    switchTo(tp, state, e.index, at);
                    seekTrack(tp, state);
                    startsSomething |= std::isfinite(e.clipTime) && e.start; // a seek with play starts
                }
            } else if (state.id.value == e.track) {
                queueLaunch(tp, state, e.index, e.immediate);
                startsSomething |= tp.slot(e.index) != nullptr;
            }
            break;
        case LaunchEvent::Kind::StopTrack:
            if (state.id.value == e.track)
                queueLaunch(tp, state, kNoSlot, e.immediate);
            break;
        case LaunchEvent::Kind::Scene:
            if (e.index >= 0 && size_t(e.index) < tp.keepsPlaying.size() && tp.keepsPlaying[size_t(e.index)])
                break; // an empty slot without a stop button leaves the track as it is
            queueLaunch(tp, state, e.index, e.immediate);
            startsSomething |= tp.slot(e.index) != nullptr;
            break;
        case LaunchEvent::Kind::StopAll:
            // Only launched clips: tracks playing the arrangement carry on.
            if (state.playing != kNoSlot)
                queueLaunch(tp, state, kNoSlot, e.immediate);
            break;
        case LaunchEvent::Kind::BackToArrangement:
            if (e.track == 0 || state.id.value == e.track)
                queueTimeline(tp, state, e.immediate);
            break;
        case LaunchEvent::Kind::Reset:
            backToArrangement(tp, state);
            state.onTimeline = false;
            break;
        }
    }
    if (e.kind == LaunchEvent::Kind::Scene && e.index >= 0 && e.index < int(snapshot->sceneTempos.size())) {
        if (const std::optional<double>& bpm = snapshot->sceneTempos[size_t(e.index)]) {
            pendingTempo = *bpm;
            pendingTempoAt = playTick;
            // The tempo changes with the scene's clips, so it waits for the same quantize line.
            double q = double(snapshot->launchQuantize);
            if (playing && !e.immediate && q > 0)
                pendingTempoAt = playTick + untilLaunchLine(q);
        }
    }
    if (e.start && startsSomething && !playing)
        play();
}

void Engine::queueLaunch(const TrackPlayback& tp, TrackState& state, int slot, bool immediate) {
    const ClipPlayback* clip = tp.slot(slot);
    if (!clip)
        slot = kNoSlot;
    // Stopping a silent track does nothing; stopping one that plays the arrangement takes it over.
    if (slot == kNoSlot && state.playing == kNoSlot && !followsArrangement(state)) {
        state.queued = kNothingQueued;
        return;
    }
    double q = double(clip && clip->launchQuantize >= 0 ? clip->launchQuantize : snapshot->launchQuantize);
    double wait = untilLaunchLine(q);
    if (!playing || immediate || wait <= 0) {
        switchTo(tp, state, slot, playTick);
        return;
    }
    state.queued = slot;
    state.queuedByAction = false;
    state.queuedClip = slot >= 0 ? tp.slotClips[size_t(slot)] : ClipId();
    state.queuedAt = playTick + wait;
    state.queuedClipTime = NAN;
}

void Engine::switchQueued(const TrackPlayback& tp, TrackState& state, double at) {
    if (state.queued == kBackToTimeline) {
        toTimeline(tp, state, at);
        return;
    }
    double clipTime = state.queuedClipTime;
    int slot = state.queued;
    const ClipPlayback* clip = tp.slot(slot);
    if (!std::isfinite(clipTime) || !clip) {
        switchTo(tp, state, slot, at);
        return;
    }
    switchTo(tp, state, slot, at - (clipTime - double(clip->loopStart)));
    seekTrackAt(tp, state, at);
}

void Engine::switchTo(const TrackPlayback& tp, TrackState& state, int slot, double at) {
    releaseClipVoices(state);
    state.onTimeline = false;
    state.queuedClipTime = NAN;
    ClipId before = state.playingClip;
    state.playing = tp.slot(slot) ? slot : kNoSlot;
    state.playingClip = state.playing >= 0 ? tp.slotClips[size_t(slot)] : ClipId();
    if (before.valid() && before != state.playingClip)
        state.previousClip = before;
    const ClipPlayback* launched = tp.slot(state.playing);
    useOwnChain(state, launched ? launched->ownChain : 0);
    state.actionFrom = launched && launched->nextSpan > 0 ? at : NAN;
    state.actionKept = false;
    state.queued = kNothingQueued;
    state.queuedByAction = false;
    state.launchTick = at;
    state.cursor = 0;
    state.overridden = true;
    pushCapture(tp, state, at);
}

void Engine::setNextActions(bool on) {
    if (on == nextActionsOn)
        return;
    nextActionsOn = on;
    wakeAll();
    if (on || !snapshot)
        return;
    for (size_t i = 0; i < trackCount; i++) {
        TrackState& state = tracks[i];
        if (state.queuedByAction) {
            state.queued = kNothingQueued;
            state.queuedByAction = false;
        }
    }
}

double Engine::nextActionDue(const TrackPlayback& tp, const TrackState& state) const {
    const ClipPlayback* clip = tp.slot(state.playing);
    if (!clip || clip->nextSpan <= 0 || !std::isfinite(state.actionFrom) || state.queued != kNothingQueued)
        return INFINITY;
    double span = double(clip->nextSpan);
    if (!nextActionsOn || state.actionKept)
        return state.actionFrom + span; // only the count starts over, at its end
    // Picked one launch line before it happens, so the clip that comes next blinks as a launch does.
    double q = double(clip->launchQuantize >= 0 ? clip->launchQuantize : snapshot->launchQuantize);
    return state.actionFrom + span - std::min(q, span);
}

double Engine::drawAction() {
    uint64_t z = ++actionDraws * 0x9E3779B97F4A7C15ull + uint64_t(roll) * 0xD1B54A32D192ED03ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) * (1.0 / 9007199254740992.0);
}

void Engine::decideNextAction(const TrackPlayback& tp, TrackState& state, double curPlay) {
    double due = nextActionDue(tp, state);
    if (curPlay < due)
        return;
    const ClipPlayback& clip = *tp.slot(state.playing);
    double span = double(clip.nextSpan);
    if (!nextActionsOn || state.actionKept) {
        // The count ends with the clip playing on (held clips count on the same way), and the next one starts.
        state.actionFrom += span * std::floor((curPlay - state.actionFrom) / span);
        state.actionKept = false;
        if (!nextActionsOn || curPlay < nextActionDue(tp, state))
            return;
    }
    double fire = state.actionFrom + span;
    NextAction action = rollNextAction(clip.next, drawAction());
    int previous = kNoSlot;
    if (state.previousClip.valid())
        for (size_t j = 0; j < tp.slotClips.size(); j++)
            if (tp.slotClips[j] == state.previousClip && tp.slot(int(j))) {
                previous = int(j);
                break;
            }
    NextActionTarget target = pickNextAction(action, clip.next.scope, tp.filled, state.playing, previous, drawAction());
    if (target.kind == NextActionTarget::Kind::Keep) {
        state.actionKept = true;
        return;
    }
    int slot = target.kind == NextActionTarget::Kind::Timeline                         ? kBackToTimeline
               : target.kind == NextActionTarget::Kind::Launch && tp.slot(target.slot) ? target.slot
                                                                                       : kNoSlot;
    state.queued = slot;
    state.queuedByAction = true;
    state.queuedClip = slot >= 0 ? tp.slotClips[size_t(slot)] : ClipId();
    state.queuedAt = fire;
    state.queuedClipTime = NAN;
}

double Engine::clipPosition(size_t i) const {
    const TrackState& state = tracks[i];
    const ClipPlayback* clip = i < trackCount ? snapshot->tracks[i]->slot(state.playing) : nullptr;
    if (!clip)
        return NAN;
    double a = playTick - state.launchTick;
    if (clip->looping)
        return double(clip->loopStart) + positiveMod(a, double(clip->loopLength()));
    return a < double(clip->loopLength()) ? double(clip->loopStart) + a : NAN;
}

void Engine::process(TrackFrame* frames, TransportEvents& events) {
    events = TransportEvents();
    events.reset = resetPending;
    resetPending = false;
    double step = stepOverride >= 0 ? stepOverride : ticksPerSample;
    stepOverride = -1;
    freeTick += step;

    if (countInLength > 0) {
        // The count-in clicks its own bars, then the song starts recording where it stands.
        TimeSig ts = snapshot ? snapshot->timeSig : TimeSig();
        double prev = countInPos;
        countInPos += step;
        events.bar |= crossesMultiple(prev, countInPos, double(ticksPerBar(ts)));
        events.beat |= crossesMultiple(prev, countInPos, double(ticksPerBeat(ts)));
        if (countInPos >= countInLength) {
            countInLength = 0;
            play();
            startRecording();
        }
    }

    // Modulation runs at control rate, before the notes of this sample read the knobs it sets.
    uint64_t sample = sampleCount++;
    clockAt = sample;
    bool forced = controlNow;
    bool controlTick = (sample & (kControlBlock - 1)) == 0 || controlNow;
    controlNow = false;
    if (controlTick) {
        if (tempoFromLane() || bpm != knobBpm)
            updateTempo();
        advanceKnobLanes();
        // Settled while stopped, with no modulator sending CV out, modulators only feed the strip's live graphs
        // and the knobs live notes would read (a live note wakes everything): an eighth of the rate does.
        bool slowMods = !playing && quietTicks >= kSettleTicks && !anyCvOut;
        if (!slowMods || (sample & (8 * kControlBlock - 1)) == 0) {
            advanceModulation();
            skippedMods = 0;
        } else {
            skippedMods++;
        }
        quietTicks = playing || forced ? 0 : std::min(quietTicks + 1, kSettleTicks);
    }
    bool settled = !playing && quietTicks >= kSettleTicks;

    if (playing && std::isfinite(pendingSeekTo) && playTick >= pendingSeekAt - 1e-9)
        seek(pendingSeekTo);
    if (playing) {
        double prevPlay = playTick;
        windowPlay = prevPlay;
        playTick += step;
        advanceSong(step, events);
        // The sample the song loop wraps on wakes every track: that is where a track's place in the timeline jumps
        // back to the loop start. A track asleep through it (its wake time rounds a hair late, as play and song
        // ticks drift apart over a long session) would skip the notes at the loop start for a whole pass.
        bool wrapped = spanCount == 2;
        if (wrapped)
            roll++; // a new pass of the song loop rolls again for what is on "New every play"
        if (wrapped && playTick > windowPlay + (spans[0][1] - spans[0][0])) {
            // The loop starts over: notes still sounding on the arrangement stop (notes started inside the loop
            // already end at its end; this catches the rest). When the wrap falls exactly on this sample's end, they
            // still sound until then. Every track stops them before any plays the loop start: done track by track, a
            // listening track scheduled after its source would cut the loop start notes the source just handed it.
            for (size_t i = 0; i < trackCount; i++) {
                if (!followsArrangement(tracks[i]) || !runs(*snapshot->tracks[i]))
                    continue;
                catchUp(i, sample);
                releaseClipVoices(tracks[i]);
            }
        }
        if (wrapped || playTick >= earliestWake) {
            for (size_t i = 0; i < trackCount; i++) {
                if (!wrapped && playTick < wakeAt[i])
                    continue; // most tracks have nothing due on most samples
                catchUp(i, sample);
                scheduleTrackNow(*snapshot->tracks[i], tracks[i], prevPlay, playTick);
                wakeAt[i] = nextWake(*snapshot->tracks[i], tracks[i], playTick);
                idleUntil[i] = 0; // its outputs may have changed
                earliestIdleEnd = 0;
            }
            // Over all of them again: a track can wake another it feeds, one already passed in this loop.
            earliestWake = INFINITY;
            for (size_t i = 0; i < trackCount; i++)
                earliestWake = std::min(earliestWake, wakeAt[i]);
        }
        if (events.loop && capturing)
            captureLoopWrap();
        if (events.loop && recordingOn) {
            RecordEvent e;
            e.kind = RecordEvent::Kind::LoopWrap;
            pushRecord(e);
        }
    } else if (controlTick || sample >= earliestIdleEnd) {
        // Stopped: live notes still go through the chains, and the notes they made still end. While every track is
        // idle (earliestIdleEnd; a live note or any change wakes them all) there is nothing to visit.
        for (size_t i = 0; i < trackCount; i++) {
            if (sample < idleUntil[i] && (!controlTick || idleUntil[i] == kAsleep))
                continue; // no chain message or note end is due (idleUntilControl), or it sleeps until woken
            catchUp(i, sample);
            TrackState& state = tracks[i];
            if (chainDue(state) < freeTick)
                runChain(*snapshot->tracks[i], state, freeTick);
            if (state.voices.earliestEnd() < freeTick)
                state.voices.releaseEndedBefore(freeTick);
        }
    }
    if (pendingTempo > 0 && pendingTempoAt <= playTick) {
        events.tempo = pendingTempo;
        setTempo(pendingTempo);
        pendingTempo = 0;
    }
    events.running = playing;
    // Judged at the start of the sample's window, the same rule note-ons follow, so clock edges and notes line up.
    events.clock = playing && positiveMod(windowStart, double(clockDivision)) < clockDivision * 0.5;

    if (clearUnused > 0) {
        clearUnused--;
        for (int s = 0; s < kMaxTracks; s++) {
            if (!slotUsed[s]) {
                frames[s].trackId = 0;
                frames[s].channels = 0;
                frames[s].autoChannels = 0;
            }
        }
    }
    if (frames != buffers[0] && frames != buffers[1])
        buffers[buffers[0] ? 1 : 0] = frames; // a bus seen for the first time
    size_t parity = frames == buffers[1] ? 1 : 0;

    // Automation runs at control rate too: CV curves don't need every sample, and it is the costliest part.
    bool anyAwake = controlTick || sample >= earliestIdleEnd;
    for (size_t i = 0; anyAwake && i < trackCount; i++) {
        if (sample < idleUntil[i] && (!controlTick || idleUntil[i] == kAsleep))
            continue; // its outputs can't change before the next control tick, or it sleeps until woken
        catchUp(i, sample);
        TrackState& state = tracks[i];
        // The track's playback data is only looked at when there is work: a control tick or a changed frame.
        if (controlTick)
            advanceAutomation(*snapshot->tracks[i], state);
        if (controlTick)
            advanceCurves(state);
        // Read before the drum curves move on: a curve that ends on this sample still writes its last value.
        bool curved = state.curvedLanes > 0;
        if (state.curvedLanes > 0)
            advanceDrumCurves(state);
        if (state.busSlot >= 0) {
            uint64_t version = state.outputVersion(frameEpoch);
            if (curved || state.written[parity] != version) {
                writeFrame(*snapshot->tracks[i], state, frames[state.busSlot]);
                state.written[parity] = version;
            } else if (state.bendingVoices != 0 || state.glidingVoices > 0) {
                writePitch(*snapshot->tracks[i], state, frames[state.busSlot]);
            }
        }
        // The activity lights only need control rate too.
        if (controlTick) {
            uint64_t bit = uint64_t(1) << i;
            activeMask = (state.voices.anyGate() || state.drums.anyGate()) ? activeMask | bit : activeMask & ~bit;
        }
        if (state.auditions > 0)
            advanceAuditions(state);
        state.voices.advance();
        state.drums.advance();
        clockOf[i] = sample + 1;
        if (!idleUntilControl(state, sample))
            idleUntil[i] = 0;
        else if (settled && !movesWhileStopped(state))
            idleUntil[i] = kAsleep;
        else
            idleUntil[i] = (sample | (kControlBlock - 1)) + 1;
    }
    if (anyAwake) {
        earliestIdleEnd = ~uint64_t(0);
        for (size_t i = 0; i < trackCount; i++)
            earliestIdleEnd = std::min(earliestIdleEnd, idleUntil[i]);
    }
    clockAt = sample + 1; // events until the next process() happen at the next sample
}

bool Engine::movesWhileStopped(const TrackState& state) const {
    return state.chainInfo && !state.chainInfo->autoRoutes.empty();
}

bool Engine::idleUntilControl(const TrackState& state, uint64_t sample) const {
    uint64_t next = (sample | (kControlBlock - 1)) + 1;
    if (state.bendingVoices != 0 || state.glidingVoices > 0 || state.curvedLanes > 0 || state.auditions > 0 ||
        state.drums.counting() || !state.voices.quietFor(int64_t(next - sample)))
        return false; // something counts down or moves on every sample
    // Both bus buffers must hold the current outputs, or the skipped samples would publish an older one.
    uint64_t version = state.outputVersion(frameEpoch);
    if (state.busSlot >= 0 && (state.written[0] != version || state.written[1] != version))
        return false;
    // Playing, scheduling wakes the track for anything due. Stopped, nothing does: only idle without work in flight.
    if (!playing && (state.voices.anyEnding() || std::isfinite(chainDue(state))))
        return false;
    return true;
}

void Engine::advanceSong(double dt, TransportEvents& events) {
    double prev = songTick;
    double cur = prev + dt;

    // At most two spans: before and after a loop wrap.
    spans[0][0] = prev;
    spans[0][1] = cur;
    spans[1][0] = spans[1][1] = 0;
    spanCount = 1;
    if (loopOn && snapshot) {
        double loopStart = double(snapshot->loopStart);
        double loopEnd = double(snapshot->loopEnd);
        if (loopEnd > loopStart && prev < loopEnd && cur >= loopEnd) {
            cur = loopStart + (cur - loopEnd);
            loopShift += loopEnd - loopStart;
            spans[0][1] = loopEnd;
            spans[1][0] = loopStart;
            spans[1][1] = cur;
            spanCount = 2;
            events.loop = true;
        }
    }
    songTick = cur;
    // After a wrap the window continues from the loop start, unless that part of the window is still empty.
    windowStart = (spanCount == 2 && spans[1][1] > spans[1][0]) ? spans[1][0] : spans[0][0];

    if (snapshot && snapshot->meter.changes()) {
        const Meter& m = snapshot->meter;
        for (int i = 0; i < spanCount; i++) {
            Tick from = Tick(std::ceil(spans[i][0]));
            events.bar |= double(m.barLineAtOrAfter(from)) < spans[i][1];
            events.beat |= double(m.beatLineAtOrAfter(from)) < spans[i][1];
        }
    } else {
        TimeSig ts = snapshot ? snapshot->timeSig : TimeSig();
        for (int i = 0; i < spanCount; i++) {
            events.bar |= crossesMultiple(spans[i][0], spans[i][1], double(ticksPerBar(ts)));
            events.beat |= crossesMultiple(spans[i][0], spans[i][1], double(ticksPerBeat(ts)));
        }
    }
}

double Engine::nextWake(const TrackPlayback& track, const TrackState& state, double now) const {
    // A hair early, so float rounding can never delay a note by a sample.
    constexpr double kEarly = 1e-6;
    // Voice ends and the chain's messages are on the engine clock.
    double wake = state.voices.earliestEnd() - clockOffset();
    wake = std::min(wake, chainDue(state) - clockOffset());
    for (int i = 0; i < state.pendingCount; i++)
        wake = std::min(wake, state.pending[size_t(i)].start);
    if (state.queued != kNothingQueued)
        wake = std::min(wake, state.queuedAt);
    else if (std::isfinite(state.actionFrom) && !followsArrangement(state))
        wake = std::min(wake, nextActionDue(track, state));
    if (followsArrangement(state)) {
        if (runs(track) && readByPlayheads(state) && !track.instances.empty()) {
            // Playheads read the timeline's clips ahead: wake to read on (queued notes wake it too).
            if (!std::isfinite(state.songLook.until))
                return -INFINITY;
            wake = std::min(wake, now + (state.songLook.until - songTick));
        }
        // The arrangement is flat and in song ticks, which keep pace with play ticks until the song loop wraps.
        if (runs(track) && state.arrangementCursor < track.arrangement.size())
            wake = std::min(wake, now + (track.arrangement[state.arrangementCursor].start - songTick));
        if (loopOn && snapshot->loopEnd > snapshot->loopStart && songTick < double(snapshot->loopEnd))
            wake = std::min(wake, now + (double(snapshot->loopEnd) - songTick));
        return wake - kEarly;
    }
    const ClipPlayback* clip = track.slot(state.playing);
    if (clip && runs(track)) {
        if (readByPlayheads(state)) {
            // Playheads read ahead a block at a time and queue their notes: wake for those, or to read on.
            const TrackState::PlayheadLook& look = state.playheadLook;
            if (look.launch != state.launchTick || !std::isfinite(look.until))
                return -INFINITY;
            return std::min(wake, state.launchTick + look.until) - kEarly;
        }
        if (!clip->laneLoops.empty())
            return -INFINITY; // drum lanes with their own loops: every sample
        double length = double(clip->loopLength());
        double a = now - state.launchTick;
        if (!clip->looping) {
            if (state.cursor < clip->notes.size())
                wake = std::min(wake, state.launchTick + (clip->notes[state.cursor].start - double(clip->loopStart)));
            wake = std::min(wake, state.launchTick + length); // the clip ends
        } else if (length > 0) {
            double iter = std::floor(a / length);
            double next =
                state.cursor < clip->notes.size()
                    ? state.launchTick + iter * length + (clip->notes[state.cursor].start - double(clip->loopStart))
                    : state.launchTick + (iter + 1) * length; // the loop wraps (and the cursor restarts)
            wake = std::min(wake, next);
        }
    }
    return wake - kEarly;
}

void Engine::scheduleTrackNow(const TrackPlayback& track, TrackState& state, double prevPlay, double curPlay) {
    state.voices.releaseEndedBefore(curPlay + clockOffset());
    if (state.pendingCount > 0)
        firePending(track, state, curPlay);
    if (std::isfinite(state.actionFrom) && !followsArrangement(state))
        decideNextAction(track, state, curPlay);
    double from = prevPlay;
    if (state.queued != kNothingQueued && state.queuedAt < curPlay) {
        double at = std::max(state.queuedAt, prevPlay);
        playSource(track, state, from, at);
        switchQueued(track, state, at);
        from = at;
    }
    playSource(track, state, from, curPlay);
    if (state.chain >= 0 || state.ownChain >= 0)
        runChain(track, state, curPlay + clockOffset());
}

void Engine::playSource(const TrackPlayback& track, TrackState& state, double from, double to) {
    if (followsArrangement(state))
        playArrangement(track, state, from, to);
    else
        playClip(track, state, from, to);
}

void Engine::playArrangement(const TrackPlayback& track, TrackState& state, double from, double to) {
    if (!runs(track) || to <= from)
        return;
    // Play ticks map onto this sample's song spans; the second span starts after the loop wrapped.
    double wrapPlay = windowPlay + (spans[0][1] - spans[0][0]);
    if (from < wrapPlay) {
        double end = std::min(to, wrapPlay);
        fireArrangement(track, state, spans[0][0] + (from - windowPlay), spans[0][0] + (end - windowPlay), from);
    }
    // The loop starts over (process() already stopped the notes still sounding).
    if (spanCount == 2 && from <= wrapPlay && to >= wrapPlay)
        state.arrangementCursor = arrangementIndex(track, spans[1][0]);
    if (spanCount == 2 && to > wrapPlay) {
        double start = std::max(from, wrapPlay);
        fireArrangement(track, state, spans[1][0] + (start - wrapPlay), spans[1][0] + (to - wrapPlay), start);
    }
}

void Engine::fireArrangement(const TrackPlayback& track, TrackState& state, double from, double to, double playAtFrom) {
    useOwnChain(state, track.ownChainAt(from));
    // Inside the song loop, a note never sounds past the loop end.
    if (replacing(track) || readByPlayheads(state)) {
        while (state.arrangementCursor < track.arrangement.size() &&
               track.arrangement[state.arrangementCursor].start < to)
            state.arrangementCursor++;
        if (!replacing(track)) {
            // Read ahead a block at a time, as a launched clip's playheads do, queueing the notes found: not on every
            // sample. Never past the song loop's end, where the song jumps back.
            TrackState::SongLook& look = state.songLook;
            if (!(from >= look.last - 1e-9) || !(look.until >= from - 1e-9))
                look = {from, from};
            look.last = from;
            if (to > look.until) {
                double readTo = std::max(to, look.until + double(kControlBlock) * ticksPerSample);
                double loopEnd = double(snapshot->loopEnd);
                if (loopOn && loopEnd > double(snapshot->loopStart) && from < loopEnd)
                    readTo = std::min(readTo, loopEnd);
                playInstancesByPlayheads(track, state, look.until, readTo, playAtFrom + (look.until - from));
                look.until = readTo;
            }
        }
        return;
    }
    bool looping = loopOn && snapshot->loopEnd > snapshot->loopStart;
    double cap = looping && from < double(snapshot->loopEnd) ? double(snapshot->loopEnd) : INFINITY;
    fireList(track, state, track.arrangement, state.arrangementCursor, from, to, playAtFrom, cap, -1,
             &track.arrangementExtras);
}

void Engine::playInstancesByPlayheads(const TrackPlayback& track, TrackState& state, double from, double to,
                                      double playAtFrom) {
    for (const InstanceLanes& inst : track.instances) {
        if (double(inst.position) >= to)
            break;
        double a = std::max(from, double(inst.position));
        double b = std::min(to, double(inst.end));
        if (b <= a)
            continue;
        // The clip starts where the timeline clip begins it (its offset), and plays slower when stretched.
        double begin = inst.offset - double(inst.spanStart);
        double ea = begin + (a - double(inst.position)) / inst.stretch;
        double eb = begin + (b - double(inst.position)) / inst.stretch;
        double endsAt = begin + (double(inst.end) - double(inst.position)) / inst.stretch;
        playPlayheads(track, state, *inst.clip, ea, eb, playAtFrom + (a - from), inst.stretch, begin, endsAt,
                      inst.transpose);
    }
}

size_t Engine::arrangementIndex(const TrackPlayback& track, double songPos) {
    auto it = std::lower_bound(track.arrangement.begin(), track.arrangement.end(), songPos,
                               [](const NoteEvent& n, double t) { return n.start < t; });
    return size_t(it - track.arrangement.begin());
}

void Engine::captureLoopWrap() {
    // The timeline starts over: what plays is recorded again from the loop start.
    double wrapPlay = windowPlay + (spans[0][1] - spans[0][0]);
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        TrackState& state = tracks[i];
        if (state.playing == kNoSlot)
            continue;
        CaptureEvent stop;
        stop.track = tp.id.value;
        stop.songTick = spans[0][1];
        captureQueue->push(stop);
        CaptureEvent start = stop;
        start.clip = tp.slotClips[size_t(state.playing)].value;
        start.songTick = spans[1][0];
        start.clipTick = clipTimeAt(tp, state, wrapPlay);
        captureQueue->push(start);
    }
}

void Engine::playClip(const TrackPlayback& track, TrackState& state, double from, double to) {
    const ClipPlayback* playing = track.slot(state.playing);
    if (!runs(track) || !playing || to <= from)
        return;
    const ClipPlayback& clip = *playing;
    double length = double(clip.loopLength());
    double a = from - state.launchTick;
    double b = to - state.launchTick;

    if (readByPlayheads(state)) {
        double end = clip.looping ? b : std::min(b, length);
        TrackState::PlayheadLook& look = state.playheadLook;
        // A relaunch or a jump reads afresh from here. A new snapshot of the same clip carries on where it read to.
        if (look.launch != state.launchTick || !(a >= look.last - 1e-9) || !(look.until >= a - 1e-9))
            look = {a, a, &clip, state.launchTick};
        look.clip = &clip;
        look.last = a;
        if (end > look.until) {
            double to = std::max(end, look.until + double(kControlBlock) * ticksPerSample);
            if (!clip.looping)
                to = std::min(to, length);
            playPlayheads(track, state, clip, look.until, to, state.launchTick + look.until, 1, 0,
                          clip.looping ? INFINITY : length);
            look.until = to;
        }
        if (!clip.looping && b >= length)
            state.playing = kNoSlot;
        return;
    }

    if (!clip.looping) {
        if (a < length) {
            fireList(track, state, clip.notes, state.cursor, clip.loopStart + a, clip.loopStart + std::min(b, length),
                     from, INFINITY, 0, &clip.extras);
            // Lanes with their own loop repeat until the clip ends, looping or not.
            for (size_t k = 0; k < clip.laneLoops.size() && k < state.laneCursor.size(); k++) {
                const LaneLoop& lane = clip.laneLoops[k];
                playLoop(track, state, lane.notes, state.laneCursor[k], lane.start, lane.length, a, std::min(b, length),
                         from, &clip.extras);
            }
        }
        if (b >= length) // a one-shot clip stops when it ends; its last notes end by themselves
            state.playing = kNoSlot;
        return;
    }
    playLoop(track, state, clip.notes, state.cursor, clip.loopStart, clip.patternLength(), a, b, from, &clip.extras);
    for (size_t k = 0; k < clip.laneLoops.size() && k < state.laneCursor.size(); k++) {
        const LaneLoop& lane = clip.laneLoops[k];
        playLoop(track, state, lane.notes, state.laneCursor[k], lane.start, lane.length, a, b, from, &clip.extras);
    }
}

void Engine::playPlayheads(const TrackPlayback& track, TrackState& state, const ClipPlayback& clip, double a, double b,
                           double from, double stretch, double first, double last, int transpose) {
    const ChainPlayback& chain = *state.readInfo();
    TimeSig ts = snapshot->timeSig;
    const float* deviceKnobs = &knobValues[size_t(chain.playheadKnobs)];
    bool once =
        std::lround(devices::display(devices::deviceInfo(DeviceType::Playheads).params[playheads::knob::kSameNote],
                                     deviceKnobs[playheads::knob::kSameNote])) == 1;
    // Notes started in this window, so two playheads landing on the same note at once play it once.
    struct Started {
        double at;
        int8_t pitch;
        uint8_t channel;
    };
    std::array<Started, 32> started;
    int startedCount = 0;

    auto& clocks = (*playheadClocks)[size_t(&state - tracks.data())];
    for (size_t index = 0; index < chain.playheads.size() && index < clocks.size(); index++) {
        const PlayheadPlayback& p = chain.playheads[index];
        PlayheadClock& clock = clocks[index];
        const float* knobs = clock.knobs.data();
        if (clock.motionBlock != controlBlock || clock.motionClip != &clip) {
            // Its settings as modulators have them now; the region is the whole loop (a drum clip's whole lane
            // cycle): the pattern and each lane with its own length repeat inside it, as they do without playheads.
            std::copy_n(&knobValues[size_t(p.knobs)], p.knobCount, clock.knobs.data());
            // The knob table moves a block at a time, a block behind; playheads read a block ahead. A curve is a
            // function of the song position, so it is read where the playhead reads: a step drawn on a bar
            // reaches the note on that bar.
            for (const PlayheadPlayback::Exact& x : p.exact) {
                const ModulatorPlayback& mp = snapshot->modulators[size_t(x.modulator)];
                mods::State st = (*modStates)[size_t(mp.slot)];
                const float* mk = &knobValues[size_t(mp.knobs)];
                if (st.owner != mp.id)
                    continue;
                mods::Clock at;
                at.songTick = songTick + (from - playTick);
                at.sinceClip = sinceClipStart(track, state, at.songTick, from);
                at.timeSig = ts;
                at.seed = variationSeed(mp.variation, roll, mp.id);
                mods::Drawn drawn = mp.drawn();
                float applied = st.applied;
                float v = mods::evaluate(mp.type, mp.id, mk, st, at, nullptr, 0, &drawn);
                float& k = clock.knobs[x.param];
                k = std::clamp(k + x.amount * (v - applied), 0.f, 1.f);
            }
            // Turning knobs into ticks reads every setting's table; most blocks nothing moved, so it is skipped.
            size_t deviceCount =
                std::min(devices::deviceInfo(DeviceType::Playheads).params.size(), clock.builtDevice.size());
            bool same = clock.builtClip == &clip && clock.builtSnapshot == snapshot &&
                        std::equal(clock.knobs.begin(), clock.knobs.begin() + p.knobCount, clock.builtFrom.begin()) &&
                        std::equal(deviceKnobs, deviceKnobs + deviceCount, clock.builtDevice.begin());
            if (!same) {
                clock.motion = playheads::motionFrom(knobs, deviceKnobs, double(clip.segmentStart),
                                                     double(clip.segmentLength), ts);
                if (playheads::wantsDrawnPath(knobs))
                    clock.motion.path = &p.path;
                clock.shape = playheads::noteShapeFrom(knobs);
                std::copy_n(clock.knobs.begin(), p.knobCount, clock.builtFrom.begin());
                std::copy_n(deviceKnobs, deviceCount, clock.builtDevice.begin());
                clock.builtClip = &clip;
                clock.builtSnapshot = snapshot;
            }
            clock.motionBlock = controlBlock;
            clock.motionClip = &clip;
        }
        // Its On setting as it plays now (a curve or a lane can switch it): turned off, what it sounds stops at once.
        bool heard = p.audible && (p.knobCount <= playheads::knob::kOn || playheads::playsNow(knobs));
        if (!heard && clock.heard)
            silencePlayhead(state, uint8_t(index + 1));
        clock.heard = heard;
        playheads::Motion m = clock.motion;
        double rate = m.rate;
        double restartEvery = m.restartEvery;
        // The engine counts the playhead's own time itself (rate 1 below), restarting where the song time says.
        m.rate = 1;
        m.restartEvery = 0;
        // Offset: the playhead reads the clip that much earlier (or later) than now and its notes play now, so they
        // come late (or early). It reads only inside the clip, so a clip's end cuts what would come after it.
        double shift = m.offset / stretch;
        m.offset = 0;
        double pa = std::max(a - shift, first), pb = std::min(b - shift, last);
        if (std::abs(a - clock.readTo) <= 1e-6) {
            // Reading on from where it left off: an Offset moved later waits for the time to catch up rather than
            // read the same notes again; one moved earlier skips ahead.
            if (std::isfinite(clock.until))
                pa = std::max(pa, clock.until);
        } else {
            clock.until = NAN;
        }
        clock.readTo = b;
        clock.shift = shift;
        for (double segA = pa; segA < pb;) {
            double restart = restartEvery > 0 ? std::floor(segA / restartEvery) * restartEvery : 0;
            double segB = restartEvery > 0 ? std::min(pb, restart + restartEvery) : pb;
            // A jump (launch, seek, restart, another timeline clip) starts counting afresh from where the time says.
            // A timeline clip works its time out from the song's every sample, a hair off where the last stretch
            // ended: that is no jump.
            if (!(std::abs(clock.until - segA) <= 1e-6) || clock.restart != restart) {
                clock.own = rate * (segA - restart);
                clock.lastPos = NAN;
            }
            double ownA = clock.own, ownB = ownA + rate * (segB - segA);
            clock.own = ownB;
            clock.until = segB;
            clock.restart = restart;
            if (!heard)
                clock.lastPos = NAN;
            if (heard) {
                playheads::Sweep sweeps[playheads::kMaxSweeps];
                int count = playheads::sweeps(m, ownA, ownB, sweeps, playheads::kMaxSweeps, clock.lastPos);
                if (count > 0)
                    clock.lastPos = sweeps[count - 1].to;
                for (int i = 0; i < count; i++) {
                    const playheads::Sweep& sweep = sweeps[i];
                    // `moved`: the note comes from a Motion device before the playheads, already shifted in time.
                    // `written`: how much of the note is left to play, when a jump landed inside it.
                    auto playHit = [&](const NoteEvent& e, double pos, const MovedBy* moved, double written = -1) {
                        if (!moved && !chain.readMotions.empty() && e.extras < clip.extras.size() &&
                            readMotion(chain, clip.extras[e.extras].note.motion.value))
                            return; // read from its Motion device's own list, moved
                        if (!playheads::picked(clock.shape.pick, e.role))
                            return;
                        double t = segA + (playheads::timeAt(m, sweep, pos) - ownA) / rate + shift;
                        double onPlay = std::max(from, from + (t - a) * stretch);
                        NoteEvent n = e;
                        n.pitch = int8_t(std::clamp(int(n.pitch) + transpose, 0, 127));
                        if (p.channel > 0)
                            n.channel = p.channel;
                        const Scale& key =
                            n.key > 0 && n.key <= track.keys.size() ? track.keys[size_t(n.key) - 1] : snapshot->key;
                        if (moved) {
                            if (moved->steps != 0)
                                n.pitch = int8_t(std::clamp(
                                    moved->inKey ? key.stepBy(n.pitch, moved->steps) : n.pitch + moved->steps, 0, 127));
                            n.velocity = std::clamp(n.velocity + moved->velocity, 0.f, 1.f);
                        }
                        n.pitch = int8_t(playheads::shapedPitch(
                            clock.shape, n.pitch, std::clamp(int(clip.lowest) + transpose, 0, 127),
                            std::clamp(int(clip.highest) + transpose, 0, 127), key));
                        n.velocity = std::clamp(n.velocity + clock.shape.velocity, 0.f, 1.f);
                        if (once) {
                            for (int k = 0; k < startedCount; k++)
                                if (started[size_t(k)].pitch == n.pitch && started[size_t(k)].channel == n.channel &&
                                    std::abs(started[size_t(k)].at - onPlay) < 1e-6)
                                    return;
                            if (startedCount < int(started.size()))
                                started[size_t(startedCount++)] = {onPlay, n.pitch, n.channel};
                        }
                        playheads::Motion timed = m;
                        timed.rate = rate;
                        double length =
                            playheads::noteLength(knobs, timed, written >= 0 ? written : double(e.end - e.start), ts,
                                                  sweep.travelFrom + std::abs(pos - sweep.from)) *
                            stretch;
                        if (playheads::retriggers(knobs)) {
                            // Retrigger: the note stops where the playhead next jumps.
                            double own = playheads::timeAt(m, sweep, pos);
                            double jump = playheads::nextJump(m, own, length / stretch * rate + 1);
                            if (std::isfinite(jump))
                                length = std::min(length, (jump - own) / rate * stretch);
                        }
                        if (moved)
                            length = std::max(1.0, length * moved->lengthScale);
                        // Each playhead counts its own passes (its region's length of its own time), and the
                        // playhead's place is mixed in, so two playheads make their own chance and spread choices.
                        int64_t pass = int64_t(std::floor(ownA / std::max(1.0, m.regionLength))) * 16 + int64_t(index);
                        uint8_t lane = uint8_t(index + 1);
                        if (e.extras != kNoExtras && e.extras < clip.extras.size()) {
                            startWithOperators(track, state, n, clip.extras[e.extras], onPlay, onPlay + length, pass,
                                               lane);
                        } else if (onPlay >= playTick && state.pendingCount < kMaxPendingHits) {
                            // Read ahead: it starts on its own sample, from the pending list.
                            TrackState::PendingHit hit{onPlay,  onPlay + length, n.pitch, n.velocity, n.releaseVelocity,
                                                       nullptr, double(n.start), pass,    n.key,      n.channel,
                                                       lane};
                            hit.tied = n.tied;
                            hit.tieStep = n.tieStep;
                            hit.source = n.source;
                            hit.continues = n.continues;
                            hit.lowerLater = n.lowerLater;
                            state.pending[size_t(state.pendingCount++)] = hit;
                        } else {
                            startNote(track, state, n, onPlay, onPlay + length, pass, lane);
                        }
                    };
                    auto onHit = [&](const NoteEvent& e, double pos) { playHit(e, pos, nullptr); };
                    double start = double(clip.loopStart);
                    // Each Motion device before the playheads: its notes shifted later on the canvas by its Time on
                    // this pass of the clip, and moved in pitch, length and velocity.
                    for (const ChainPlayback::ReadMotion& rm : chain.readMotions)
                        for (const ClipPlayback::MotionNotes& group : clip.motions) {
                            if (group.motion != rm.id || clip.loopLength() <= 0)
                                continue;
                            int64_t clipPass = int64_t(std::floor(segA / double(clip.loopLength())));
                            MovedBy moved = movedBy(rm.knobs, clipPass);
                            playheads::crossedShifted(sweep, moved.delay, group.notes, group.notesByEnd,
                                                      [&](const NoteEvent& e, double pos) { playHit(e, pos, &moved); });
                        }
                    if (clip.pattern > 0 && clip.pattern < clip.loopLength())
                        playheads::crossedRepeating(sweep, start, start, double(clip.pattern), clip.notes,
                                                    clip.notesByEnd, onHit);
                    else
                        playheads::crossed(sweep, clip.notes, clip.notesByEnd, onHit);
                    for (const LaneLoop& lane : clip.laneLoops)
                        playheads::crossedRepeating(sweep, start, double(lane.start), double(lane.length), lane.notes,
                                                    lane.notesByEnd, onHit);
                    // Retrigger: a jump plays again the notes it lands inside, for what is left of them.
                    if (sweep.jumped && clip.pattern == 0 && playheads::retriggers(knobs))
                        playheads::landedIn(sweep, clip.notes, [&](const NoteEvent& e, double rest) {
                            playHit(e, sweep.from, nullptr, rest);
                        });
                }
            }
            segA = segB;
        }
    }
}

void Engine::playLoop(const TrackPlayback& track, TrackState& state, const std::vector<NoteEvent>& notes,
                      size_t& cursor, Tick loopStart, Tick loopLength, double a, double b, double playAtFrom,
                      const std::vector<NoteExtras>* extras) {
    if (loopLength <= 0)
        return;
    // One sample is always shorter than a loop, so the window wraps at most once.
    double length = double(loopLength);
    double iterA = std::floor(a / length);
    double iterB = std::floor(b / length);
    double localA = double(loopStart) + (a - iterA * length);
    if (iterA == iterB) {
        fireList(track, state, notes, cursor, localA, localA + (b - a), playAtFrom, INFINITY, int64_t(iterA), extras);
    } else {
        double loopEnd = double(loopStart) + length;
        fireList(track, state, notes, cursor, localA, loopEnd, playAtFrom, INFINITY, int64_t(iterA), extras);
        cursor = 0;
        double localB = double(loopStart) + (b - iterB * length);
        fireList(track, state, notes, cursor, double(loopStart), localB, playAtFrom + (loopEnd - localA), INFINITY,
                 int64_t(iterB), extras);
    }
}

void Engine::fireList(const TrackPlayback& track, TrackState& state, const std::vector<NoteEvent>& notes,
                      size_t& cursor, double from, double to, double playAtFrom, double capEnd, int64_t pass,
                      const std::vector<NoteExtras>* extras) {
    // The cursor already skips notes fired earlier, so a note is never fired twice even when rounding moves
    // `from` a hair past a note that sat exactly on the previous window's end.
    while (cursor < notes.size() && notes[cursor].start < to) {
        const NoteEvent& n = notes[cursor++];
        double onPlay = playAtFrom + std::max(0.0, n.start - from);
        double end = std::min(double(n.end), capEnd);
        int64_t notePass = pass >= 0 ? pass : std::max<int64_t>(0, n.pass);
        if (notePass != state.lastPass) {
            // "Previous note" is within the pass: the first note of a pass has none.
            state.lastPass = notePass;
            state.previousPlayed = true;
        }
        if (extras && n.extras < extras->size()) {
            startWithOperators(track, state, n, (*extras)[n.extras], onPlay, onPlay + (end - double(n.start)),
                               notePass);
        } else {
            startNote(track, state, n, onPlay, onPlay + (end - double(n.start)), notePass);
            state.previousPlayed = true;
        }
    }
}

void Engine::startWithOperators(const TrackPlayback& track, TrackState& state, const NoteEvent& n, const NoteExtras& ex,
                                double onPlay, double endPlay, int64_t pass, uint8_t lane) {
    operators::PassContext ctx;
    ctx.seed = variationSeed(ex.variation, roll, ex.clip);
    ctx.clip = ex.clip;
    ctx.pass = pass;
    ctx.fill = fill;
    ctx.previousPlayed = state.previousPlayed;
    const Note& note = ex.note;
    bool plays = operators::plays(note, ctx);
    state.previousPlayed = plays;
    if (!plays)
        return;
    // The event already sits `early` ticks before the note; delaying by early plus a spread in ±early lands it
    // anywhere within its timing spread, never before the window that fired it.
    double delay = std::max(0.0, ex.early + operators::timingOffset(note, ctx));
    float spread = operators::velocity(note, ctx) - note.velocity;
    double length = endPlay - onPlay;
    int pitch = n.pitch;
    int count = operators::hitCount(note, ticksPerBeat(snapshot->timeSig));
    // Hits are laid out over the note as written, then fitted to the event (gate scale, loop cuts).
    double scale = note.length > 0 ? length / double(note.length) : 1;
    for (int i = 0; i < count; i++) {
        operators::Hit h = operators::hit(note, i, count);
        TrackState::PendingHit hit;
        hit.start = onPlay + delay + h.start * scale;
        hit.end = hit.start + (count > 1 ? h.length * scale : length);
        hit.pitch = int8_t(pitch);
        float shape = note.velocity > 0 ? h.velocity / note.velocity : 1;
        hit.velocity = std::clamp(n.velocity * shape + spread, 0.f, 1.f);
        hit.release = n.releaseVelocity;
        hit.extras = &ex;
        hit.origin = double(n.start) + i; // each repeat varies on its own
        hit.pass = pass;
        hit.key = n.key;
        hit.channel = n.channel;
        hit.lane = lane;
        hit.tied = n.tied && i == 0; // repeats of a note start gates of their own
        hit.tieStep = n.tieStep;
        hit.source = n.source;
        hit.continues = n.continues;
        hit.lowerLater = n.lowerLater;
        if (hit.start < playTick)
            startHit(track, state, hit);
        else if (state.pendingCount < kMaxPendingHits)
            state.pending[size_t(state.pendingCount++)] = hit;
    }
}

void Engine::startHit(const TrackPlayback& track, TrackState& state, const TrackState::PendingHit& hit) {
    double off = clockOffset();
    chain::ChainNote n;
    n.start = hit.start + off;
    n.end = hit.end + off;
    n.pitch = hit.pitch;
    n.velocity = hit.velocity;
    n.release = hit.release;
    n.key = hit.key;
    n.channel = hit.channel;
    n.lane = hit.lane;
    n.extras = hit.extras;
    n.motion = hit.extras ? hit.extras->note.motion.value : 0;
    n.origin = hit.origin;
    n.pass = hit.pass;
    n.tied = hit.tied;
    n.tieStep = hit.tieStep;
    n.source = hit.source;
    n.continues = hit.continues;
    n.lowerLater = hit.lowerLater;
    deliver(track, state, n);
}

void Engine::firePending(const TrackPlayback& track, TrackState& state, double until) {
    for (int i = 0; i < state.pendingCount;) {
        if (state.pending[size_t(i)].start < until) {
            startHit(track, state, state.pending[size_t(i)]);
            state.pending[size_t(i)] = state.pending[size_t(--state.pendingCount)];
        } else {
            i++;
        }
    }
}

void Engine::reattachCurves(const TrackPlayback& tp, TrackState& state) {
    auto find = [](const std::vector<NoteExtras>& list, uint64_t clip, uint64_t note) -> const NoteExtras* {
        for (const NoteExtras& ex : list)
            if (ex.clip == clip && ex.note.id.value == note)
                return &ex;
        return nullptr;
    };
    for (int v = 0; v < state.voices.polyphony(); v++) {
        uint64_t clip = state.voiceClip[size_t(v)], note = state.voiceNote[size_t(v)];
        state.voiceClip[size_t(v)] = state.voiceNote[size_t(v)] = 0;
        if (!note || !state.voices.voice(v).held)
            continue;
        const NoteExtras* found = find(tp.arrangementExtras, clip, note);
        for (size_t s = 0; !found && s < tp.slots.size(); s++)
            if (tp.slots[s])
                found = find(tp.slots[s]->extras, clip, note);
        if (!hasCurves(found))
            continue;
        setVoiceCurves(state, v, found);
        state.voiceLength[size_t(v)] = std::max(1.0, double(found->note.length) * state.voiceScale[size_t(v)]);
    }
    // A drum curve still playing finds its note again (edited or not); one whose note is gone holds where it is.
    state.curvedLanes = 0;
    for (TrackState::DrumCurve& curve : state.drumCurves) {
        if (!curve.extras)
            continue;
        const NoteExtras* found = find(tp.arrangementExtras, curve.clip, curve.note);
        for (size_t s = 0; !found && s < tp.slots.size(); s++)
            if (tp.slots[s])
                found = find(tp.slots[s]->extras, curve.clip, curve.note);
        curve.extras = hasCurves(found) ? found : nullptr;
        if (!curve.extras)
            continue;
        curve.length = std::max(1.0, double(found->note.length) * curve.scale);
        state.curvedLanes++;
    }
}

void Engine::rewindPlayheads(TrackState& state) {
    if (followsArrangement(state) && std::isfinite(state.songLook.until)) {
        // The timeline: read again from where the song is; each playhead's clock follows the song time anew.
        state.songLook = {};
        size_t index = size_t(&state - tracks.data());
        if (index < tracks.size())
            for (PlayheadClock& clock : (*playheadClocks)[index]) {
                clock.until = NAN;
                clock.readTo = NAN;
                clock.lastPos = NAN;
            }
        return;
    }
    TrackState::PlayheadLook& look = state.playheadLook;
    if (!std::isfinite(look.until))
        return;
    // A hair past now: a note that started on this very sample has already been played.
    double now = playTick - state.launchTick + 1e-6;
    if (look.until <= now)
        return;
    look.until = now;
    look.last = std::min(look.last, now);
    size_t index = size_t(&state - tracks.data());
    if (index >= tracks.size())
        return;
    for (PlayheadClock& clock : (*playheadClocks)[index]) {
        if (std::isfinite(clock.readTo) && clock.readTo > now)
            clock.readTo = now;
        // Its own reading runs its Offset behind (or ahead of) now.
        double ownNow = now - clock.shift;
        if (std::isfinite(clock.until) && clock.until > ownNow) {
            clock.own -= clock.motion.rate * (clock.until - ownNow);
            clock.until = ownNow;
            clock.lastPos = NAN; // it was further on: going back there is no jump
        }
    }
}

void Engine::clearPending(TrackState& state) {
    // Queued notes the playheads read ahead go too: they read again from now.
    rewindPlayheads(state);
    state.pendingCount = 0;
    state.voiceExtras.fill(nullptr);
    state.voiceClip.fill(0);
    state.voiceNote.fill(0);
    state.bendingVoices = state.shapedVoices = 0;
}

void Engine::startNote(const TrackPlayback& track, TrackState& state, const NoteEvent& e, double onPlay, double endPlay,
                       int64_t pass, uint8_t lane) {
    double off = clockOffset();
    chain::ChainNote n;
    n.start = onPlay + off;
    n.end = endPlay + off;
    n.pitch = e.pitch;
    n.velocity = e.velocity;
    n.release = e.releaseVelocity;
    n.key = e.key;
    n.channel = e.channel;
    n.origin = double(e.start);
    n.pass = pass;
    n.lane = lane;
    n.tied = e.tied;
    n.tieStep = e.tieStep;
    n.source = e.source;
    n.continues = e.continues;
    n.lowerLater = e.lowerLater;
    deliver(track, state, n);
}

void Engine::deliver(const TrackPlayback& track, TrackState& state, const chain::ChainNote& note) {
    forwardNote(track, note, ListenSource::TrackBefore);
    // A clip's note goes through the clip's own chain when it plays through one; live keys and notes from a listened
    // track go through the track's.
    bool own = state.ownChain >= 0 && state.ownInfo && forwardDepth == 0 && !(note.id & chain::kLiveNote);
    triggerModulators(own ? state.ownInfo : state.chainInfo, note);
    if (own ? !state.ownInfo->active : !chainActive(state)) {
        sound(track, state, note);
        return;
    }
    chain::ChainNote n = note;
    chain::Chain& c = (*chains)[size_t(own ? state.ownChain : state.chain)].chain;
    if (n.id == 0)
        n.id = c.newId();
    c.push(n);
}

void Engine::sound(const TrackPlayback& track, TrackState& state, const chain::ChainNote& n) {
    forwardNote(track, n, ListenSource::TrackAfter);
    if (!track.audible)
        return; // it only feeds the tracks that listen to it
    if (track.drum) {
        hitDrum(track, state, n);
        return;
    }
    // A note's end and the next one's start are worked out apart (and the end on the engine's clock, which runs on
    // while stopped), so they round a hair apart: a note ending where this one starts has ended, and its voice is
    // free for this one. Otherwise a line of back-to-back notes now and then takes a second voice.
    constexpr double kHair = 1e-6; // ticks: far less than a sample at any tempo
    // A tied note takes over the voice of the note it continues, still sounding: no new gate (TIES_VOICES.md).
    int v = n.tied && n.continues
                ? state.voices.continued(n.pitch + n.tieStep, n.channel, n.start, kHair, {n.source, n.continues})
                : -1;
    // On one voice, a key pressed while another is held plays legato, as a mono synth does (and records as a tie).
    if (v < 0 && (n.id & chain::kLiveNote) && state.voices.sizeFor(n.channel) == 1) {
        int held = state.voices.continued(n.pitch, n.channel, n.start, kHair);
        if (held >= 0 && (state.voices.voice(held).id & chain::kLiveNote))
            v = held;
    }
    bool continues = v >= 0;
    float joinedAt =
        continues ? glidedVolts(state.glide[size_t(v)], pitchToVolts(state.voices.voice(v).pitch), playTick) : 0.f;
    if (continues)
        state.voices.takeOver(v, n.pitch, n.velocity, n.release, n.end, n.id, n.start, {n.source, n.continues});
    state.voices.releaseEndedBefore(n.start + kHair);
    // Into its channel's own voices: a playhead's notes never take another channel's.
    if (!continues)
        v = state.voices.noteOn(n.pitch, n.velocity, n.release, n.end, n.id, n.channel, n.start, n.lowerLater,
                                {n.source, n.continues});
    clearLiveVoice(state, v);
    if (n.id & chain::kLiveNote) {
        // Held until its key is released, like an audition: clip events leave it alone.
        if (state.audition[size_t(v)] < 0)
            state.auditions++;
        state.audition[size_t(v)] = 0;
    } else if (state.audition[size_t(v)] >= 0) {
        endAudition(state, v); // a clip note took over the voice
    }
    const NoteExtras* extras = static_cast<const NoteExtras*>(n.extras);
    const Note* note = extras ? &extras->note : nullptr;
    bool curves = note && (!note->pitchExpr.empty() || !note->timbreExpr.empty() || !note->pressureExpr.empty() ||
                           note->hasCurves());
    setVoiceCurves(state, v, curves ? extras : nullptr);
    state.voiceStart[size_t(v)] = n.start - clockOffset();
    state.voicePart[size_t(v)] = n.channel;
    state.voiceReader[size_t(v)] = n.lane;
    // Curves span the note as written, not the part that sounds: a note cut short by the song loop, the clip's
    // loop or the gate length keeps its curve's timing, as the editor draws it. A playhead crosses the note at its
    // own speed, so the curve keeps pace with it.
    double scale = extras ? extras->stretch / playheadSpeed(state, n.lane) : 1;
    double length = note ? double(note->length) * scale : n.open() ? double(kPpq) : double(n.end - n.start);
    state.voiceScale[size_t(v)] = scale;
    state.voiceLength[size_t(v)] = std::max(1.0, length);
    setGlide(state, v, glideFor(n, extras, continues, joinedAt, scale));
}

Engine::VoiceGlide Engine::glideFor(const chain::ChainNote& n, const NoteExtras* extras, bool continues, float joinedAt,
                                    double scale) const {
    VoiceGlide g;
    double start = n.start - clockOffset();
    float volts = pitchToVolts(n.pitch);
    if (continues && extras && extras->note.tied && extras->note.glideAfter > 0) {
        double before = double(std::max<Tick>(0, extras->note.glideBefore)) * scale;
        double after = double(std::min(extras->note.glideAfter, extras->note.length)) * scale;
        g.in.from = start - before;
        g.in.to = start + after;
        g.in.startAt = start;
        g.in.e0 = float(ties::shaped(extras->note.glideShape, before / (before + after)));
        g.in.a = joinedAt;
        g.in.b = volts;
        g.in.shape = extras->note.glideShape;
        g.in.on = joinedAt != volts;
    }
    if (extras && extras->glideOut.moves()) {
        const NoteExtras::GlideOut& o = extras->glideOut;
        g.out.from = start + (o.joint - o.before) * scale;
        g.out.to = start + (o.joint + o.after) * scale;
        g.out.volts = o.semis / 12.f;
        g.out.shape = o.shape;
        g.out.on = true;
    }
    return g;
}

float Engine::glidedVolts(const VoiceGlide& g, float volts, double t) {
    if (g.in.on) {
        if (t >= g.in.to) {
            volts = g.in.b;
        } else if (t > g.in.startAt) {
            double e = ties::shaped(g.in.shape, (t - g.in.from) / (g.in.to - g.in.from));
            double rest = std::max(1e-6, 1.0 - double(g.in.e0));
            volts = float(g.in.a + (g.in.b - g.in.a) * std::clamp((e - g.in.e0) / rest, 0.0, 1.0));
        } else {
            volts = g.in.a;
        }
    }
    if (g.out.on && t > g.out.from)
        volts +=
            g.out.volts * float(ties::shaped(g.out.shape, std::min(1.0, (t - g.out.from) / (g.out.to - g.out.from))));
    return volts;
}

void Engine::endNote(const TrackPlayback& track, TrackState& state, uint32_t id) {
    forwardEnd(track, id, ListenSource::TrackAfter);
    if (track.drum)
        return;
    int v = state.voices.find(id);
    if (v < 0)
        return; // stolen by a later note, or never started
    state.voices.release(v);
    if (state.audition[size_t(v)] >= 0)
        endAudition(state, v);
}

namespace {

/// A forwarded open note's ID on the listening track: marked, and mixed with the source's bus slot, so it can't be
/// taken for one of the listener's own notes. The live bit stays, so a held key keeps its voice until released.
uint32_t forwardedId(const TrackPlayback& from, uint32_t id) {
    return (id & chain::kLiveNote) | 0x40000000u | (uint32_t(from.busSlot & 63) << 24) | (id & 0x00FFFFFFu);
}

} // namespace

bool Engine::hasListeners(const TrackPlayback& from) const {
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        if (listens(tp) && tp.listenTrack == from.id && &tp != &from)
            return true;
    }
    return false;
}

void Engine::forwardNote(const TrackPlayback& from, const chain::ChainNote& note, ListenSource point) {
    if (!snapshot || forwardDepth >= kMaxForwardDepth)
        return;
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        if (tp.listen != point || tp.listenTrack != from.id || &tp == &from || !listens(tp) || !runs(tp))
            continue;
        chain::ChainNote n = note;
        n.id = note.open() ? forwardedId(from, note.id) : 0;
        wakeTrack(i); // it may be asleep between its own notes
        forwardDepth++;
        deliver(tp, tracks[i], n);
        forwardDepth--;
    }
}

void Engine::forwardEnd(const TrackPlayback& from, uint32_t id, ListenSource point) {
    if (!snapshot || forwardDepth >= kMaxForwardDepth)
        return;
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        if (tp.listen != point || tp.listenTrack != from.id || &tp == &from || !listens(tp))
            continue;
        wakeTrack(i);
        forwardDepth++;
        endInput(tp, tracks[i], forwardedId(from, id));
        forwardDepth--;
    }
}

void Engine::endInput(const TrackPlayback& track, TrackState& state, uint32_t id) {
    forwardEnd(track, id, ListenSource::TrackBefore);
    if (state.chain >= 0) {
        ChainSink sink(*this, track, state);
        (*chains)[size_t(state.chain)].chain.end(id, freeTick, sink);
    } else {
        endNote(track, state, id);
    }
}

void Engine::runChain(const TrackPlayback& track, TrackState& state, double until) {
    runChainOf(track, state, state.chain, state.chainInfo, until);
    runChainOf(track, state, state.ownChain, state.ownInfo, until);
}

void Engine::runChainOf(const TrackPlayback& track, TrackState& state, int runtime, const ChainPlayback* info,
                        double until) {
    if (runtime < 0 || !info || !snapshot)
        return;
    chain::Chain& c = (*chains)[size_t(runtime)].chain;
    const std::vector<DevicePlayback>& devices = info->devices;
    int count = std::min<int>(int(devices.size()), kMaxDevices);
    // Where each Arpeggiator is in its line, for the editor to light the step playing.
    auto report = [&] {
        for (int k = 0; k < count; k++)
            if (int slot = devices[size_t(k)].arpSlot; slot >= 0) {
                liveArpSteps[size_t(slot)].store(c.arpStep(k), std::memory_order_relaxed);
                liveArpHeld[size_t(slot)].store(c.arpHeld(k), std::memory_order_relaxed);
            }
    };
    if (c.idle()) {
        report();
        return;
    }
    std::array<chain::DeviceSlot, kMaxDevices> slots;
    for (int k = 0; k < count; k++) {
        const DevicePlayback& d = devices[size_t(k)];
        slots[size_t(k)] = {d.type,
                            d.on,
                            d.affectDrums,
                            d.id,
                            &knobValues[size_t(d.knobs)],
                            d.lane,
                            d.variation,
                            d.line.data(),
                            uint8_t(std::min<size_t>(d.line.size(), chain::kMaxLineSteps))};
    }
    chain::Context context;
    context.devices = slots.data();
    context.count = count;
    context.drum = track.drum;
    context.songKey = &snapshot->key;
    context.clipKeys = &track.keys;
    context.timeSig = snapshot->timeSig;
    context.roll = roll;
    // Chain time is the engine clock; while playing it maps onto the song, so arpeggiators step on its grid.
    context.songOffset = playing ? songTick - freeTick : 0;
    context.passUser = this;
    context.passKnob = [](const void* user, const chain::DeviceSlot& d, int k, int64_t pass) {
        const Engine& e = *static_cast<const Engine*>(user);
        return e.motionKnob(int(d.knobs - e.knobValues.get()) + k, pass);
    };
    ChainSink sink(*this, track, state);
    c.run(until, context, sink);
    report();
}

void Engine::triggerModulators(const ChainPlayback* info, const chain::ChainNote& note) {
    if (!info || info->modulatorSlots.empty())
        return;
    double at = songTickAt(note.start - clockOffset());
    mods::NoteValues values;
    values.velocity = note.velocity;
    values.pitch = float(note.pitch) / 127.f;
    values.release = note.release;
    mods::NoteShapes shapes; // on the stack: trigger() keeps only the curve each modulator follows
    if (const auto* extras = static_cast<const NoteExtras*>(note.extras)) {
        values.timbre = expressionAt(extras->note.timbreExpr, 0, 0);
        values.pressure = expressionAt(extras->note.pressureExpr, 0, 0);
        for (size_t k = 0; k < values.curves.size(); k++)
            values.curves[k] = expressionAt(extras->note.curveIn(int(k)), 0, 0);
        auto sample = [](const std::vector<ExprPoint>& curve, mods::NoteShape& out) {
            if (curve.empty()) {
                out.fill(0);
                return;
            }
            for (int i = 0; i < mods::kNoteShapeSamples; i++)
                out[size_t(i)] = expressionAt(curve, float(i) / (mods::kNoteShapeSamples - 1), 0);
        };
        sample(extras->note.timbreExpr, shapes[0]);
        sample(extras->note.pressureExpr, shapes[1]);
        for (int k = 0; k < kMaxNoteCurves; k++)
            sample(extras->note.curveIn(k), shapes[size_t(2 + k)]);
        values.shapes = &shapes;
    }
    mods::Clock clock;
    clock.ticksPerSecond = bpm * kPpq / 60.0;
    for (int slot : info->modulatorSlots)
        mods::trigger((*modStates)[size_t(slot)], at, note.end - note.start, values, clock);
}

bool Engine::perPassSlot(int slot) const {
    for (const ModulatorPlayback& m : snapshot->modulators)
        if (m.slot == slot)
            return mods::perPass(m.type, &knobValues[size_t(m.knobs)]);
    return false;
}

bool Engine::readMotion(const ChainPlayback& chain, uint64_t motion) {
    for (const ChainPlayback::ReadMotion& rm : chain.readMotions)
        if (rm.id == motion)
            return motion != 0;
    return false;
}

Engine::MovedBy Engine::movedBy(int knobs, int64_t pass) const {
    // Its knobs change once a control block at most: what they make is kept until then.
    for (const MovedCache& c : movedCache)
        if (c.knobs == knobs && c.pass == pass && c.block == controlBlock)
            return c.moved;
    auto value = [&](int k) {
        return devices::display(devices::motionInfo().params[size_t(k)], motionKnob(knobs + k, pass));
    };
    MovedBy m;
    m.steps = int(std::lround(value(chain::knob::kMotionPitch)));
    m.inKey = value(chain::knob::kMotionInKey) > 0.5f;
    m.delay = double(value(chain::knob::kMotionTime)) * double(kPpq / 4);
    m.lengthScale = 1 + double(value(chain::knob::kMotionLength)) / 100;
    m.velocity = value(chain::knob::kMotionVelocity) / 100;
    movedCache[movedNext] = {knobs, pass, controlBlock, m};
    movedNext = (movedNext + 1) % movedCache.size();
    return m;
}

float Engine::motionKnob(int knob, int64_t pass) const {
    float v = knobValues[size_t(knob)];
    // "Per pass" modulators step with the note's pass here; the knob table left them out of motion knobs.
    for (const KnobModulation& km : snapshot->modulated) {
        if (km.knob != knob)
            continue;
        for (int j = 0; j < km.count; j++) {
            const ModSource& src = km.sources[size_t(j)];
            for (const ModulatorPlayback& m : snapshot->modulators)
                if (m.slot == src.slot && mods::perPass(m.type, &knobValues[size_t(m.knobs)])) {
                    mods::Drawn drawn = m.drawn();
                    v += src.amount * mods::passValue(m.type, m.id, &knobValues[size_t(m.knobs)], pass,
                                                      snapshot->timeSig, m.steps.data(), m.stepCount, &drawn);
                }
        }
    }
    return std::clamp(v, 0.f, 1.f);
}

void Engine::advanceModulation() {
    controlBlock++;
    if (!snapshot)
        return;
    const Snapshot& s = *snapshot;
    // Curves depend on time alone, so they are read for where the song will be at the end of this block and used in
    // it: a step drawn where a note starts reaches that note, as knob lanes do. Every other modulation uses the
    // modulators' outputs from the previous block, so modulators turning each other's settings never loop.
    double ahead = ticksPerSample * kControlBlock;
    double songAhead = songTick + ahead;
    if (loopOn && s.loopEnd > s.loopStart && songTick < double(s.loopEnd) && songAhead >= double(s.loopEnd))
        songAhead = double(s.loopStart) + (songAhead - double(s.loopEnd));
    for (const ModulatorPlayback& m : s.modulators) {
        if (m.type != ModulatorType::Curve)
            continue;
        mods::State& st = (*modStates)[size_t(m.slot)];
        if (st.owner != m.id) {
            st = mods::State();
            st.owner = m.id;
        }
        mods::Clock clock;
        clock.songTick = songAhead;
        clock.timeSig = s.timeSig;
        if (m.track >= 0 && size_t(m.track) < trackCount)
            clock.sinceClip =
                sinceClipStart(*s.tracks[size_t(m.track)], tracks[size_t(m.track)], songAhead, playTick + ahead);
        mods::Drawn drawn = m.drawn();
        st.out = mods::evaluate(m.type, m.id, &knobValues[size_t(m.knobs)], st, clock, nullptr, 0, &drawn);
        st.applied = st.out;
        liveModulators[size_t(m.slot)].store(st.out, std::memory_order_relaxed);
    }
    if (knobsDirty || overrideOn || overrideWasOn || knobLanesOn || knobLanesWereOn || !s.modulated.empty()) {
        std::copy(s.knobs.begin(), s.knobs.end(), knobValues.get());
        // Knob lanes set the base; a knob held by the mouse wins while it is held, and modulation adds on top.
        for (size_t i = 0; i < trackCount; i++)
            for (int j = 0; j < tracks[i].knobSetCount; j++) {
                auto [k, v] = tracks[i].knobSets[size_t(j)];
                knobValues[size_t(k)] = v;
            }
        // Knobs whose lanes are quiet (a clip that isn't playing) show their saved value.
        for (int k : s.laneKnobs) {
            liveBases[size_t(k)].store(knobValues[size_t(k)], std::memory_order_relaxed);
            liveKnobs[size_t(k)].store(knobValues[size_t(k)], std::memory_order_relaxed);
        }
        knobLanesWereOn = knobLanesOn;
        if (overrideOn) {
            int k = s.knobIndex(overrideRef);
            if (k >= 0) {
                knobValues[size_t(k)] = std::clamp(overrideValue, 0.f, 1.f);
                liveKnobs[size_t(k)].store(knobValues[size_t(k)], std::memory_order_relaxed);
            }
        }
        for (const KnobModulation& km : s.modulated) {
            float v = knobValues[size_t(km.knob)];
            for (int j = 0; j < km.count; j++)
                if (!km.motion || !perPassSlot(km.sources[size_t(j)].slot))
                    v += km.sources[size_t(j)].amount * (*modStates)[size_t(km.sources[size_t(j)].slot)].out;
            v = std::clamp(v, 0.f, 1.f);
            knobValues[size_t(km.knob)] = v;
            liveKnobs[size_t(km.knob)].store(v, std::memory_order_relaxed);
        }
        knobsDirty = false;
        overrideWasOn = overrideOn;
    }
    if (s.modulators.empty())
        return;
    mods::Clock clock;
    clock.songTick = songTick;
    clock.unlooped = songTick + loopShift;
    // Slowed while stopped, a modulator still moves by the time that passed, so a free LFO keeps its speed.
    clock.seconds = double(kControlBlock) * double(1 + skippedMods) / sampleRate;
    clock.timeSig = s.timeSig;
    clock.ticksPerSecond = bpm * kPpq / 60.0;
    for (const ModulatorPlayback& m : s.modulators) {
        if (m.type == ModulatorType::Curve) // read above, for this block
            continue;
        clock.seed = variationSeed(m.variation, roll, m.id);
        mods::State& st = (*modStates)[size_t(m.slot)];
        if (st.owner != m.id) {
            st = mods::State();
            st.owner = m.id;
        }
        mods::Drawn drawn = m.drawn();
        st.applied = st.out;
        float out =
            mods::evaluate(m.type, m.id, &knobValues[size_t(m.knobs)], st, clock, m.steps.data(), m.stepCount, &drawn);
        liveModulators[size_t(m.slot)].store(out, std::memory_order_relaxed);
    }
}

void Engine::hitDrum(const TrackPlayback& track, TrackState& state, const chain::ChainNote& n) {
    int lane = n.pitch >= 0 ? track.laneOfPitch[size_t(n.pitch)] : -1;
    if (lane < 0 || lane >= int(track.drumLanes.size()) || !track.drumLanes[size_t(lane)].audible)
        return;
    const DrumLanePlayback& l = track.drumLanes[size_t(lane)];
    if (l.choke > 0)
        for (size_t j = 0; j < track.drumLanes.size(); j++)
            if (int(j) != lane && track.drumLanes[j].choke == l.choke)
                state.drums.cut(int(j));
    // "Note length" gates hold for the note itself; a held live note stays high until its note-off cuts the lane.
    double length = n.end - n.start;
    int samples;
    if (l.gateNote)
        samples = std::isfinite(length) ? std::max(1, int(std::ceil(length / ticksPerSample)))
                                        : std::numeric_limits<int32_t>::max();
    else
        samples = l.gateMs > 0 ? int(std::ceil(l.gateMs * 0.001 * sampleRate)) : retriggerGap; // a 1 ms trigger
    state.drums.hit(lane, n.velocity, samples);
    state.lanePart[size_t(lane)] = n.channel;
    state.laneReader[size_t(lane)] = n.lane;
    state.lastHitLane = lane;
    // The hit's expression curves drive the lane's pitch, timbre and pressure outputs for the note's span. A hit
    // without curves sets them back to rest.
    const auto* ex = static_cast<const NoteExtras*>(n.extras);
    TrackState::DrumCurve& curve = state.drumCurves[size_t(lane)];
    state.curvedLanes += int(hasCurves(ex)) - int(curve.extras != nullptr);
    curve = TrackState::DrumCurve{};
    if (!hasCurves(ex))
        return;
    curve.extras = ex;
    curve.clip = ex->clip;
    curve.note = ex->note.id.value;
    curve.start = n.start - clockOffset();
    curve.scale = ex->stretch / playheadSpeed(state, n.lane);
    curve.length = std::max(1.0, double(ex->note.length) * curve.scale);
}

double Engine::playheadSpeed(const TrackState& state, uint8_t lane) const {
    size_t index = size_t(&state - tracks.data());
    if (lane == 0 || lane > playheads::kMaxPlayheads || index >= tracks.size())
        return 1;
    double rate = std::abs((*playheadClocks)[index][size_t(lane) - 1].motion.rate);
    return rate > 1e-3 ? rate : 1;
}

void Engine::releaseDrum(const TrackPlayback& track, TrackState& state, int pitch) {
    int lane = pitch >= 0 && pitch < 128 ? track.laneOfPitch[size_t(pitch)] : -1;
    if (lane >= 0 && lane < int(track.drumLanes.size()) && track.drumLanes[size_t(lane)].gateNote)
        state.drums.cut(lane);
}

void Engine::advanceCurves(TrackState& state) const {
    uint64_t moving = state.bendingVoices | state.shapedVoices;
    if (moving == 0 || state.curveTick == playTick)
        return;
    state.curveTick = playTick;
    state.autoChanges++; // both halves of the bus get the new values, the last one of a curve that ends too
    for (int v = 0; v < kMaxTrackVoices; v++) {
        uint64_t bit = uint64_t(1) << v;
        if ((moving & bit) && playTick >= state.voiceStart[size_t(v)] + state.voiceLength[size_t(v)]) {
            state.bendingVoices &= ~bit;
            state.shapedVoices &= ~bit;
        }
    }
}

void Engine::advanceDrumCurves(TrackState& state) {
    for (TrackState::DrumCurve& curve : state.drumCurves) {
        if (!curve.extras)
            continue;
        double pos = std::clamp((playTick - curve.start) / curve.length, 0.0, 1.0);
        const Note& note = curve.extras->note;
        curve.bend = expressionAt(note.pitchExpr, float(pos), 0);
        curve.timbre = expressionAt(note.timbreExpr, float(pos), 0);
        curve.press = expressionAt(note.pressureExpr, float(pos), 0);
        curve.drawn = 0;
        for (size_t k = 0; k < curve.curves.size(); k++) {
            const std::vector<ExprPoint>& points = note.curveIn(int(k));
            curve.curves[k] = expressionAt(points, float(pos), 0);
            curve.drawn |= uint8_t(!points.empty()) << k;
        }
        if (pos >= 1) {
            curve.extras = nullptr;
            state.curvedLanes--;
        }
    }
}

void Engine::holdDrumCurves(TrackState& state) {
    for (TrackState::DrumCurve& curve : state.drumCurves)
        curve.extras = nullptr;
    state.curvedLanes = 0;
}

void Engine::seekTrackAt(const TrackPlayback& track, TrackState& state, double play) {
    state.arrangementCursor = arrangementIndex(track, songTick);
    state.cursor = 0;
    const ClipPlayback* playing = track.slot(state.playing);
    if (!playing)
        return;
    const ClipPlayback& clip = *playing;
    double length = double(clip.loopLength());
    double a = play - state.launchTick;
    if (!clip.looping && a >= length) {
        state.cursor = clip.notes.size();
        return;
    }
    auto indexOf = [](const std::vector<NoteEvent>& notes, double local) {
        auto it = std::lower_bound(notes.begin(), notes.end(), local,
                                   [](const NoteEvent& n, double t) { return n.start < t; });
        return size_t(it - notes.begin());
    };
    state.cursor =
        indexOf(clip.notes, clip.loopStart + (clip.looping ? positiveMod(a, double(clip.patternLength())) : a));
    for (size_t k = 0; k < clip.laneLoops.size() && k < state.laneCursor.size(); k++) {
        const LaneLoop& lane = clip.laneLoops[k];
        if (lane.length > 0)
            state.laneCursor[k] = indexOf(lane.notes, double(lane.start) + positiveMod(a, double(lane.length)));
    }
}

void Engine::seekAll() {
    if (!snapshot)
        return;
    for (size_t i = 0; i < trackCount; i++)
        seekTrack(*snapshot->tracks[i], tracks[i]);
}

double Engine::sinceClipStart(const TrackPlayback& tp, const TrackState& state, double song, double play) const {
    if (tp.slot(state.playing))
        return play - state.launchTick;
    if (!followsArrangement(state) || replacing(tp))
        return NAN;
    double start = NAN;
    for (const InstanceLanes& inst : tp.instances) {
        if (double(inst.position) > song)
            break;
        if (double(inst.end) > song)
            start = double(inst.position);
    }
    return song - start;
}

int Engine::lanesClips(const TrackPlayback& tp, const TrackState& state, double song, double play,
                       LaneClips& out) const {
    if (const ClipPlayback* clip = tp.slot(state.playing)) {
        double t = clipTimeAt(tp, state, play);
        if (!std::isfinite(t))
            return 0;
        out[0] = {clip, clip->patternTime(t)};
        return 1;
    }
    if (!followsArrangement(state) || replacing(tp))
        return 0;
    // The clips under the playhead, ordered by stacking row, so the one on the lower row (a newer take lands there,
    // or the user moved it down) comes last and overrides the lanes it shares with the ones above.
    int n = 0;
    std::array<int, std::tuple_size<LaneClips>::value> rows{};
    for (const InstanceLanes& inst : tp.arrangementLanes) {
        if (double(inst.position) > song || n == int(out.size()))
            break;
        if (double(inst.end) <= song)
            continue;
        double t = inst.clipTime(song);
        if (!std::isfinite(t))
            continue;
        // Insertion keeps them sorted by row; equal rows stay in start order.
        int k = n++;
        while (k > 0 && rows[size_t(k - 1)] > inst.row) {
            out[size_t(k)] = out[size_t(k - 1)];
            rows[size_t(k)] = rows[size_t(k - 1)];
            k--;
        }
        out[size_t(k)] = {inst.clip.get(), t};
        rows[size_t(k)] = inst.row;
    }
    return n;
}

void Engine::advanceKnobLanes() {
    knobLanesOn = false;
    if (!snapshot)
        return;
    // Stopped, knob lanes set nothing: once every track's count is back to 0 there is nothing to visit.
    if (!playing && !knobSetsLeft)
        return;
    knobSetsLeft = playing;
    // Lanes are read for where the song will be at the end of this block, so a note on a lane's point already
    // plays with the point's value (notes read the knobs set at the block's start).
    double ahead = ticksPerSample * kControlBlock;
    double song = songTick + ahead;
    if (loopOn && snapshot->loopEnd > snapshot->loopStart && songTick < double(snapshot->loopEnd) &&
        song >= double(snapshot->loopEnd))
        song = double(snapshot->loopStart) + (song - double(snapshot->loopEnd));
    for (size_t i = 0; i < trackCount; i++) {
        const TrackPlayback& tp = *snapshot->tracks[i];
        TrackState& state = tracks[i];
        // Knob lanes turn their knobs only while the song plays; stopped, the knobs are free to turn by hand.
        state.knobSetCount = 0;
        if (!playing || (tp.knobLanes.empty() && tp.arrangementLanes.empty() && !tp.slot(state.playing)))
            continue;
        auto set = [&](const ParamRef& ref, float value, bool modulate) {
            int k = snapshot->knobIndex(ref);
            if (k < 0)
                return;
            for (int j = 0; j < state.knobSetCount; j++)
                if (state.knobSets[size_t(j)].first == k) {
                    float& v = state.knobSets[size_t(j)].second;
                    v = modulate ? std::clamp(v + value - 0.5f, 0.f, 1.f) : value; // around the track lane's value
                    return;
                }
            if (state.knobSetCount < int(state.knobSets.size()))
                state.knobSets[size_t(state.knobSetCount++)] = {k, value};
        };
        // Track lanes run along the song in Launcher mode too, as AUTO lanes do.
        if (mode == PlayMode::Launcher || followsArrangement(state))
            for (size_t k = 0; k < tp.knobLanes.size() && k < size_t(kMaxKnobLanes); k++) {
                const KnobLanePlayback& lane = tp.knobLanes[k];
                set(lane.target, evaluateAt(lane.points, song, state.trackKnobCursor[k], lane.rest), false);
            }
        LaneClips clips;
        int count = lanesClips(tp, state, song, playTick + ahead, clips);
        for (int i = 0; i < count; i++) {
            auto [clip, clipT] = clips[size_t(i)];
            for (size_t k = 0; k < clip->knobLanes.size() && k < size_t(kMaxKnobLanes); k++) {
                const KnobLanePlayback& lane = clip->knobLanes[k];
                set(lane.target, evaluateAt(lane.points, clipT, state.clipKnobCursor[k], lane.rest),
                    lane.combine == CombineMode::Modulate);
            }
        }
        knobLanesOn |= state.knobSetCount > 0;
    }
}

void Engine::advanceAutomation(const TrackPlayback& tp, TrackState& state) {
    // Track lanes run along the song in Launcher mode too; in Arranger mode they stop only while the launcher has
    // taken the track over.
    if (state.autoChannels == 0 && !tp.voiceLanes) {
        for (int o : {kPitchLaneSlot, kPressureLaneSlot})
            if (state.autoVolts[size_t(o)] != 0) {
                state.autoVolts[size_t(o)] = 0;
                state.autoChanges++;
            }
        state.mixAutomated = {};
        state.autoPlays = 0;
        return;
    }
    // A track silenced by mute or a solo contributes no lanes, exactly as its muted lanes would: channels with
    // nothing playing hold their last value, pitch bend and pressure rest at 0 V.
    bool trackLanes = tp.audible && (mode == PlayMode::Launcher || followsArrangement(state));
    LaneClips clips;
    int clipCount = tp.audible ? lanesClips(tp, state, songTick, playTick, clips) : 0;
    std::array<float, kMaxPlayedLanes> target;
    std::array<bool, kMaxPlayedLanes> have{};
    auto take = [&](const LanePlayback& lane, float value) {
        size_t o = size_t(lane.output);
        have[o] = true;
        target[o] = value;
        state.autoLow[o] = lane.rangeMin;
        state.autoHigh[o] = lane.rangeMax;
        if (lane.slewMs != state.slewMs[o]) {
            state.slewMs[o] = lane.slewMs;
            state.slewAlpha[o] = lane.slewMs > 0
                                     ? float(1 - std::exp(-1000.0 * kControlBlock / (double(lane.slewMs) * sampleRate)))
                                     : 1.f;
        }
    };
    if (trackLanes)
        for (size_t k = 0; k < tp.lanes.size() && k < kMaxPlayedLanes; k++)
            take(tp.lanes[k], evaluateAt(tp.lanes[k].points, songTick, state.trackLaneCursor[k], tp.lanes[k].rest));

    // Modulate moves around the track lane's value, whatever stacked clips below did.
    std::array<float, kMaxPlayedLanes> trackTarget = target;
    std::array<bool, kMaxPlayedLanes> haveTrack = have;
    for (int i = 0; i < clipCount; i++) {
        auto [clipLanes, clipT] = clips[size_t(i)];
        for (size_t k = 0; k < clipLanes->lanes.size() && k < kMaxPlayedLanes; k++) {
            const LanePlayback& lane = clipLanes->lanes[k];
            float v = evaluateAt(lane.points, clipT, state.clipLaneCursor[k], lane.rest);
            size_t o = size_t(lane.output);
            if (haveTrack[o] && lane.combine == CombineMode::Modulate)
                target[o] = std::clamp(trackTarget[o] + v - 0.5f, 0.f, 1.f);
            else
                take(lane, v);
        }
    }
    // Modulators add onto the lanes (docs/DEVICES.md §3 "CV out").
    std::array<float, kMaxAutomationLanes> added{};
    std::array<bool, kMaxAutomationLanes> modulated{};
    if (tp.audible && state.chainInfo)
        for (const AutoModulation& r : state.chainInfo->autoRoutes) {
            size_t o = size_t(r.channel) & (kMaxAutomationLanes - 1);
            added[o] += r.source.amount * (*modStates)[size_t(r.source.slot)].out;
            modulated[o] = true;
        }
    // Channels with nothing playing hold their last value.
    state.autoPlays = 0;
    for (size_t o = 0; o < size_t(state.autoChannels); o++) {
        if (!have[o] && !modulated[o])
            continue;
        state.autoPlays = uint8_t(state.autoPlays | 1u << o);
        if (have[o])
            state.autoValue[o] += (target[o] - state.autoValue[o]) * state.slewAlpha[o];
        state.autoOut[o] = std::clamp(state.autoValue[o] + added[o], 0.f, 1.f);
        float volts = state.autoLow[o] + state.autoOut[o] * (state.autoHigh[o] - state.autoLow[o]);
        if (volts != state.autoVolts[o])
            state.autoChanges++;
        state.autoVolts[o] = volts;
    }
    // Pitch bend and pressure lanes rest at 0 V when nothing plays them, so a clip that ends leaves no bend behind.
    for (size_t o : {size_t(kPitchLaneSlot), size_t(kPressureLaneSlot)}) {
        float volts = 0;
        if (have[o]) {
            state.autoValue[o] += (target[o] - state.autoValue[o]) * state.slewAlpha[o];
            volts = state.autoLow[o] + state.autoValue[o] * (state.autoHigh[o] - state.autoLow[o]);
        }
        if (volts != state.autoVolts[o])
            state.autoChanges++;
        state.autoVolts[o] = volts;
    }
    // Fader and pan lanes: their value (0..1) while one plays; with none, the strip's own setting applies.
    for (size_t o : {size_t(kVolumeLaneSlot), size_t(kPanLaneSlot)}) {
        state.mixAutomated[o - kVolumeLaneSlot] = have[o];
        if (have[o])
            state.autoValue[o] += (target[o] - state.autoValue[o]) * state.slewAlpha[o];
    }
}

void Engine::writeAutomation(const TrackPlayback& tp, const TrackState& state, TrackFrame& frame) {
    frame.autoChannels = uint8_t(state.autoChannels);
    for (int o = 0; o < state.autoChannels; o++)
        frame.automation[o] = state.autoVolts[size_t(o)];
    // A control moving on an armed track plays over its lane, so you hear what you play.
    if (!playsLiveValues(tp) || state.liveAutoMask == 0)
        return;
    for (int o = 0; o < kMaxAutomationLanes; o++) {
        if (!(state.liveAutoMask >> o & 1))
            continue;
        for (int k = frame.autoChannels; k < o; k++)
            frame.automation[k] = 0;
        frame.autoChannels = uint8_t(std::max<int>(frame.autoChannels, o + 1));
        frame.automation[o] = state.liveAuto[size_t(o)];
    }
}

float Engine::pitchVolts(const TrackState& state, int v, bool live) const {
    const VoiceAllocator::Voice& voice = state.voices.voice(v);
    float volts = pitchToVolts(voice.pitch);
    if (state.glide[size_t(v)].any())
        volts = glidedVolts(state.glide[size_t(v)], volts, playTick);
    const NoteExtras* ex = state.voiceExtras[size_t(v)];
    if (ex && !ex->note.pitchExpr.empty())
        volts += expressionAt(ex->note.pitchExpr, curvePos(state, v, playTick), 0) / 12.f;
    volts += state.autoVolts[size_t(kPitchLaneSlot)]; // a pitch bend lane adds on
    if (live) {
        if (voice.id & chain::kLiveNote)
            volts += state.liveBend[size_t(v)] / 12.f;
        volts += state.liveChannelBend;
    }
    return volts;
}

void Engine::writePitch(const TrackPlayback& track, const TrackState& state, TrackFrame& frame) const {
    if (track.drum)
        return;
    bool live = playsLiveValues(track);
    for (int v = 0; v < state.voices.polyphony(); v++)
        if (((state.bendingVoices >> v) & 1) || state.glide[size_t(v)].any())
            frame.voct[v] = pitchVolts(state, v, live);
}

void Engine::writeFrame(const TrackPlayback& track, const TrackState& state, TrackFrame& frame) const {
    if (track.drum) {
        writeDrumFrame(track, state, frame);
        return;
    }
    const VoiceAllocator& voices = state.voices;
    frame.trackId = track.id.value;
    frame.channels = uint8_t(voices.polyphony());
    bool byChannel = false;
    writeAutomation(track, state, frame);
    bool live = playsLiveValues(track);
    // A voice that started since the last control tick reads its curves at their start; the clock may also have gone
    // back since then (a restart).
    double curvesAt = std::min(state.curveTick, playTick);
    for (int v = 0; v < voices.polyphony(); v++) {
        const VoiceAllocator::Voice& voice = voices.voice(v);
        frame.voct[v] = pitchVolts(state, v, live);
        frame.gate[v] = voices.gate(v) ? 10.f : 0.f;
        frame.vel[v] = voice.velocity * 10.f;
        frame.rel[v] = voice.releaseVelocity * 10.f;
        // A playhead channel's voices always say its channel, so an output on that channel keeps a steady count.
        frame.part[v] = state.voicePart[size_t(v)];
        frame.timbre[v] = 0;
        frame.press[v] = 0;
        if (const NoteExtras* ex = state.voiceExtras[size_t(v)]) {
            // Per-note curves across the note (EDITOR_UX §4.6); after it they hold their last value.
            float pos = curvePos(state, v, curvesAt);
            frame.timbre[v] = expressionAt(ex->note.timbreExpr, pos, 0) * 10.f;
            frame.press[v] = expressionAt(ex->note.pressureExpr, pos, 0) * 10.f;
        }
        // A pressure lane shows where it is above the note's own.
        frame.press[v] = std::max(frame.press[v], state.autoVolts[size_t(kPressureLaneSlot)]);
        if (live && (voice.id & chain::kLiveNote)) {
            frame.timbre[v] = state.liveTimbre[size_t(v)] * 10.f;
            frame.press[v] = std::max(frame.press[v], state.livePress[size_t(v)] * 10.f);
        }
        if (live)
            frame.press[v] = std::max(frame.press[v], state.liveChannelPress);
    }
    writeNoteCurves(track, state, frame);
    // A playhead channel's voices always say its channel (so an output on that channel keeps a steady count), and
    // which of them it has needed so far. One walk through the blocks.
    for (int b = 0; b < voices.blockTotal(); b++) {
        const VoiceAllocator::Block& block = voices.block(b);
        int used = voices.usedIn(b);
        byChannel = byChannel || block.part != 0;
        for (int i = 0; i < block.size; i++) {
            int v = block.start + i;
            if (block.part)
                frame.part[v] = block.part;
            frame.used[v] = i < used ? 1 : 0;
        }
    }
    frame.byChannel = byChannel;
}

} // namespace tessera

namespace tessera {

void Engine::writeDrumFrame(const TrackPlayback& track, const TrackState& state, TrackFrame& frame) const {
    // One channel per lane output: a gate (or trigger) with the lane's velocity and its note as pitch (for a Track
    // Out). `tune` carries the hit's own pitch alone (0 V = as the drum module is tuned), for Drum Out.
    frame.trackId = track.id.value;
    frame.byChannel = false;
    frame.channels = uint8_t(std::clamp(track.drumChannels, 1, kMaxVoices));
    writeAutomation(track, state, frame);
    frame.perVoice = 0;
    for (int c = 0; c < frame.channels; c++) {
        frame.tune[c] = 0;
        frame.gate[c] = 0;
        frame.rel[c] = 0;
        frame.timbre[c] = 0;
        frame.press[c] = 0;
        for (int k = 0; k < track.noteCurveCount; k++) {
            const TrackPlayback::NoteCurveOut& nc = track.noteCurves[size_t(k)];
            frame.noteCurve[nc.output][c] = nc.volts(0, false);
        }
    }
    // Velocity holds after the trigger; where lanes share an output, the one sounding wins. A hit's expression
    // curves play across its note (like a voice's), then hold their last value.
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < track.drumLanes.size(); i++) {
            int c = track.drumLanes[i].output;
            bool high = state.drums.gate(int(i));
            if (c >= frame.channels || (pass == 1 && !high))
                continue;
            frame.vel[c] = state.drums.velocity(int(i)) * 10.f;
            const TrackState::DrumCurve& curve = state.drumCurves[i];
            frame.tune[c] = curve.bend / 12.f;
            frame.voct[c] = pitchToVolts(track.drumLanes[i].pitch) + frame.tune[c];
            frame.timbre[c] = curve.timbre * 10.f;
            frame.press[c] = curve.press * 10.f;
            for (int k = 0; k < track.noteCurveCount; k++) {
                const TrackPlayback::NoteCurveOut& nc = track.noteCurves[size_t(k)];
                frame.noteCurve[nc.output][c] = nc.volts(curve.curves[size_t(nc.slot)], (curve.drawn >> nc.slot) & 1);
            }
            frame.part[c] = state.lanePart[i];
            if (high)
                frame.gate[c] = 10.f;
        }
    }
    int last = state.lastHitLane >= 0 && state.lastHitLane < int(track.drumLanes.size())
                   ? track.drumLanes[size_t(state.lastHitLane)].output
                   : -1;
    for (int k = 0; k < track.noteCurveCount; k++) {
        int o = track.noteCurves[size_t(k)].output;
        frame.perVoice |= uint8_t(1u << o);
        frame.automation[o] =
            last >= 0 && last < frame.channels ? frame.noteCurve[o][last] : track.noteCurves[size_t(k)].volts(0, false);
    }
}

void Engine::writeNoteCurves(const TrackPlayback& track, const TrackState& state, TrackFrame& frame) const {
    frame.perVoice = 0;
    if (track.noteCurveCount == 0)
        return;
    int voices = state.voices.polyphony();
    int latest = -1;
    for (int v = 0; v < voices; v++)
        if (state.voiceExtras[size_t(v)] || state.voices.gate(v))
            if (latest < 0 || state.voiceStart[size_t(v)] > state.voiceStart[size_t(latest)])
                latest = v;
    for (int k = 0; k < track.noteCurveCount; k++) {
        const TrackPlayback::NoteCurveOut& nc = track.noteCurves[size_t(k)];
        float* out = frame.noteCurve[nc.output];
        for (int v = 0; v < voices; v++) {
            const NoteExtras* ex = state.voiceExtras[size_t(v)];
            const std::vector<ExprPoint>* points = ex ? &ex->note.curveIn(nc.slot) : nullptr;
            if (!points || points->empty()) {
                out[v] = nc.volts(0, false);
                continue;
            }
            // Across the note, then holding its last value, as Timbre does.
            float pos = curvePos(state, v, std::min(state.curveTick, playTick));
            out[v] = nc.volts(expressionAt(*points, pos, 0), true);
        }
        frame.perVoice |= uint8_t(1u << nc.output);
        frame.automation[nc.output] = latest >= 0 ? out[latest] : nc.volts(0, false);
    }
}

} // namespace tessera
