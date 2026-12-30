#include "TesseraModule.hpp"

#include "OutputModuleBase.hpp"

#include <patch.hpp>

#include "../engine/ClockDivisions.hpp"
#include "../model/ClipAutomation.hpp"
#include "../model/DeviceCommands.hpp"
#include "../model/DeviceLookup.hpp"
#include "../model/Json.hpp"
#include "../model/LaneModulators.hpp"
#include "../model/Sends.hpp"
#include "../model/Serialize.hpp"
#include "../ui/ModuleUndo.hpp"
#include "CommandAction.hpp"
#include "Registry.hpp"

#include <algorithm>
#include <set>

namespace tessera {

namespace {

constexpr float kTriggerSeconds = 1e-3f;
constexpr float kBeatFlashSeconds = 0.05f;
constexpr double kHearSeconds = 0.04; // between snapshots while a live shape is dragged: soon enough for the ear
constexpr float kGateLow = 0.1f;
constexpr float kGateHigh = 1.f;
// Launcher state for the UI doesn't need every sample.
constexpr uint32_t kLauncherStatusDivision = 256; // about 190 times a second at 48 kHz: the screen needs no more
constexpr uint32_t kSlowTickSamples = 32; // samples between rounds of settings, buttons and lights
constexpr uint32_t kMapDivision = 16;     // mapped knobs follow automation at a 16th of the sample rate
// Rack knob mappings of modulators are told apart from lanes' by this bit (IDs never reach it).
constexpr uint64_t kModulatorKey = uint64_t(1) << 62;
constexpr uint32_t kSongModulatorColor = 0xFF8A3D; // the accent: song modulators belong to no track

} // namespace

namespace {

/// MAIN's tooltip, with the master's level as it plays.
struct MainPortInfo : rack::engine::PortInfo {
    std::string getDescription() override {
        auto* m = static_cast<TesseraModule*>(module);
        std::string text = "The master after its fader: every audio track mixed. 10 V is full scale (0 dB), as "
                           "Rack's Audio module expects";
        if (!m || !m->masterSounding())
            return text;
        const AudioPlayer& p = m->audioPlayer();
        float peak = std::max(p.masterLevel(0), p.masterLevel(1));
        char buf[96];
        snprintf(buf, sizeof buf, "Master after its fader: %.1f dB peak. ", double(gainToDb(peak / kFullScaleVolts)));
        return buf + text;
    }
};

} // namespace

TesseraModule::TesseraModule() : clockDivisionIndex(kDefaultClockDivision) {
    config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

    configButton(PLAY_PARAM, "Play / stop");
    configButton(RESET_PARAM, "Return to start");
    configSwitch(LOOP_PARAM, 0.f, 1.f, 0.f, "Loop", {"Off", "On"});
    configButton(TAP_PARAM, "Tap tempo");
    configParam(BPM_PARAM, float(Engine::kMinBpm), float(Engine::kMaxBpm), 120.f, "Tempo", " BPM");
    paramQuantities[BPM_PARAM]->displayPrecision = 4;
    configButton(SCENE_PREV_PARAM, "Previous scene");
    configButton(SCENE_NEXT_PARAM, "Next scene");
    configButton(SCENE_LAUNCH_PARAM, "Launch the selected scene");
    configButton(STOP_ALL_PARAM, "Stop all clips");
    configSwitch(MODE_PARAM, 0.f, 1.f, 0.f, "Plays", {"Clips", "Timeline"})->description =
        "Clips: tracks play the clips you launch. Timeline: tracks play the timeline until a launched clip takes "
        "them over";

    configInput(RESET_INPUT, "Reset")->description = "Trigger: return to the start (or loop start)";
    configInput(RUN_INPUT, "Run")->description = "Starts and stops the transport. Toggle or gate mode in the menu";
    configInput(SCENE_INPUT, "Scene select")->description = "Picks the scene LAUNCH starts: 0.1 V per scene, or "
                                                            "1 semitone per scene (set in the menu)";
    configInput(LAUNCH_INPUT, "Scene launch")->description = "Trigger: launches the selected scene";

    configOutput(CLOCK_OUTPUT, "Clock")->description = "Division set in the menu";
    configOutput(RESET_OUTPUT, "Reset")->description = "Trigger when the transport resets";
    configOutput(RUN_OUTPUT, "Run")->description = "High while playing";
    configOutput(EOC_OUTPUT, "Loop end")->description = "Trigger each time the loop wraps";
    configOutput(BAR_OUTPUT, "Bar")->description = "Trigger on every bar";
    configOutput(CLICK_OUTPUT, "Click")->description = "Trigger on every beat: 10 V on the downbeat, 5 V otherwise";
    configOutput<MainPortInfo>(MAIN_L_OUTPUT, "MAIN left");
    configOutput<MainPortInfo>(MAIN_R_OUTPUT, "MAIN right");

    configLight(PLAY_LIGHT, "Playing");
    configLight(BEAT_LIGHT, "Beat");
    configLight(LAUNCH_LIGHT, "Scene launch queued");
    configLight(MODE_LIGHT, "Timeline plays");
    configButton(REC_PARAM, "Record")->description =
        "Stopped: count in (menu) and record. Playing: punch in. Recording: punch out";
    configInput(REC_VOCT_INPUT, "Record V/OCT")->description = "Pitch of the notes to record, per poly channel";
    configInput(REC_GATE_INPUT, "Record gate")->description = "A note per poly channel while high (above 1 V)";
    configInput(ROLL_IN_L_INPUT, "Audio IN left")->description = "For an audio track set to record from Roll IN";
    configInput(ROLL_IN_R_INPUT, "Audio IN right")->description = "Follows left when only left is patched";
    configInput(REC_VEL_INPUT, "Record velocity")->description = "0-10 V per poly channel; 8 V without a cable";
    configInput(AUTO_REC_INPUT, "Automation record")->description =
        "Poly: channel N is recorded into armed lanes on AUTO channel N whose source is this input";
    configLight(REC_LIGHT, "Recording");
    configButton(FILL_PARAM, "Fill (hold)")->description = "Notes set to play on Fill (or Not fill) follow it";
    configInput(FILL_INPUT, "Fill")->description = "Gate: on while high, together with the FILL button";
    configInput(CLOCK_INPUT, "Clock")->description =
        "External clock (24 PPQN by default, see the menu): while patched, the tempo and the song position follow it";
    configLight(FILL_LIGHT, "Fill");
    launcherStatusDivider.setDivision(kLauncherStatusDivision);
    mapDivider.setDivision(kMapDivision);
    engine.setRecordQueue(&recordEvents);

    songData = makeDefaultSong();
    publish(ChangeSet::all());
    launchFirstClips();
}

void TesseraModule::launchFirstClips() {
    launch({LaunchEvent::Kind::Reset, 0, 0, true, false});
    // In Arranger mode tracks start on the arrangement instead.
    if (playMode() == PlayMode::Arranger)
        return;
    for (const Track& t : songData.tracks)
        for (size_t i = 0; i < t.slots.size(); i++)
            if (t.slots[i].clip) {
                launch({LaunchEvent::Kind::Slot, t.id.value, int(i), true, false});
                break;
            }
}

void TesseraModule::restoreLauncher(const json_t* launcherJ) {
    launch({LaunchEvent::Kind::Reset, 0, 0, true, false});
    size_t i;
    const json_t* entry;
    json_array_foreach(launcherJ, i, entry) {
        uint64_t track = uint64_t(json_integer_value(json_array_get(entry, 0)));
        int slot = int(json_integer_value(json_array_get(entry, 1)));
        launch({LaunchEvent::Kind::Slot, track, slot, true, false});
    }
}

LauncherStatus TesseraModule::launcherStatus(TrackId track) const {
    LauncherStatus status;
    int slot = slots.slotOf(track);
    if (slot < 0)
        return status;
    const LauncherSlot& s = launcherSlots[size_t(slot)];
    if (s.track.load(std::memory_order_relaxed) != track.value)
        return status;
    status.playing = s.playing.load(std::memory_order_relaxed);
    status.queued = s.queued.load(std::memory_order_relaxed);
    status.position = s.position.load(std::memory_order_relaxed);
    status.overridden = s.overridden.load(std::memory_order_relaxed);
    status.onTimeline = s.onTimeline.load(std::memory_order_relaxed);
    status.elapsed = s.elapsed.load(std::memory_order_relaxed);
    status.actionElapsed = s.actionElapsed.load(std::memory_order_relaxed);
    status.queuedClipTime = s.queuedClipTime.load(std::memory_order_relaxed);
    for (size_t k = 0; k < status.heads.size(); k++)
        status.heads[k] = s.heads[k].load(std::memory_order_relaxed);
    return status;
}

bool TesseraModule::anyTrackOverridden() const {
    for (const Track& t : songData.tracks)
        if (launcherStatus(t.id).overridden)
            return true;
    return false;
}

void TesseraModule::setPlayMode(PlayMode mode) {
    float value = mode == PlayMode::Arranger ? 1.f : 0.f;
    setParamWithUndo(MODE_PARAM, value, mode == PlayMode::Arranger ? "Play the timeline" : "Play the clips");
}

void TesseraModule::setRecordArrangement(bool on) {
    if (on == captureArmed.load())
        return;
    captureArmed.store(on);
    captureSawPlaying = false;
    if (!on)
        commitCapture();
}

void TesseraModule::setRecordSettings(const RecordSettings& settings) {
    recorder.settings = settings;
    countInBars.store(settings.countInBars);
    metronomeMode.store(int(settings.metronome));
    metronomeGain.store(dbToGain(settings.metronomeDb));
    liveToKey.store(settings.toKey);
    newControlLanes.store(settings.newControlLanes);
    replaceTakes.store(settings.arranger == ArrangerRecordMode::Replace);
    mpeInput.store(settings.mpe);
}

void TesseraModule::Host::launchAt(TrackId track, int slot, double playTick) {
    LaunchEvent e{LaunchEvent::Kind::Slot, track.value, slot, true, false};
    e.at = playTick;
    m.launch(e);
}

void TesseraModule::readRecordInputs(const ProcessArgs& args) {
    int channels = inputs[REC_GATE_INPUT].getChannels();
    // Nothing patched and no CV note held from before: no note can start or end.
    bool anyHigh = false;
    bool velocityPatched = inputs[REC_VEL_INPUT].isConnected();
    CvNoteInput::Events cvEvents;
    for (int c = 0; c < kMaxVoices && (channels > 0 || recGateHeld); c++) {
        float gate = c < channels ? inputs[REC_GATE_INPUT].getVoltage(c) : 0.f;
        float velocity = velocityPatched ? std::clamp(inputs[REC_VEL_INPUT].getPolyVoltage(c) / 10.f, 0.f, 1.f) : 0.8f;
        int n = recCv.process(c, gate, inputs[REC_VOCT_INPUT].getPolyVoltage(c), velocity, cvEvents);
        anyHigh |= recCv.held(c);
        for (int i = 0; i < n; i++) {
            const CvNoteInput::Event& e = cvEvents[size_t(i)];
            LiveNote note;
            note.source = LiveSource::Cv;
            note.channel = e.channel;
            note.pitch = e.pitch;
            note.velocity = e.velocity;
            note.on = e.on;
            engine.liveNote(note);
        }
    }
    recGateHeld = anyHigh;

    bool mpe = mpeInput.load(std::memory_order_relaxed);
    if (mpe != midiReaderMpe) {
        midiReader.setMpe(mpe);
        midiReaderMpe = mpe;
    }
    rack::midi::Message& msg = midiMessage;
    // No device picked, nothing can arrive: the queue (which takes a lock) isn't asked.
    while (midiIn.device && midiIn.tryPop(&msg, args.frame)) {
        std::array<MidiEvent, MidiReader::kMaxEvents> events;
        int n = midiReader.read(msg.bytes.data(), int(msg.bytes.size()), events);
        for (int i = 0; i < n; i++)
            playMidiEvent(events[size_t(i)]);
    }
}

void TesseraModule::playMidiEvent(const MidiEvent& e) {
    switch (e.kind) {
    case MidiEvent::Kind::NoteOn:
    case MidiEvent::Kind::NoteOff: {
        LiveNote n;
        n.source = LiveSource::Midi;
        n.channel = e.channel;
        n.partChannel = int8_t(e.part);
        n.pitch = e.pitch;
        n.velocity = e.value;
        n.on = e.kind == MidiEvent::Kind::NoteOn;
        engine.liveNote(n);
        return;
    }
    case MidiEvent::Kind::NoteValue:
    case MidiEvent::Kind::ChannelValue: {
        LiveValue v;
        v.source = LiveSource::Midi;
        v.channel = e.channel;
        v.partChannel = int8_t(e.part);
        v.perNote = e.kind == MidiEvent::Kind::NoteValue;
        v.pitch = e.pitch;
        v.curve = e.curve;
        v.value = e.value;
        switch (e.control) {
        case ChannelControl::PitchBend:
            v.control = {MidiControl::Kind::PitchBend, 0};
            break;
        case ChannelControl::Pressure:
            v.control = {MidiControl::Kind::Pressure, 0};
            break;
        case ChannelControl::Cc:
            v.control = {MidiControl::Kind::Cc, e.cc};
            break;
        }
        if (!v.perNote) {
            lastMidiControl.store(uint32_t(v.control.kind) << 8 | v.control.cc, std::memory_order_relaxed);
            midiMoves.fetch_add(1, std::memory_order_release);
        }
        engine.liveValue(v);
        return;
    }
    }
}

void TesseraModule::applyInputSolo() {
    const std::vector<OutputModuleBase*>& outputs = Registry::get().outputsOf(id);
    for (OutputModuleBase* o : outputs) {
        const Track* t = songData.findTrack(o->boundTrack());
        bool anySolo = t && t->clips.solo;
        for (OutputModuleBase* other : outputs)
            anySolo |= other->boundTrack() == o->boundTrack() && other->sourceSetting().solo;
        o->setHeardBySolo(!anySolo || o->sourceSetting().solo);
    }
}

void TesseraModule::uiStep() {
    applyInputSolo();
    clipControlStep();
    snapshots.collect();
    sourcesStep();
    audioStep();
    captureStep();
    hearLiveShape();
    syncMappings();
    if (learning()) {
        learnMovedControl();
        if (learning())
            learnTouchedParam();
    }
    recordAutomation();
    RecordEvent recordEvent;
    while (recordEvents.pop(recordEvent)) {
        // Every live note also comes once without a track (the capture copy): that one is what step input hears.
        constexpr size_t kMaxLiveInput = 256;
        bool captureCopy = recordEvent.kind == RecordEvent::Kind::Note && recordEvent.track == 0;
        if (captureCopy)
            inputKeys.note(recordEvent.pitch, recordEvent.inPitch, recordEvent.on);
        if (captureCopy && liveInput.size() < kMaxLiveInput)
            liveInput.push_back(recordEvent);
        recorder.handle(recordEvent);
    }
    recorder.update(playTicks());
    if (!captureArmed.load() && captureBuilder.empty())
        return;
    drainCapture();
    if (captureArmed.load()) {
        // Recording ends with the transport.
        if (playing())
            captureSawPlaying = true;
        else if (captureSawPlaying)
            setRecordArrangement(false);
    }
}

void TesseraModule::setupAudioFolder() {
    if (id < 0)
        return;
    std::string folder = createPatchStorageDirectory();
    if (folder != audioFolder) {
        audioFolder = folder;
        // A pasted copy finds its files in the original's patch storage: Rack copies them on duplicate, not on
        // paste (DECISIONS §102). A pasted module has no ID while its data loads, so this happens here, on add.
        if (savedId >= 0 && savedId != id)
            copyMissingFiles(songData, rack::system::join(APP->patch->autosavePath, "modules", std::to_string(savedId)),
                             audioFolder);
        // Loading a patch (nothing to undo yet) drops files no source uses: "Remove unused audio" leaves them for
        // undo until then.
        if (!APP->history->canUndo() && !savedByNewerVersion)
            removeUnusedFiles(songData, audioFolder);
    }
    if (!audio)
        audio = std::make_unique<AudioStore>();
    audio->setFolder(audioFolder);
}

void TesseraModule::audioStep() {
    audioSnapshots.collect();
    MixPlan plan = currentMixPlan();
    if (!audio) {
        if (!hasAudio(songData) && plan.returns.empty()) {
            // No snapshot will follow to end them, and the headers draw what a hold says.
            if (releaseHolds) {
                player->releaseHolds();
                releaseHolds = false;
            }
            return;
        }
        setupAudioFolder();
        if (!audio)
            return;
    }
    if (float rate = audioRate.load(std::memory_order_relaxed); rate > 0)
        audio->setEngineRate(rate);
    if (revision != audioRevision)
        audio->sync(songData);

    // Renders follow the tempo once it has been steady for half a second (§5.2): while it moves, clips play the
    // quick version, like tape.
    double now = rack::system::getTime();
    double t = tempo() > 0 ? tempo() : 120;
    if (std::abs(t - tempoSeen) > 1e-6) {
        tempoSeen = t;
        tempoSettleAt = now;
    }
    bool settled = now - tempoSettleAt >= 0.5;
    bool tempoMoved = settled && std::abs(t - audioTempo) > 1e-6;
    // A cable on an output module's IN, or a track moving bus slot, changes what the player mixes.
    uint64_t planKey = 0;
    for (const MixPlan::Return& r : plan.returns)
        planKey = planKey * 1000003u + r.track.value * 131u + uint64_t(r.slot + 1) * 16 + (r.source ? 1 : 0) +
                  (r.hasIn ? 2 : 0) + (r.loop ? 4 : 0) + uint64_t(r.delay) * 7919u + uint64_t(r.lane + 1) * 104729u +
                  uint64_t(r.module) * 37u;
    for (const auto& [track, slot] : plan.busSlots)
        planKey = planKey * 1000003u + track.value * 31u + uint64_t(slot + 1);
    for (TrackId track : plan.inputSolo)
        planKey = planKey * 1000003u + track.value * 17u + 1;
    planKey = planKey * 1000003u + plan.hearClip.value * 7u + uint64_t(plan.hearTake + 2);
    bool planChanged = planKey != audioPlanKey;
    if (revision == audioRevision && audio->changes() == audioChanges && !tempoMoved && !planChanged) {
        if (releaseHolds) {
            player->releaseHolds();
            releaseHolds = false;
        }
        return;
    }
    audioRevision = revision;
    audioChanges = audio->changes();
    audioPlanKey = planKey;
    if (tempoMoved || audioTempo <= 0)
        audioTempo = t;

    // Keep a second longer what the last snapshot used and this one won't.
    std::vector<std::shared_ptr<const AudioBuffer>> keep;
    const AudioSnapshot* last = audioSnapshots.latest();
    AudioBuild build =
        buildAudioSnapshot(bounce ? songAsBounceHears(*bounce) : songData, *audio,
                           double(audioRate.load()) > 0 ? audioRate.load() : 48000, audioTempo, {}, plan);
    soundTracks.clear();
    soundGroups.clear();
    for (const GroupPlay& gp : build.snapshot->groups)
        soundGroups.push_back(GroupId(gp.id));
    for (const AudioTrackPlay& tp : build.snapshot->tracks)
        soundTracks.push_back(tp.id);
    if (last)
        for (const auto& b : last->buffers)
            if (!build.snapshot->holds(b.get()) && std::none_of(retiringBuffers.begin(), retiringBuffers.end(),
                                                                [&](const auto& r) { return r.first == b; }))
                retiringBuffers.push_back({b, now});
    retiringBuffers.erase(std::remove_if(retiringBuffers.begin(), retiringBuffers.end(),
                                         [&](const auto& r) { return now - r.second > 1.0; }),
                          retiringBuffers.end());
    for (const auto& r : retiringBuffers)
        if (!build.snapshot->holds(r.first.get()))
            build.snapshot->buffers.push_back(r.first);
    audio->want(build.wanted);
    if (std::any_of(build.snapshot->tracks.begin(), build.snapshot->tracks.end(),
                    [](const AudioTrackPlay& tp) { return tp.delay > 0; }))
        player->ensureDelays();
    audioSnapshots.publish(std::move(build.snapshot));
    if (releaseHolds) {
        player->releaseHolds();
        releaseHolds = false;
    }
}

MixPlan TesseraModule::currentMixPlan() const {
    MixPlan plan;
    for (const Track& t : songData.tracks)
        if (int slot = slots.slotOf(t.id); slot >= 0)
            plan.busSlots.push_back({t.id, slot});
    // Output modules whose jacks join their track's (or the master's) chain, in its order (§2, §8.3, DECISIONS §153).
    for (OutputModuleBase* o : orderedOutputs()) {
        for (const auto& [lane, slot] : o->activeSources())
            plan.returns.push_back({o->boundTrack(), slot, true, true, false, 0, lane, o->id});
        if (int slot = o->chainSlot(); slot >= 0) {
            bool loop = o->isLoop();
            plan.returns.push_back({o->boundTrack(), slot, false, o->activeReturn() >= 0, loop,
                                    loop ? o->loopDelay() : 0, -1, o->id});
        }
        if (o->sourceSetting().solo)
            plan.inputSolo.push_back(o->boundTrack());
    }
    plan.hearClip = heardClip;
    plan.hearTake = heardTake;
    return plan;
}

std::vector<OutputModuleBase*> TesseraModule::orderedOutputs() const {
    struct Found {
        int order;
        rack::math::Vec pos;
        OutputModuleBase* module;
    };
    std::vector<Found> found;
    for (OutputModuleBase* o : Registry::get().outputsOf(id)) {
        rack::math::Vec pos;
        if (APP->scene && APP->scene->rack)
            if (rack::app::ModuleWidget* w = APP->scene->rack->getModule(o->id))
                pos = w->box.pos;
        // Modules the user hasn't ordered yet come after the ordered ones.
        found.push_back({o->chainOrder() >= 0 ? o->chainOrder() : INT32_MAX, pos, o});
    }
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        if (a.order != b.order)
            return a.order < b.order;
        return a.pos.y != b.pos.y ? a.pos.y < b.pos.y : a.pos.x < b.pos.x;
    });
    std::vector<OutputModuleBase*> out;
    for (const Found& f : found)
        out.push_back(f.module);
    return out;
}

std::vector<OutputModuleBase*> TesseraModule::sourceModules(TrackId track) const {
    std::vector<OutputModuleBase*> out;
    for (OutputModuleBase* o : orderedOutputs())
        if (o->boundTrack() == track && (o->activeReturn() >= 0 || o->activeSource() >= 0))
            out.push_back(o);
    return out;
}

std::vector<OutputModuleBase*> TesseraModule::chainModules(TrackId track) const {
    std::vector<OutputModuleBase*> out;
    for (OutputModuleBase* o : orderedOutputs())
        if (o->boundTrack() == track && (o->chainSlot() >= 0 || o->activeSource() >= 0))
            out.push_back(o);
    return out;
}

void TesseraModule::loopsStep(const std::vector<std::pair<std::pair<int64_t, int>, std::pair<int64_t, int>>>& cables) {
    const std::vector<OutputModuleBase*>& outputs = Registry::get().outputsOf(id);
    // A loop's round trip: Tessera to its OUT is one sample, each cable one more, and its IN back to Tessera one.
    // So 3 samples for a cable from OUT straight to IN, and one more for each module on the way.
    std::map<int64_t, std::vector<int64_t>> next;
    for (const auto& [from, to] : cables)
        next[from.first].push_back(to.first);
    for (OutputModuleBase* o : outputs) {
        if (!o->isLoop())
            continue;
        std::set<int64_t> into; // modules with a cable into its IN
        std::vector<int64_t> frontier;
        bool direct = false;
        for (const auto& [from, to] : cables) {
            if (to.first == o->id && o->isInJack(to.second))
                into.insert(from.first);
            if (from.first == o->id && o->isOutJack(from.second)) {
                if (to.first == o->id && o->isInJack(to.second))
                    direct = true;
                else
                    frontier.push_back(to.first);
            }
        }
        int modules = direct ? 0 : -1;
        std::set<int64_t> seen{o->id};
        for (int depth = 1; modules < 0 && depth <= 16 && !frontier.empty(); depth++) {
            std::vector<int64_t> after;
            for (int64_t m : frontier) {
                if (!seen.insert(m).second)
                    continue;
                if (into.count(m)) {
                    modules = depth;
                    break;
                }
                for (int64_t n : next[m])
                    after.push_back(n);
            }
            frontier = std::move(after);
        }
        // No way back found (IN fed from elsewhere): count one module, the usual case.
        o->setLoopDelay(3 + (modules >= 0 ? modules : 1));
    }

    // Modules from a patch saved before the Mix existed played the dry sound and the return in full. Half Mix plays
    // that; an audio track whose Clips were turned down (the old way to hear only the effect) gets its Clips back
    // and a Mix that keeps the dry part where it was. Once a patch has settled, so the cables are there.
    if (!sourcesSeeded || rack::system::getTime() - sourcesSeededAt < 0.5)
        return;
    std::set<uint64_t> clipsBack;
    for (OutputModuleBase* o : outputs) {
        if (o->status() != BindingStatus::Bound || !o->takeLegacyMix())
            continue;
        if (!o->isLoop() || o->activeReturn() < 0) {
            o->setMix(1);
            continue;
        }
        const Track* t = songData.findTrack(o->boundTrack());
        if (!t)
            continue; // the master: half Mix is what it played
        if (t->type == TrackType::Audio) {
            float g = t->clips.use ? dbToGain(t->clips.db) : 0.f;
            if (g < 1) {
                o->setMix(1 - g / 2);
                clipsBack.insert(t->id.value);
            }
        } else if (!sendersTo(songData, t->id).empty()) {
            o->setMix(1); // what it was sent was never heard straight
        }
    }
    if (clipsBack.empty())
        return;
    for (Track& t : songData.tracks)
        if (clipsBack.count(t.id.value)) {
            t.clips.db = 0;
            t.clips.use = true;
        }
    publish(ChangeSet::all());
}

void TesseraModule::sourcesStep() {
    std::vector<OutputModuleBase*> outputs = Registry::get().outputsOf(id);
    if (outputs.empty() && sourcesSeen.empty())
        return;
    // Which output port feeds each input: the same cable into two INs of one track counts once (§7.8).
    std::map<std::pair<int64_t, int>, std::pair<int64_t, int>> feeds;
    std::vector<std::pair<std::pair<int64_t, int>, std::pair<int64_t, int>>> cables;
    for (int64_t cableId : APP->engine->getCableIds())
        if (rack::engine::Cable* c = APP->engine->getCable(cableId))
            if (c->inputModule && c->outputModule) {
                feeds[{c->inputModule->id, c->inputId}] = {c->outputModule->id, c->outputId};
                cables.push_back({{c->outputModule->id, c->outputId}, {c->inputModule->id, c->inputId}});
            }
    loopsStep(cables);
    std::vector<TrackId> tracks;
    for (const Track& t : songData.tracks)
        tracks.push_back(t.id);
    tracks.push_back(songData.master.id);
    std::map<uint64_t, std::vector<int64_t>> seen;
    for (TrackId track : tracks) {
        std::vector<OutputModuleBase*> mods = sourceModules(track);
        std::set<std::pair<int64_t, int>> ports;
        std::vector<int64_t> counted;
        for (OutputModuleBase* o : mods) {
            std::optional<std::pair<int64_t, int>> port;
            for (int input : {0, 1})
                if (!port)
                    if (auto it = feeds.find({o->id, input}); it != feeds.end())
                        port = it->second;
            bool twice = port && o->activeSource() < 0 && !o->isLoop() && !ports.insert(*port).second;
            o->setCountedOnce(twice);
            // An effect loop isn't a second source: it works on the sound, it doesn't add one.
            if (!twice && !o->isLoop())
                counted.push_back(o->id);
        }
        if (!counted.empty())
            seen[track.value] = counted;
    }
    // A new second source plays at once, with a toast. Clips count as the first source of an audio track. Output
    // modules of a patch that just loaded find their Tessera over the first frames: that is no news.
    double now = rack::system::getTime();
    if (!sourcesSeeded)
        sourcesSeededAt = now;
    if (sourcesSeeded && now - sourcesSeededAt > 1.5)
        for (const auto& [track, mods] : seen) {
            const Track* t = songData.findTrack(TrackId(track));
            int clips = t && t->type == TrackType::Audio ? 1 : 0;
            auto before = sourcesSeen.find(track);
            size_t had = before == sourcesSeen.end() ? 0 : before->second.size();
            int count = clips + int(mods.size());
            if (mods.size() > had && count >= 2 && clips + int(had) >= 1) {
                int64_t newest = -1;
                for (int64_t m : mods)
                    if (before == sourcesSeen.end() ||
                        std::find(before->second.begin(), before->second.end(), m) == before->second.end())
                        newest = m;
                sourceNews = {sourceNews.serial + 1, TrackId(track), count, newest};
            }
        }
    sourcesSeen = std::move(seen);
    sourcesSeeded = true;
}

bool TesseraModule::makesSound() const {
    if (hasAudio(songData))
        return true;
    MixPlan plan = currentMixPlan();
    return std::any_of(plan.returns.begin(), plan.returns.end(),
                       [](const MixPlan::Return& r) { return r.hasIn || r.source; });
}

int TesseraModule::soundIndex(TrackId track) const {
    for (size_t i = 0; i < soundTracks.size(); i++)
        if (soundTracks[i] == track)
            return int(i);
    return -1;
}

TesseraModule::AudioDropResult TesseraModule::importAudioFiles(const std::vector<std::string>& paths,
                                                               AudioDropTarget target) {
    AudioDropResult result;
    setupAudioFolder();
    if (!audio)
        return result;
    double songTempo = tempo() > 0 ? tempo() : params[BPM_PARAM].getValue();
    std::vector<ImportedAudio> files;
    std::vector<std::string> storedFiles;
    bool firstLoop = songData.clips.empty();
    for (const std::string& path : paths) {
        AudioImport imp = audio->importFile(path, songTempo, songData.timeSig);
        std::string name = rack::system::getFilename(path);
        if (!imp.ok) {
            result.failed.push_back(name);
            continue;
        }
        ImportedAudio f;
        f.source = imp.source;
        f.loop = imp.guess.loop;
        f.sound = imp.guess.sound;
        f.follow = imp.guess.oneShot ? TempoFollow::Off : TempoFollow::Stretch;
        f.tempo = imp.guess.bpm > 0 ? imp.guess.bpm : songTempo;
        // The first loop in an empty song sets the song tempo, so the loop plays as it was made (§5.5).
        if (firstLoop && files.empty() && !imp.guess.oneShot && imp.guess.loop && imp.guess.bpm > 0 &&
            std::abs(imp.guess.bpm - songTempo) > 1e-6) {
            result.tempoSet = true;
            result.oldTempo = songTempo;
            result.newTempo = std::clamp(imp.guess.bpm, Engine::kMinBpm, Engine::kMaxBpm);
        }
        files.push_back(f);
        storedFiles.push_back(f.source.file);
        result.imported.push_back(name);
    }
    if (files.empty())
        return result;
    CommandPtr command = importAudio(songData, files, target, ids(), &result.made);
    if (!command)
        return result;
    NoteSelection before = editorState.selection;
    command->apply(songData);
    publish(command->changes());
    // The new sources take the samples decoded at drop time, so they play at once.
    audio->sync(songData);
    auto* complex = new rack::history::ComplexAction;
    complex->name = command->name();
    complex->push(new CommandAction(id, std::move(command), before, editorState.selection));
    if (result.tempoSet) {
        params[BPM_PARAM].setValue(float(result.newTempo));
        auto* change = new rack::history::ParamChange;
        change->name = "set tempo";
        change->moduleId = id;
        change->paramId = BPM_PARAM;
        change->oldValue = float(result.oldTempo);
        change->newValue = float(result.newTempo);
        complex->push(change);
    }
    APP->history->push(complex);
    return result;
}

void TesseraModule::applyDawProject(dawImport::Imported& in, const std::map<uint64_t, std::string>& files) {
    setupAudioFolder();
    int unread = 0;
    for (const dawImport::AudioFile& f : in.audio) {
        auto path = files.find(f.source.value);
        AudioSource* source = nullptr;
        for (AudioSource& s : in.song.audioSources)
            if (s.id == f.source)
                source = &s;
        if (!source)
            continue;
        AudioImport imp;
        if (audio && path != files.end())
            imp = audio->importFile(path->second, in.tempo, in.song.timeSig);
        if (!imp.ok) {
            unread++;
            continue; // the clip stays, showing its file as missing, so Find in a folder can bring it back
        }
        // The project counted frames at the rate it names; the file's own rate wins.
        double declared = f.sampleRate > 0 ? f.sampleRate : imp.source.sampleRate;
        double ratio = declared > 0 ? imp.source.sampleRate / declared : 1;
        AudioSourceId id = source->id;
        std::string name = source->name;
        *source = imp.source;
        source->id = id;
        source->name = name;
        if (std::abs(ratio - 1) > 1e-9)
            for (auto& [cid, clip] : in.song.clips)
                if (clip.audio && clip.audio->source == id) {
                    clip.audio->sourceStart = std::llround(double(clip.audio->sourceStart) * ratio);
                    for (WarpMarker& w : clip.audio->warps)
                        w.frame = std::llround(double(w.frame) * ratio);
                }
    }
    if (unread > 0)
        in.leftOut.push_back(unread == 1 ? "1 audio file couldn't be read: its clips show it missing"
                                         : std::to_string(unread) + " audio files couldn't be read: their clips show "
                                                                    "them missing");
    json_t* data = dataToJson();
    json_object_set_new(data, "song", songToJson(in.song));
    json_object_set_new(data, "projectPath", json_string(""));
    float bpm = float(std::clamp(in.tempo, Engine::kMinBpm, Engine::kMaxBpm));
    // A project arranged on its timeline plays it; one with only scenes plays the clips.
    bool timeline = std::any_of(in.song.tracks.begin(), in.song.tracks.end(),
                                [](const Track& t) { return !t.arrangement.empty(); });
    withModuleUndo(this, "import DAWproject", [&] {
        dataFromJson(data);
        params[BPM_PARAM].setValue(bpm);
        params[MODE_PARAM].setValue(timeline ? 1.f : 0.f);
    });
    json_decref(data);
    if (audio)
        audio->sync(songData);
}

bool TesseraModule::relinkAudioSource(AudioSourceId id, const std::string& path) {
    setupAudioFolder();
    const AudioSource* before = songData.findSource(id);
    if (!audio || !before)
        return false;
    double songTempo = tempo() > 0 ? tempo() : params[BPM_PARAM].getValue();
    AudioImport imp = audio->importFile(path, songTempo, songData.timeSig);
    if (!imp.ok)
        return false;
    AudioSource after = imp.source;
    after.id = id;
    after.tempo = before->tempo;
    after.volts = before->volts;
    perform(std::make_unique<SetAudioSource>(*before, after));
    return true;
}

bool TesseraModule::replaceAudioFile(ClipId clip, const std::string& path) {
    setupAudioFolder();
    if (!audio)
        return false;
    double songTempo = tempo() > 0 ? tempo() : params[BPM_PARAM].getValue();
    AudioImport imp = audio->importFile(path, songTempo, songData.timeSig);
    if (!imp.ok)
        return false;
    ImportedAudio f;
    f.source = imp.source;
    f.tempo = imp.guess.bpm > 0 ? imp.guess.bpm : 0;
    perform(tessera::replaceAudioFile(songData, clip, f, ids()));
    audio->sync(songData);
    return true;
}

void TesseraModule::drainCapture() {
    CaptureEvent e;
    while (captureEvents.pop(e))
        captureBuilder.add(e);
}

void TesseraModule::commitCapture() {
    drainCapture();
    captureBuilder.closeAll(playheadTicks());
    std::vector<CapturedSegment> segments = captureBuilder.take();
    perform(recordArrangement(songData, segments, [this] { return songData.newId<ArrangementId>(); }));
}

TesseraModule::~TesseraModule() {
    Registry::get().removeSource(this);
    for (OwnedHandle& h : handles)
        APP->engine->removeParamHandle(h.handle.get());
}

// ---- Parameter mapping ----------------------------------------------------------------------------------------

void TesseraModule::startLearnForClip(TrackId track) {
    learnLane = AutomationId();
    learnModulator = ModulatorId();
    learnTrack = track;
    if (APP->scene && APP->scene->rack)
        APP->scene->rack->touchedParam = nullptr;
}

CommandPtr TesseraModule::learnTrackCommand(const ParamTarget& target) {
    const Track* track = songData.findTrack(learnTrack);
    learnTrack = TrackId();
    if (!track || target.moduleId == id)
        return nullptr;
    if (const AutomationEnvelope* lane = laneTurning(*track, target)) {
        editor().showClipControl(*lane);
        return nullptr;
    }
    int output = freeClipOutput(songData, track->id);
    if (output < 0) {
        fileMessage = "All 8 AUTO channels are in use on this track";
        return nullptr;
    }
    AutomationEnvelope lane = makeLane(newId<AutomationId>(), output, 0);
    lane.name = targetName(target);
    lane.targets.push_back(target);
    editor().showClipControl(lane);
    return addLane(songData, LaneOwner::ofTrack(track->id), lane);
}

void TesseraModule::startLearn(ModulatorId modulator) {
    learnLane = AutomationId();
    learnTrack = TrackId();
    learnModulator = modulator;
    if (APP->scene && APP->scene->rack)
        APP->scene->rack->touchedParam = nullptr;
}

void TesseraModule::startLearn(LaneOwner owner, AutomationId lane) {
    learnModulator = ModulatorId();
    learnTrack = TrackId();
    learnOwner = owner;
    learnLane = lane;
    learnMidiMoves = midiMoves.load(std::memory_order_relaxed);
    // Only a knob touched from now on counts.
    if (APP->scene && APP->scene->rack)
        APP->scene->rack->touchedParam = nullptr;
}

std::string TesseraModule::targetName(const ParamTarget& t) {
    rack::engine::Module* m = APP->engine->getModule(t.moduleId);
    if (!m || t.paramId < 0 || t.paramId >= int(m->paramQuantities.size()))
        return "(missing module)";
    std::string module = m->model ? m->model->name : "Module";
    return module + " · " + m->paramQuantities[size_t(t.paramId)]->getLabel();
}

bool TesseraModule::targetTakenOver(AutomationId lane, int index) const {
    uint64_t key = lane.value * 4 + uint64_t(index);
    for (const OwnedHandle& h : handles)
        if (h.key == key)
            return h.handle->moduleId < 0;
    return false;
}

void TesseraModule::learnTouchedParam() {
    rack::app::ParamWidget* touched = APP->scene->rack->getTouchedParam();
    rack::engine::ParamQuantity* pq = touched ? touched->getParamQuantity() : nullptr;
    if (!pq || !pq->module)
        return;
    APP->scene->rack->touchedParam = nullptr;
    CommandPtr command;
    ParamTarget target;
    target.moduleId = pq->module->id;
    target.paramId = pq->paramId;
    if (learnModulator.valid()) {
        ModulatorId modulator = learnModulator;
        learnModulator = ModulatorId();
        if (pq->module == this)
            return;
        Modulation route;
        route.kind = Modulation::Kind::RackKnob;
        route.knob = target;
        route.amount = 1;
        command = addRoute(songData, modulator, route);
    } else if (learnTrack.valid()) {
        command = learnTrackCommand(target);
    } else {
        command = learnLaneCommand(target);
    }
    if (!command)
        return;
    // Rack allows one mapping per knob: say so before taking it from another one (DESIGN.md §6).
    rack::engine::ParamHandle* other = APP->engine->getParamHandle(target.moduleId, target.paramId);
    bool ours = false;
    for (const OwnedHandle& h : handles)
        ours |= h.handle.get() == other;
    if (!other || ours) {
        perform(std::move(command));
        return;
    }
    auto shared = std::make_shared<CommandPtr>(std::move(command));
    rack::ui::Menu* menu = rack::createMenu();
    menu->addChild(rack::createMenuLabel("This knob is already mapped" +
                                         (other->text.empty() ? std::string() : " (" + other->text + ")")));
    menu->addChild(rack::createMenuItem("Take it over", "", [this, shared] { perform(std::move(*shared)); }));
    menu->addChild(rack::createMenuItem("Cancel", "", [] {}));
}

CommandPtr TesseraModule::learnLaneCommand(const ParamTarget& target) {
    LaneOwner owner = learnOwner;
    AutomationId laneId = learnLane;
    learnLane = AutomationId();
    const AutomationEnvelope* lane = findLane(songData, owner, laneId);
    // Knobs are mapped on track lanes only; a clip lane plays its track lane's knobs.
    if (!lane || !owner.track.valid() || target.moduleId == id || lane->targets.size() >= 4)
        return nullptr;
    for (const ParamTarget& t : lane->targets)
        if (t.moduleId == target.moduleId && t.paramId == target.paramId)
            return nullptr;
    AutomationEnvelope next = *lane;
    // A lane still named by its channel takes its first knob's name.
    if (next.targets.empty() && next.name == "Auto " + std::to_string(next.outputIndex + 1))
        next.name = targetName(target);
    next.targets.push_back(target);
    // Touching a knob makes it the source: it is what the lane records from now.
    next.midi = MidiControl();
    next.source = AutoSource::Knob;
    return replaceLane(songData, owner, next, "Map " + targetName(target));
}

void TesseraModule::learnMovedControl() {
    if (!learnLane.valid() || midiMoves.load(std::memory_order_acquire) == learnMidiMoves)
        return;
    uint32_t key = lastMidiControl.load(std::memory_order_relaxed);
    MidiControl control{MidiControl::Kind(key >> 8), uint8_t(key & 127)};
    const AutomationEnvelope* lane = findLane(songData, learnOwner, learnLane);
    LaneOwner owner = learnOwner;
    learnLane = AutomationId();
    if (!lane || !control.valid())
        return;
    AutomationEnvelope next = *lane;
    next.midi = control;
    perform(replaceLane(songData, owner, next, "Record " + midiControlName(control)));
}

bool TesseraModule::readPartSource(TrackId track, uint64_t part, bool pan, float& value) const {
    std::optional<float> held;
    for (int k = 0; k < kDrumInputs && !held; k++)
        if (part == SendFrom::ofLane(k).key())
            if (std::optional<Channel> c = drumInputHold(track, k))
                held = pan ? c->pan : c->volumeDb;
    if (!held && part == SendFrom::clips().key() && !pan) {
        float gain;
        if (player->heldClips(track.value, gain))
            held = gainToDb(gain);
    }
    if (!held)
        for (OutputModuleBase* o : sourceModules(track))
            if (part == SendFrom::input(o->id).key())
                held = pan ? o->heldSourcePan() : o->heldSourceLevel();
    if (!held)
        return false;
    value = pan ? (*held + 1) / 2 : faderPosOfDb(*held);
    return true;
}

bool TesseraModule::readAutomationSource(const AutomationEnvelope& lane, float& value) const {
    if (lane.drive == LaneDrive::Send) {
        // A send knob or a Show sends fader, only while the mouse drags it.
        for (const Track& t : songData.tracks)
            for (const AutomationEnvelope& l : t.automation)
                if (l.id == lane.id) {
                    float gain;
                    if (!player->heldSend(t.id.value, lane.sendTo.value, gain, lane.part))
                        return false;
                    value = faderPosOfDb(gainToDb(gain));
                    return true;
                }
        return false;
    }
    if (lane.drive == LaneDrive::Volume || lane.drive == LaneDrive::Pan) {
        // The track's own fader or pan, only while the mouse drags it: let go, and the lane plays again.
        bool pan = lane.drive == LaneDrive::Pan;
        TrackId track;
        for (const Track& t : songData.tracks) {
            for (const AutomationEnvelope& l : t.automation)
                if (l.id == lane.id)
                    track = t.id;
            if (const Clip* c = playingClip(t))
                for (const AutomationEnvelope& l : c->automation)
                    if (l.id == lane.id)
                        track = t.id;
        }
        float held;
        if (!track.valid())
            return false;
        if (lane.part != 0)
            return readPartSource(track, lane.part, pan, value);
        if (!player->held(track.value, pan, held))
            return false;
        value = pan ? (held + 1) / 2 : faderPosOfDb(gainToDb(held));
        return true;
    }
    if (lane.paramTarget.valid()) {
        // A device knob: where the mouse holds it; let go, it stays where the hand left it. Write mode also
        // records a knob nobody has touched yet, at the value it plays.
        if (holds(lane.paramTarget)) {
            value = heldKnobValue.load(std::memory_order_relaxed);
            return true;
        }
        auto it = laneValues.find(lane.id.value);
        if (it != laneValues.end()) {
            value = it->second;
            return true;
        }
        if (lane.recordMode != AutoRecordMode::Write)
            return false;
        value = liveKnob(lane.paramTarget);
        return true;
    }
    if (lane.source == AutoSource::Cv) {
        int channel = lane.recInput >= 0 ? lane.recInput : lane.outputIndex;
        if (channel >= autoRecChannels.load(std::memory_order_relaxed))
            return false;
        value = std::clamp(fromVolts(lane, autoRecVolts[size_t(channel)].load()), 0.f, 1.f);
        return true;
    }
    if (lane.targets.empty())
        return false;
    const ParamTarget& t = lane.targets.front();
    rack::engine::Module* m = APP->engine->getModule(t.moduleId);
    if (!m || t.paramId < 0 || t.paramId >= int(m->paramQuantities.size()) || t.max == t.min)
        return false;
    // Back through the target's own range, so playback turns the knob to where it was recorded.
    float scaled = m->paramQuantities[size_t(t.paramId)]->getScaledValue();
    value = std::clamp((scaled - t.min) / (t.max - t.min), 0.f, 1.f);
    return true;
}

const Clip* TesseraModule::playingClip(const Track& t) const {
    int playing = launcherStatus(t.id).playing;
    if (playing < 0 || playing >= int(t.slots.size()) || !t.slots[size_t(playing)].clip)
        return nullptr;
    return songData.findClip(*t.slots[size_t(playing)].clip);
}

std::vector<const AutomationEnvelope*> TesseraModule::recordableLanes(const Track& t) const {
    std::vector<const AutomationEnvelope*> out;
    if (!t.armed)
        return out;
    // MIDI lanes record what the engine hears; these are read here, each UI frame.
    auto recordable = [](const AutomationEnvelope& l) { return !l.noRecord && !l.midi.valid(); };
    // The playing clip's device knob, fader and pan lanes record too (they move things only that clip moves).
    auto ofClip = [](const AutomationEnvelope& l) {
        return l.paramTarget.valid() || ((l.drive == LaneDrive::Volume || l.drive == LaneDrive::Pan) && l.part == 0);
    };
    if (const Clip* c = playingClip(t))
        for (const AutomationEnvelope& l : c->automation)
            if (recordable(l) && ofClip(l))
                out.push_back(&l);
    // The clip's own lane takes the move: the track's lane for the same thing would write it twice.
    size_t clipLanes = out.size();
    for (const AutomationEnvelope& l : t.automation)
        if (recordable(l) && std::none_of(out.begin(), out.begin() + std::ptrdiff_t(clipLanes),
                                          [&](const AutomationEnvelope* o) { return sameTarget(*o, l); }))
            out.push_back(&l);
    return out;
}

void TesseraModule::recordAutomation() {
    bool rec = recording() && playing();
    if (!rec) {
        if (automationRecording) {
            // A knob recorded in Latch or Write mode stayed held after the mouse let go; the pass is over.
            for (const ParamRef& ref : recordedKnobs)
                if (holds(ref))
                    releaseKnob();
            laneValues.clear();
            recordedKnobs.clear();
            automationRecording = false;
        }
    } else {
        automationRecording = true;
        double seconds = rack::system::getTime();
        for (const Track& t : songData.tracks) {
            for (const AutomationEnvelope* lane : recordableLanes(t)) {
                float value;
                if (!readAutomationSource(*lane, value))
                    continue;
                laneValues[lane->id.value] = value;
                if (lane->paramTarget.valid() &&
                    std::find(recordedKnobs.begin(), recordedKnobs.end(), lane->paramTarget) == recordedKnobs.end())
                    recordedKnobs.push_back(lane->paramTarget);
                RecordEvent e;
                e.kind = RecordEvent::Kind::LaneValue;
                e.track = t.id.value;
                e.lane = lane->id.value;
                e.value = value;
                e.seconds = seconds;
                e.recording = e.playing = true;
                e.playTick = playTicks();
                e.songTick = playheadTicks();
                LauncherStatus status = launcherStatus(t.id);
                if (status.playing >= 0 && !std::isnan(status.elapsed)) {
                    e.slot = status.playing;
                    e.clipStart = e.playTick - status.elapsed;
                    e.clipTick = status.position;
                }
                recorder.handle(e);
            }
        }
    }
    int n = mapCount.load(std::memory_order_acquire);
    for (int i = 0; i < n; i++) {
        AutomationId lane(maps[size_t(i)].lane);
        // A mapped knob turned by hand while its lane records follows the hand, not the lane.
        maps[size_t(i)].paused.store(rec && recorder.laneWriting(lane), std::memory_order_relaxed);
    }
}

void TesseraModule::syncMappings() {
    retiredHandles.clear(); // process() stopped using these at least a frame ago
    if (mappedRevision == revision)
        return;
    mappedRevision = revision;

    struct Want {
        uint64_t key;
        ParamTarget target;
        int busSlot, output;
        bool active;
        uint32_t color;
        std::string text;
        int modSlot = -1;
        float amount = 0;
        bool bipolar = false;
    };
    std::vector<Want> wanted;
    for (const Track& t : songData.tracks) {
        for (const AutomationEnvelope& lane : t.automation) {
            // Without points anywhere on its channel, a fresh mapping mustn't yank the knob to the lane's rest. A
            // modulator sent to the channel moves it all the same.
            bool active = !lane.points.empty() ||
                          (drivesOutput(lane) && !laneModulators(songData, t.id, lane.outputIndex).empty());
            auto clipHasPoints = [&](ClipId id) {
                if (const Clip* c = songData.findClip(id))
                    for (const AutomationEnvelope& cl : c->automation)
                        active |= drivesOutput(cl) && cl.outputIndex == lane.outputIndex && !cl.points.empty();
            };
            for (const ClipSlot& slot : t.slots)
                if (slot.clip)
                    clipHasPoints(*slot.clip);
            for (const ArrangerClip& a : t.arrangement)
                clipHasPoints(a.clip);
            for (size_t k = 0; k < lane.targets.size() && k < 4; k++)
                wanted.push_back({lane.id.value * 4 + k, lane.targets[k], slots.slotOf(t.id), lane.outputIndex,
                                  active && !lane.mute, t.color, t.name + " · " + lane.name});
        }
    }

    // Modulators turning Rack knobs (docs/DEVICES.md §3 "CV out").
    forEachModulator(songData, [&](const Modulator& m, const ModulatorPlace& place) {
        int slot = snapshotBuilder.modulatorSlots().slotOf(m.id);
        const Track* track = place.level == ModLevel::Song ? nullptr : songData.findTrack(place.track);
        for (size_t k = 0; k < m.routes.size(); k++) {
            const Modulation& r = m.routes[k];
            if (r.kind != Modulation::Kind::RackKnob || slot < 0)
                continue;
            Want w{kModulatorKey | (m.id.value * 8 + k),
                   r.knob,
                   -1,
                   0,
                   true,
                   track ? track->color : kSongModulatorColor,
                   (track ? track->name : std::string("Song")) + " · " + m.name};
            w.modSlot = slot;
            w.amount = r.amount;
            w.bipolar = mods::bipolar(m.type, m.params.data());
            wanted.push_back(w);
        }
    });

    // Stop process() using the old table before handles change.
    mapCount.store(0, std::memory_order_release);
    std::vector<OwnedHandle> kept;
    for (OwnedHandle& h : handles) {
        bool still = std::any_of(wanted.begin(), wanted.end(), [&](const Want& w) { return w.key == h.key; });
        if (still) {
            kept.push_back(std::move(h));
        } else {
            APP->engine->removeParamHandle(h.handle.get());
            retiredHandles.push_back(std::move(h.handle));
        }
    }
    handles = std::move(kept);

    int n = 0;
    for (const Want& w : wanted) {
        OwnedHandle* owned = nullptr;
        for (OwnedHandle& h : handles)
            if (h.key == w.key)
                owned = &h;
        if (!owned) {
            handles.push_back({w.key, -2, -1, std::make_unique<rack::engine::ParamHandle>()});
            owned = &handles.back();
            APP->engine->addParamHandle(owned->handle.get());
        }
        owned->handle->color = nvgRGB((w.color >> 16) & 0xFF, (w.color >> 8) & 0xFF, w.color & 0xFF);
        owned->handle->text = w.text;
        // Only when the target itself changed, so a mapping taken over by someone else stays theirs.
        if (owned->moduleId != w.target.moduleId || owned->paramId != w.target.paramId) {
            owned->moduleId = w.target.moduleId;
            owned->paramId = w.target.paramId;
            APP->engine->updateParamHandle(owned->handle.get(), w.target.moduleId, w.target.paramId, true);
        }
        if (n >= kMaxMaps || !w.active)
            continue;
        MapSlot& slot = maps[size_t(n++)];
        slot.handle.store(owned->handle.get());
        slot.busSlot.store(w.busSlot);
        slot.output.store(w.output);
        slot.min.store(w.target.min);
        slot.max.store(w.target.max);
        slot.paused.store(false);
        slot.modSlot.store(w.modSlot);
        slot.amount.store(w.amount);
        slot.bipolar.store(w.bipolar);
        slot.lane = w.modSlot >= 0 ? 0 : w.key / 4;
    }
    mapCount.store(n, std::memory_order_release);
}

void TesseraModule::writeMappings() {
    int n = mapCount.load(std::memory_order_acquire);
    for (int i = 0; i < n; i++) {
        MapSlot& slot = maps[size_t(i)];
        if (slot.paused.load(std::memory_order_relaxed))
            continue;
        rack::engine::ParamHandle* h = slot.handle.load(std::memory_order_relaxed);
        rack::engine::Module* target = h ? h->module : nullptr;
        if (!target || h->paramId < 0 || h->paramId >= int(target->paramQuantities.size()))
            continue;
        int modSlot = slot.modSlot.load(std::memory_order_relaxed);
        float v;
        if (modSlot >= 0) {
            // Full amount sweeps the whole min..max range: from its bottom (or top, when negative), or from the
            // middle for a bipolar modulator.
            float out = engine.modulatorOutput(modSlot), amount = slot.amount.load(std::memory_order_relaxed);
            if (slot.bipolar.load(std::memory_order_relaxed))
                v = 0.5f + 0.5f * amount * out;
            else
                v = amount >= 0 ? amount * out : 1 + amount * out;
            v = std::clamp(v, 0.f, 1.f);
        } else {
            v = engine.automationValueOfSlot(slot.busSlot.load(std::memory_order_relaxed),
                                             slot.output.load(std::memory_order_relaxed));
        }
        if (v < 0) {
            // Nothing plays on the lane: the knob is yours, and the next curve writes it afresh.
            slot.written = NAN;
            continue;
        }
        float lo = slot.min.load(std::memory_order_relaxed), hi = slot.max.load(std::memory_order_relaxed);
        float value = lo + v * (hi - lo);
        // Only on change, so a knob the lane holds still can still be turned by hand.
        if (value == slot.written)
            continue;
        slot.written = value;
        target->paramQuantities[size_t(h->paramId)]->setScaledValue(value);
    }
}

void TesseraModule::holdKnob(const ParamRef& ref, float value) {
    heldKnobValue.store(value, std::memory_order_relaxed);
    uint64_t key = (ref.kind == ParamRef::Kind::Modulator ? uint64_t(1) << 63 : 0) |
                   (uint64_t(ref.param & 0x7FFF) << 48) | (ref.owner & 0xFFFFFFFFFFFFull);
    heldKnobKey.store(key, std::memory_order_release);
}

bool TesseraModule::holds(const ParamRef& ref) const {
    uint64_t held = heldKnobKey.load(std::memory_order_relaxed);
    return held != 0 && (held >> 63 == 1) == (ref.kind == ParamRef::Kind::Modulator) &&
           (held & 0xFFFFFFFFFFFFull) == ref.owner && int((held >> 48) & 0x7FFF) == ref.param;
}

const AutomationEnvelope* TesseraModule::recordingKnobLane(const ParamRef& ref) const {
    if (!recording() || !playing())
        return nullptr;
    for (const Track& t : songData.tracks)
        for (const AutomationEnvelope* lane : recordableLanes(t))
            if (lane->paramTarget == ref)
                return lane;
    return nullptr;
}

bool TesseraModule::automated(const ParamRef& ref) const {
    const Snapshot* snap = snapshots.latest();
    int k = snap ? snap->knobIndex(ref) : -1;
    return k >= 0 && std::binary_search(snap->laneKnobs.begin(), snap->laneKnobs.end(), k);
}

float TesseraModule::knobBase(const ParamRef& ref) const {
    const Snapshot* snap = snapshots.latest();
    int k = snap ? snap->knobIndex(ref) : -1;
    if (k < 0)
        return 0;
    if (playing() && std::binary_search(snap->laneKnobs.begin(), snap->laneKnobs.end(), k))
        return engine.liveBase(k);
    return snap->knobs[size_t(k)];
}

float TesseraModule::liveKnob(const ParamRef& ref) const { return knobNow(ref).value_or(0.f); }

std::optional<float> TesseraModule::knobNow(const ParamRef& ref) const {
    const Snapshot* snap = snapshots.latest();
    int k = snap ? snap->knobIndex(ref) : -1;
    if (k < 0)
        return std::nullopt;
    bool moving = holds(ref);
    for (const KnobModulation& km : snap->modulated)
        moving |= km.knob == k;
    moving |= playing() && std::binary_search(snap->laneKnobs.begin(), snap->laneKnobs.end(), k);
    return moving ? engine.liveKnob(k) : snap->knobs[size_t(k)];
}

int64_t TesseraModule::arpStep(DeviceId id) const {
    const Snapshot* snap = snapshots.latest();
    return snap ? engine.arpStep(snap->arpSlotOf(id.value)) : -1;
}

int TesseraModule::arpHeld(DeviceId id) const {
    const Snapshot* snap = snapshots.latest();
    return snap ? engine.arpHeld(snap->arpSlotOf(id.value)) : 0;
}

float TesseraModule::modulatorOutput(ModulatorId id) const {
    return engine.modulatorOutput(snapshotBuilder.modulatorSlots().slotOf(id));
}

void TesseraModule::publish(const ChangeSet& changes) {
    revision++;
    slots.sync(songData);
    publishSnapshot(changes);
}

void TesseraModule::publishSnapshot(ChangeSet changes) {
    if (bounce) {
        snapshots.publish(snapshotBuilder.build(songAsBounceHears(*bounce), slots, changes));
        return;
    }
    const std::optional<PendingLane>& pending = editorState.pendingLane;
    heardShape = editorState.liveShape;
    CommandPtr heard = heardShape ? bakeLiveShape(songData, *heardShape, pending ? &*pending : nullptr) : nullptr;
    changes.merge(heardChanges);
    heardChanges = heard ? heard->changes() : ChangeSet();
    changes.merge(heardChanges);
    if (heard)
        heard->apply(songData);
    snapshots.publish(snapshotBuilder.build(songData, slots, changes));
    if (heard)
        heard->revert(songData);
}

void TesseraModule::hearLiveShape() {
    if (bounce || editorState.liveShape == heardShape)
        return;
    double now = rack::system::getTime();
    if (editorState.liveShape && now < hearAgainAt)
        return;
    publishSnapshot(ChangeSet());
    // A shape of a thousand cycles takes a while to work out: never more than a quarter of the time goes to it.
    double done = rack::system::getTime();
    hearAgainAt = done + std::max(kHearSeconds, 3 * (done - now));
}

void TesseraModule::perform(CommandPtr command, std::optional<NoteSelection> selectionAfter) {
    if (!command)
        return;
    NoteSelection before = editorState.selection;
    command->apply(songData);
    if (selectionAfter)
        editorState.selection = std::move(*selectionAfter);
    publish(command->changes());
    APP->history->push(new CommandAction(id, std::move(command), std::move(before), editorState.selection));
}

void TesseraModule::revertCommand(Command& command) {
    command.revert(songData);
    publish(command.changes());
}

void TesseraModule::reapplyCommand(Command& command) {
    command.apply(songData);
    publish(command.changes());
}

void TesseraModule::setClockDivision(int index) {
    clockDivisionIndex.store(rack::math::clamp(index, 0, kClockDivisionCount - 1));
}

void TesseraModule::process(const ProcessArgs& args) {
    if (args.sampleRate != engineSampleRate) {
        engineSampleRate = args.sampleRate;
        engine.setSampleRate(engineSampleRate);
        recCv.setSampleRate(engineSampleRate);
        player->setSampleRate(engineSampleRate);
        audioRate.store(engineSampleRate, std::memory_order_relaxed);
    }
    // Settings, buttons, lights and what the UI reads run about 1500 times a second: nobody can press or see faster,
    // and doing them on every sample was a fifth of this module's cost. Jacks that carry timing stay on every sample.
    bool slowTick = slowTickCount == 0;
    slowTickCount = (slowTickCount + 1) % kSlowTickSamples;
    if (slowTick) {
        if (const Snapshot* next = snapshots.poll())
            engine.setSnapshot(next);
        if (uint64_t held = heldKnobKey.load(std::memory_order_acquire)) {
            ParamRef ref{held >> 63 ? ParamRef::Kind::Modulator : ParamRef::Kind::Device, held & 0xFFFFFFFFFFFFull,
                         uint16_t((held >> 48) & 0x7FFF)};
            engine.setKnobOverride(ref, heldKnobValue.load(std::memory_order_relaxed));
        } else {
            engine.clearKnobOverride();
        }
        engine.setPickedScene(sceneSelected.load(std::memory_order_relaxed));
        // Before launches, so launches restored with a patch apply to the mode it was saved in.
        engine.setPlayMode(params[MODE_PARAM].getValue() > 0.5f ? PlayMode::Arranger : PlayMode::Launcher);
        engine.setCapture(&captureEvents, captureArmed.load(std::memory_order_relaxed));
        engine.setNextActions(nextActionsArmed.load(std::memory_order_relaxed));
    }
    writeTransportOutputs(args);
    handleTransportControls(args, slowTick);
    if (slowTick)
        handleUiRequests();
    handleSceneControls(slowTick);
    if (slowTick) {
        engine.setLiveToKey(liveToKey.load(std::memory_order_relaxed));
        engine.setNewControlLanes(newControlLanes.load(std::memory_order_relaxed));
        engine.setReplaceTakes(replaceTakes.load(std::memory_order_relaxed));
        bool fill = params[FILL_PARAM].getValue() > 0.5f || inputs[FILL_INPUT].getVoltage() > kGateHigh ||
                    editorFill.load(std::memory_order_relaxed);
        engine.setFill(fill);
        lights[FILL_LIGHT].setBrightness(fill);
    }
    readRecordInputs(args);

    followClock(args, slowTick);
    if (slowTick) {
        engine.setLoopEnabled(params[LOOP_PARAM].getValue() > 0.5f);
        engine.setClockDivision(kClockDivisions[clockDivisionIndex.load(std::memory_order_relaxed)].ticks);
    }
    engine.process(bus->beginWrite(args.frame), lastEvents);
    bus->publish(args.frame);
    if (slowTick)
        if (const AudioSnapshot* next = audioSnapshots.poll())
            player->setSnapshot(next);
    // A song without audio skips the player: it costs what it did before audio existed.
    float mainL = 0, mainR = 0;
    if (player->active()) {
        AudioPlayer::Rack rack{&bus->returns(), bus->beginAudioWrite(args.frame), args.frame};
        rack.parts = &bus->partLevels();
        // A poly cable is summed to stereo; each side follows the other when only one is patched, as on Track Out.
        bool hasL = inputs[ROLL_IN_L_INPUT].isConnected(), hasR = inputs[ROLL_IN_R_INPUT].isConnected();
        float inL = hasL ? inputs[ROLL_IN_L_INPUT].getVoltageSum() : 0.f;
        float inR = hasR ? inputs[ROLL_IN_R_INPUT].getVoltageSum() : 0.f;
        rack.rollInL = hasL ? inL : inR;
        rack.rollInR = hasR ? inR : inL;
        player->process(engine, mainL, mainR, rack);
        bus->publishAudio(args.frame);
    }
    // The metronome sounds on MAIN only: never on OUT, in bounces, exports or stems (§8.5).
    auto mode = MetronomeMode(metronomeMode.load(std::memory_order_relaxed));
    bool clicking = mode == MetronomeMode::Always      ? engine.isPlaying() || engine.countingIn()
                    : mode == MetronomeMode::Recording ? engine.recording() || engine.countingIn()
                    : mode == MetronomeMode::CountIn   ? engine.countingIn()
                                                       : false;
    if (clicking && lastEvents.beat)
        metronome.trigger(lastEvents.bar);
    if (mode != MetronomeMode::Off) {
        float click = metronome.next(args.sampleRate) * metronomeGain.load(std::memory_order_relaxed);
        mainL += click;
        mainR += click;
    }
    outputs[MAIN_L_OUTPUT].setVoltage(mainL);
    outputs[MAIN_R_OUTPUT].setVoltage(mainR);
    if (mapDivider.process()) {
        writeMappings();
        int channels = inputs[AUTO_REC_INPUT].getChannels();
        autoRecChannels.store(channels, std::memory_order_relaxed);
        for (int c = 0; c < channels && c < kMaxAutomationLanes; c++)
            autoRecVolts[size_t(c)].store(inputs[AUTO_REC_INPUT].getVoltage(c), std::memory_order_relaxed);
    }
    if (lastEvents.tempo > 0)
        params[BPM_PARAM].setValue(float(std::clamp(lastEvents.tempo, Engine::kMinBpm, Engine::kMaxBpm)));
    if (launcherStatusDivider.process())
        publishLauncherStatus();

    if (!slowTick)
        return;
    mainConnected.store(outputs[MAIN_L_OUTPUT].isConnected(), std::memory_order_relaxed);
    uiPlayhead.store(engine.position(), std::memory_order_relaxed);
    uiPendingSeek.store(engine.pendingSeek(), std::memory_order_relaxed);
    uiPlayTick.store(engine.playPosition(), std::memory_order_relaxed);
    uiPlaying.store(engine.isPlaying(), std::memory_order_relaxed);
    uiTempo.store(engine.tempo(), std::memory_order_relaxed);
    uiTempoLane.store(engine.tempoFromLane(), std::memory_order_relaxed);
    uiActiveTracks.store(engine.activeTracks(), std::memory_order_relaxed);
    uiRecording.store(engine.recording(), std::memory_order_relaxed);
    uiCountingIn.store(engine.countingIn(), std::memory_order_relaxed);

    float elapsed = args.sampleTime * float(kSlowTickSamples);
    lights[PLAY_LIGHT].setBrightness(engine.isPlaying());
    lights[LOOP_LIGHT].setBrightness(params[LOOP_PARAM].getValue());
    lights[MODE_LIGHT].setBrightness(params[MODE_PARAM].getValue());
    lights[BEAT_LIGHT].setBrightness(beatFlash.process(elapsed));
    // Steady while recording, blinking through the count-in.
    recBlink = std::fmod(recBlink + elapsed * 4.f, 1.f);
    lights[REC_LIGHT].setBrightness(engine.recording() ? 1.f : engine.countingIn() ? (recBlink < 0.5f) : 0.f);
}

void TesseraModule::handleTransportControls(const ProcessArgs& args, bool slowTick) {
    auto toggle = [this] { engine.isPlaying() ? engine.stop() : engine.start(); };

    if (slowTick && playButton.process(params[PLAY_PARAM].getValue() > 0.f))
        toggle();
    if (slowTick && recButton.process(params[REC_PARAM].getValue() > 0.f))
        engine.toggleRecord(countInBars.load(std::memory_order_relaxed));

    bool resetNow = slowTick && resetButton.process(params[RESET_PARAM].getValue() > 0.f);
    if (inputs[RESET_INPUT].isConnected())
        resetNow |= resetInput.process(inputs[RESET_INPUT].getVoltage(), kGateLow, kGateHigh);
    if (resetNow) {
        engine.reset();
        clockSync.resetPhase();
    }

    if (inputs[RUN_INPUT].isConnected()) {
        bool wasHigh = runInput.isHigh();
        bool rose = runInput.process(inputs[RUN_INPUT].getVoltage(), kGateLow, kGateHigh);
        if (runMode.load(std::memory_order_relaxed) == RunInputMode::Toggle) {
            if (rose)
                toggle();
        } else if (runInput.isHigh() != wasHigh) {
            // Gate mode reacts to edges only, so the play button still works while a cable is patched.
            runInput.isHigh() ? engine.start() : engine.stop();
        }
    }

    if (slowTick && tapButton.process(params[TAP_PARAM].getValue() > 0.f)) {
        double bpm = tapTempo.tap(double(args.frame) / args.sampleRate);
        if (bpm > 0)
            params[BPM_PARAM].setValue(float(std::clamp(bpm, Engine::kMinBpm, Engine::kMaxBpm)));
    }
}

void TesseraModule::followClock(const ProcessArgs& args, bool slowTick) {
    bool external = inputs[CLOCK_INPUT].isConnected();
    if (slowTick)
        uiExternalClock.store(external, std::memory_order_relaxed);
    engine.setTempoLaneOn(!external);
    if (!external) {
        if (slowTick)
            engine.setTempo(params[BPM_PARAM].getValue());
        clockWasPlaying = engine.isPlaying();
        return;
    }
    clockSync.setPpqn(clockInPpqn.load(std::memory_order_relaxed));
    bool pulse = clockInput.process(inputs[CLOCK_INPUT].getVoltage(), kGateLow, kGateHigh);
    // Starting the transport starts the song on the next pulse.
    bool playing = engine.isPlaying();
    if (playing && !clockWasPlaying)
        clockSync.resetPhase();
    clockWasPlaying = playing;
    double ticks = clockSync.step(pulse);
    double bpm = clockSync.bpm(args.sampleRate);
    if (bpm > 0)
        engine.setTempo(std::clamp(bpm, Engine::kMinBpm, Engine::kMaxBpm));
    engine.setStep(ticks);
}

void TesseraModule::handleUiRequests() {
    // A ruler click with "play" waits for its beat only if the song was already playing before this request.
    bool wasPlaying = engine.isPlaying();
    // A plain load first: an exchange on every sample costs a locked instruction even when nothing was asked.
    int requests = transportRequests.load(std::memory_order_relaxed)
                       ? transportRequests.exchange(0, std::memory_order_acquire)
                       : 0;
    if (requests & kRequestReset)
        engine.reset();
    if (requests & kRequestToggle)
        engine.isPlaying() ? engine.stop() : engine.start();
    if (requests & kRequestStop)
        engine.stop();
    if (requests & kRequestPlay)
        engine.start();
    if (requests & kRequestRecord)
        engine.toggleRecord(countInBars.load(std::memory_order_relaxed));
    if (seekPending.load(std::memory_order_relaxed) && seekPending.exchange(false, std::memory_order_acquire))
        wasPlaying ? engine.seekInTime(seekTarget.load(std::memory_order_relaxed))
                   : engine.seek(seekTarget.load(std::memory_order_relaxed));
    AuditionEvent event;
    while (auditions.pop(event))
        engine.audition(event);
    LiveNote played;
    while (keyboardNotes.pop(played))
        engine.liveNote(played);
    // A launch can follow an edit that was published a moment ago (a freshly recorded clip): take that
    // snapshot first, so the launch finds its clip.
    if (const Snapshot* next = snapshots.poll())
        engine.setSnapshot(next);
    LaunchEvent launchEvent;
    while (launches.pop(launchEvent))
        engine.launch(launchEvent);
}

void TesseraModule::handleSceneControls(bool slowTick) {
    bool scenePatched = inputs[SCENE_INPUT].isConnected(), launchPatched = inputs[LAUNCH_INPUT].isConnected();
    if (!slowTick && !scenePatched && !launchPatched)
        return; // without cables nothing here can change between the rounds of buttons
    int count = std::max(1, engine.sceneCount());
    int scene = std::min(sceneSelected.load(std::memory_order_relaxed), count - 1);
    if (slowTick && scenePrevButton.process(params[SCENE_PREV_PARAM].getValue() > 0.f))
        scene = std::max(0, scene - 1);
    if (slowTick && sceneNextButton.process(params[SCENE_NEXT_PARAM].getValue() > 0.f))
        scene = std::min(count - 1, scene + 1);
    if (scenePatched) {
        float v = inputs[SCENE_INPUT].getVoltage();
        float perScene = sceneCv.load(std::memory_order_relaxed) == SceneCvMode::Semitone ? 1.f / 12.f : 0.1f;
        scene = rack::math::clamp(int(std::round(v / perScene)), 0, count - 1);
    }
    sceneSelected.store(scene, std::memory_order_relaxed);
    if (slowTick)
        uiSceneCount.store(count, std::memory_order_relaxed);

    bool launchNow = slowTick && sceneLaunchButton.process(params[SCENE_LAUNCH_PARAM].getValue() > 0.f);
    if (launchPatched)
        launchNow |= launchInput.process(inputs[LAUNCH_INPUT].getVoltage(), kGateLow, kGateHigh);
    if (launchNow)
        engine.launch({LaunchEvent::Kind::Scene, 0, scene});
    if (slowTick && stopAllButton.process(params[STOP_ALL_PARAM].getValue() > 0.f))
        engine.launch({LaunchEvent::Kind::StopAll});
}

void TesseraModule::publishLauncherStatus() {
    bool anyQueued = false;
    for (size_t i = 0; i < engine.trackCountNow(); i++) {
        int bus = engine.busSlotAt(i);
        if (bus < 0 || bus >= kMaxTracks)
            continue;
        LauncherSlot& s = launcherSlots[size_t(bus)];
        s.track.store(engine.trackAt(i).value, std::memory_order_relaxed);
        s.playing.store(engine.playingSlot(i), std::memory_order_relaxed);
        s.queued.store(engine.queuedSlot(i), std::memory_order_relaxed);
        s.queuedClipTime.store(engine.queuedClipTime(i), std::memory_order_relaxed);
        s.position.store(engine.clipPosition(i), std::memory_order_relaxed);
        s.overridden.store(engine.overridden(i), std::memory_order_relaxed);
        s.onTimeline.store(engine.followsTimeline(i), std::memory_order_relaxed);
        s.elapsed.store(engine.clipElapsed(i), std::memory_order_relaxed);
        s.actionElapsed.store(engine.actionElapsed(i), std::memory_order_relaxed);
        for (size_t k = 0; k < s.heads.size(); k++)
            s.heads[k].store(engine.playheadPosition(i, k), std::memory_order_relaxed);
        anyQueued |= engine.queuedSlot(i) != kNothingQueued;
    }
    lights[LAUNCH_LIGHT].setBrightness(anyQueued);
}

void TesseraModule::setParamWithUndo(int paramId, float value, const std::string& name) {
    float old = params[paramId].getValue();
    if (old == value)
        return;
    params[paramId].setValue(value);
    pushParamUndo(paramId, old, value, name);
}

void TesseraModule::pushParamUndo(int paramId, float old, float value, const std::string& name) {
    if (old == value)
        return;
    auto* action = new rack::history::ParamChange;
    action->name = name;
    action->moduleId = id;
    action->paramId = paramId;
    action->oldValue = old;
    action->newValue = value;
    APP->history->push(action);
}

void TesseraModule::writeTransportOutputs(const ProcessArgs& args) {
    // These are the previous sample's events, so clock and notes leave Tessera with the same one-sample delay.
    const TransportEvents& ev = lastEvents;
    if (ev.reset)
        resetPulse.trigger(kTriggerSeconds);
    if (ev.loop)
        eocPulse.trigger(kTriggerSeconds);
    if (ev.bar)
        barPulse.trigger(kTriggerSeconds);
    if (ev.beat) {
        clickPulse.trigger(kTriggerSeconds);
        clickLevel = ev.bar ? 10.f : 5.f;
        beatFlash.trigger(kBeatFlashSeconds);
    }
    // Measuring the recording offset: one click, timed from this sample.
    if (measureClick.load(std::memory_order_relaxed) && measureClick.exchange(false, std::memory_order_acq_rel)) {
        clickPulse.trigger(kTriggerSeconds);
        clickLevel = 10.f;
    }

    outputs[CLOCK_OUTPUT].setVoltage(ev.clock ? 10.f : 0.f);
    outputs[RUN_OUTPUT].setVoltage(ev.running ? 10.f : 0.f);
    outputs[RESET_OUTPUT].setVoltage(resetPulse.process(args.sampleTime) ? 10.f : 0.f);
    outputs[EOC_OUTPUT].setVoltage(eocPulse.process(args.sampleTime) ? 10.f : 0.f);
    outputs[BAR_OUTPUT].setVoltage(barPulse.process(args.sampleTime) ? 10.f : 0.f);
    outputs[CLICK_OUTPUT].setVoltage(clickPulse.process(args.sampleTime) ? clickLevel : 0.f);
}

void TesseraModule::onAdd(const AddEvent& e) {
    if (hasAudio(songData))
        setupAudioFolder();
    Registry& registry = Registry::get();
    // A duplicated module arrives with its original's name; give it its own so name lookups stay unambiguous.
    TesseraModule* sameName = registry.findSourceByName(name);
    if (name.empty() || (sameName && sameName != this))
        name = registry.uniqueSourceName(name.empty() ? "Roll" : name);
    registry.addSource(this);
    registry.touch(this);
    // A different saved ID means this is a pasted or duplicated copy. Output modules pasted along with it
    // use this record to follow the copy instead of the original.
    if (savedId >= 0 && savedId != id)
        registry.recordPaste(savedId, id);
}

void TesseraModule::onRemove(const RemoveEvent& e) {
    Registry::get().removeSource(this);
    clipControlRelease();
}

const clipControl::Binding* TesseraModule::clipControlFor(const clipControl::Binding& action) const {
    for (const clipControl::Binding& b : controlSettings.learned)
        if (b.sameAction(action))
            return &b;
    return nullptr;
}

void TesseraModule::sendControl(const clipControl::Message& bytes) {
    rack::midi::Message m;
    m.bytes = bytes;
    controlOut.sendMessage(m);
}

void TesseraModule::clipControlRelease() {
    if (controlDeviceSent < 0)
        return;
    // Dark pads, then the controller's own mode back.
    clipControl::Surface dark;
    std::map<int, clipControl::Message> lit;
    for (const clipControl::Message& m : clipControl::lights(controlLayoutSent, dark, lit))
        sendControl(m);
    for (const clipControl::Message& m : clipControl::leave(controlLayoutSent))
        sendControl(m);
    controlLit.clear();
    controlDeviceSent = -1;
}

clipControl::Surface TesseraModule::clipControlSurface() const {
    using clipControl::Cell;
    using clipControl::kSize;
    clipControl::Surface s;
    const Song& song = songData;
    int tracks = int(song.tracks.size()), scenes = int(song.scenes.size());
    for (int col = 0; col < kSize; col++) {
        int ti = controlWindow.track + col;
        if (ti >= tracks)
            continue;
        const Track& t = song.tracks[size_t(ti)];
        LauncherStatus st = launcherStatus(t.id);
        s.trackPlays[size_t(col)] = st.playing != kNoSlot;
        s.anyPlays |= st.playing != kNoSlot;
        for (int row = 0; row < kSize; row++) {
            int scene = controlWindow.scene + row;
            if (scene >= scenes || scene >= int(t.slots.size()) || !t.slots[size_t(scene)].clip)
                continue;
            const Clip* clip = song.findClip(*t.slots[size_t(scene)].clip);
            if (!clip)
                continue;
            Cell& c = s.cells[size_t(row)][size_t(col)];
            c.color = clip->shownColor(t.color);
            if (st.playing == scene)
                c.state = recording() && t.armed ? Cell::State::Recording
                          : st.queued == kNoSlot ? Cell::State::Stopping
                                                 : Cell::State::Playing;
            else if (st.queued == scene)
                c.state = Cell::State::Queued;
            else
                c.state = Cell::State::Clip;
            s.sceneHasClips[size_t(row)] = true;
        }
    }
    s.up = controlWindow.scene > 0;
    s.down = controlWindow.scene + kSize < scenes;
    s.left = controlWindow.track > 0;
    s.right = controlWindow.track + kSize < tracks;
    return s;
}

void TesseraModule::clipControlDo(const clipControl::Action& a) {
    using clipControl::Kind;
    const Song& song = songData;
    auto trackOf = [&]() -> const Track* {
        if (a.track.valid())
            return song.findTrack(a.track);
        int i = controlWindow.track + a.column;
        return a.column >= 0 && i < int(song.tracks.size()) ? &song.tracks[size_t(i)] : nullptr;
    };
    switch (a.kind) {
    case Kind::Slot: {
        const Track* t = trackOf();
        if (!t || a.scene < 0 || a.scene >= int(t->slots.size()))
            return;
        // A pad with no clip stops its track, as an empty slot's stop square does (when it has one).
        if (t->slots[size_t(a.scene)].clip)
            launchSlot(t->id, a.scene);
        else if (t->slots[size_t(a.scene)].stop)
            stopTrack(t->id, a.scene);
        return;
    }
    case Kind::Scene:
        if (a.scene >= 0 && a.scene < int(song.scenes.size()))
            launchScene(a.scene);
        return;
    case Kind::StopTrack:
        if (const Track* t = trackOf())
            stopTrack(t->id);
        return;
    case Kind::StopAll:
        stopAllClips();
        return;
    case Kind::Up:
    case Kind::Down:
    case Kind::Left:
    case Kind::Right:
        controlWindow = clipControl::moved(controlWindow, a.kind, int(song.tracks.size()), int(song.scenes.size()));
        return;
    case Kind::None:
        return;
    }
}

void TesseraModule::clipControlStep() {
    using namespace clipControl;
    const Song& song = songData;
    controlWindow = clamped(controlWindow, int(song.tracks.size()), int(song.scenes.size()));
    rack::midi::Message msg;
    while (controlIn.tryPop(&msg, INT64_MAX)) {
        const uint8_t* bytes = msg.bytes.data();
        int size = int(msg.bytes.size());
        if (controlLearn) {
            Binding seen;
            if (!controlOf(bytes, size, seen))
                continue;
            Binding b = *controlLearn;
            b.type = seen.type;
            b.channel = seen.channel;
            b.number = seen.number;
            controlLearn.reset();
            withModuleUndo(this, "learn MIDI control", [&] {
                // One control does one thing, and one thing has one control.
                std::vector<Binding>& list = controlSettings.learned;
                list.erase(std::remove_if(list.begin(), list.end(),
                                          [&](const Binding& o) { return o.sameControl(b) || o.sameAction(b); }),
                           list.end());
                list.push_back(b);
            });
            fileMessage = "Learned: that control now launches it";
            continue;
        }
        clipControlDo(decode(controlSettings, controlWindow, controlState, bytes, size));
    }
    // A controller that came (or a layout picked) is put in the mode Tessera lights it in, and lit from scratch.
    int device = controlOut.getDeviceId();
    if (device != controlDeviceSent || controlSettings.layout != controlLayoutSent) {
        if (controlDeviceSent >= 0 && device == controlDeviceSent)
            for (const Message& m : leave(controlLayoutSent))
                sendControl(m);
        controlLit.clear();
        controlDeviceSent = device;
        controlLayoutSent = controlSettings.layout;
        if (device >= 0)
            for (const Message& m : enter(controlSettings.layout))
                sendControl(m);
    }
    if (device < 0 || !hasLights(controlSettings.layout))
        return;
    for (const Message& m : clipControl::lights(controlSettings.layout, clipControlSurface(), controlLit))
        sendControl(m);
}

void TesseraModule::onReset(const ResetEvent& e) {
    Module::onReset(e);
    engine.stop();
    engine.reset();
    clockDivisionIndex.store(kDefaultClockDivision);
    runMode.store(RunInputMode::Toggle);
    sceneCv.store(SceneCvMode::TenthVolt);
    nextActionsArmed.store(true);
    sceneSelected.store(0);
    setRecordSettings(RecordSettings());
    // IDs keep counting up from the old song's, so nothing that still points at it (an editor's selection, an open
    // menu, a device card) can match something in the new one.
    uint64_t used = songData.nextId;
    songData = makeDefaultSong();
    songData.nextId = std::max(songData.nextId, used);
    editorState.forgetSong();
    if (!songData.tracks.empty())
        editorState.selectedTrack = songData.tracks.front().id;
    snapshotBuilder = SnapshotBuilder();
    publish(ChangeSet::all());
    launchFirstClips();
}

json_t* TesseraModule::dataToJson() {
    json_t* root = json_object();
    json_object_set_new(root, "schema", json_integer(Song::kSchemaVersion));
    json_object_set_new(root, "name", json_string(name.c_str()));
    json_object_set_new(root, "clockDivision", json_integer(clockDivisionIndex.load()));
    json_object_set_new(root, "clockInPpqn", json_integer(clockInPpqn.load()));
    json_object_set_new(root, "runMode", json_string(runMode.load() == RunInputMode::Gate ? "gate" : "toggle"));
    json_object_set_new(root, "savedId", json_integer(id));
    json_object_set_new(root, "sceneCv", json_string(sceneCv.load() == SceneCvMode::Semitone ? "semitone" : "0.1v"));
    json_object_set_new(root, "nextActions", json_boolean(nextActionsArmed.load()));
    json_object_set_new(root, "scene", json_integer(selectedScene()));
    // Which clip each track plays, as [trackId, slot] pairs, so a reloaded patch carries on where it was.
    json_t* launcherJ = json_array();
    for (const Track& t : songData.tracks) {
        int playing = launcherStatus(t.id).playing;
        if (playing >= 0)
            json_array_append_new(launcherJ, json_pack("[I, i]", static_cast<json_int_t>(t.id.value), playing));
    }
    json_object_set_new(root, "launcher", launcherJ);
    json_object_set_new(root, "song", songToJson(songData));
    json_object_set_new(root, "ui", editorState.toJson());
    json_object_set_new(root, "record", recorder.settings.toJson());
    json_object_set_new(root, "midiInput", midiIn.toJson());
    json_t* control = controlSettings.toJson();
    json_object_set_new(control, "input", controlIn.toJson());
    json_object_set_new(control, "output", controlOut.toJson());
    json_object_set_new(root, "clipControl", control);
    if (!projectPath.empty())
        json_object_set_new(root, "projectPath", json_string(projectPath.c_str()));
    return root;
}

namespace {
constexpr const char* kProjectFormat = "tessera-project";
// Keys of the module data that belong to the patch, not the project.
const char* const kPatchKeys[] = {"savedId", "midiInput", "projectPath", "clipControl"};
} // namespace

json_t* TesseraModule::projectToJson() {
    json_t* root = dataToJson();
    for (const char* key : kPatchKeys)
        json_object_del(root, key);
    if (json_t* ui = json_object_get(root, "ui")) {
        json_object_del(ui, "panelHp");
        json_object_del(ui, "uiScale");
    }
    json_object_set_new(root, "format", json_string(kProjectFormat));
    json_object_set_new(root, "formatVersion", json_integer(1));
    // Tempo, loop and Plays are params, which the patch saves outside the module data.
    json_t* transport = json_object();
    json_object_set_new(transport, "bpm", json_real(params[BPM_PARAM].getValue()));
    json_object_set_new(transport, "loop", json_boolean(loopEnabled()));
    json_object_set_new(transport, "plays", json_string(playMode() == PlayMode::Arranger ? "timeline" : "clips"));
    json_object_set_new(root, "transport", transport);
    return root;
}

void TesseraModule::applyProjectTransport(const json_t* project) {
    const json_t* transport = json_object_get(project, "transport");
    if (!transport)
        return;
    if (const json_t* bpm = json_object_get(transport, "bpm"); json_is_number(bpm))
        params[BPM_PARAM].setValue(float(std::clamp(json_number_value(bpm), Engine::kMinBpm, Engine::kMaxBpm)));
    if (const json_t* loop = json_object_get(transport, "loop"); json_is_boolean(loop))
        params[LOOP_PARAM].setValue(json_is_true(loop) ? 1.f : 0.f);
    if (const char* plays = json_string_value(json_object_get(transport, "plays")))
        params[MODE_PARAM].setValue(std::string(plays) == "timeline" ? 1.f : 0.f);
}

json_t* TesseraModule::withProject(const json_t* project, const std::string& path) {
    const char* format = json_string_value(json_object_get(project, "format"));
    if (!format || std::string(format) != kProjectFormat || !json_object_get(project, "song"))
        return nullptr;
    json_t* merged = dataToJson();
    const char* key;
    json_t* value;
    json_object_foreach(const_cast<json_t*>(project), key, value) {
        std::string k = key;
        if (k == "format" || k == "formatVersion" || k == "transport" ||
            std::any_of(std::begin(kPatchKeys), std::end(kPatchKeys), [&](const char* p) { return k == p; }))
            continue;
        if (k == "ui") {
            // The panel's width and the editor's size stay as this patch has them.
            json_t* ui = json_deep_copy(value);
            json_t* current = json_object_get(merged, "ui");
            for (const char* keep : {"panelHp", "uiScale"})
                if (json_t* v = json_object_get(current, keep))
                    json_object_set(ui, keep, v);
            json_object_set_new(merged, "ui", ui);
            continue;
        }
        json_object_set(merged, key, value);
    }
    json_object_set_new(merged, "projectPath", json_string(path.c_str()));
    return merged;
}

void TesseraModule::dataFromJson(json_t* root) {
    if (const char* s = json_string_value(json_object_get(root, "name")))
        name = s;
    if (json_t* j = json_object_get(root, "clockDivision"))
        setClockDivision(int(json_integer_value(j)));
    clockInPpqn.store(int(std::clamp<int64_t>(json::getInt(root, "clockInPpqn", 24), 1, 96)));
    if (const char* mode = json_string_value(json_object_get(root, "runMode")))
        runMode.store(std::string(mode) == "gate" ? RunInputMode::Gate : RunInputMode::Toggle);
    savedId = json::getInt(root, "savedId", -1);
    if (const char* mode = json_string_value(json_object_get(root, "sceneCv")))
        sceneCv.store(std::string(mode) == "semitone" ? SceneCvMode::Semitone : SceneCvMode::TenthVolt);
    nextActionsArmed.store(!json_is_false(json_object_get(root, "nextActions")));
    selectScene(int(json::getInt(root, "scene", 0)));

    // Older patches without a song keep the current one.
    if (const json_t* songJ = json_object_get(root, "song")) {
        int schema = int(json::getInt(root, "schema", Song::kSchemaVersion));
        savedByNewerVersion = schema > Song::kSchemaVersion;
        if (savedByNewerVersion)
            WARN("Tessera: patch uses song schema %d, newer than this build (%d); loading what it can", schema,
                 Song::kSchemaVersion);
        songData = songFromJson(songJ, schema);
        publish(ChangeSet::all());
        // Patches saved before the launcher existed played each track's first clip.
        if (const json_t* launcherJ = json_object_get(root, "launcher"))
            restoreLauncher(launcherJ);
        else
            launchFirstClips();
    }
    if (const json_t* uiJ = json_object_get(root, "ui"))
        editorState = EditorState::fromJson(uiJ);
    setRecordSettings(RecordSettings::fromJson(json_object_get(root, "record")));
    if (json_t* midiJ = json_object_get(root, "midiInput"))
        midiIn.fromJson(midiJ);
    if (json_t* control = json_object_get(root, "clipControl")) {
        controlSettings = clipControl::Settings::fromJson(control);
        if (json_t* in = json_object_get(control, "input"))
            controlIn.fromJson(in);
        if (json_t* out = json_object_get(control, "output"))
            controlOut.fromJson(out);
    }
    const char* path = json_string_value(json_object_get(root, "projectPath"));
    projectPath = path ? path : "";
}

} // namespace tessera
