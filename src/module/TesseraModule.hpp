#pragma once

#include "../audio/AudioStore.hpp"
#include "../audio/CaptureWriter.hpp"
#include "../engine/ArrangementCapture.hpp"
#include "../engine/AudioPlayer.hpp"
#include "../engine/ClockSync.hpp"
#include "../engine/CvNoteInput.hpp"
#include "../engine/Engine.hpp"
#include "../engine/HeldInput.hpp"
#include "../engine/Metronome.hpp"
#include "../engine/Recorder.hpp"
#include "../engine/SnapshotExchange.hpp"
#include "../engine/SpscQueue.hpp"
#include "../engine/TapTempo.hpp"
#include "../model/AudioEdits.hpp"
#include "../model/AutomationTake.hpp"
#include "../model/ClipControl.hpp"
#include "../model/Commands.hpp"
#include "../model/DawImport.hpp"
#include "../model/TrackCommands.hpp"
#include "../ui/EditorState.hpp"
#include "OutputBus.hpp"

#include <rack.hpp>

#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <optional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

namespace tessera {

class OutputModuleBase;

enum class RunInputMode { Toggle, Gate };
/// How the SCENE input picks a scene: 0.1 V apart, or one semitone (1/12 V) apart like a keyboard.
enum class SceneCvMode { TenthVolt, Semitone };

/// What a track's launcher is doing, as the UI sees it.
struct LauncherStatus {
    int playing = kNoSlot;
    int queued = kNothingQueued; // kNoSlot means a stop is queued
    double position = NAN;       // clip ticks of the playing clip
    bool overridden = false;     // Arranger mode: the launcher has taken the track over
    bool onTimeline = false;     // the track plays the timeline now (Timeline mode and not taken over, or sent back)
    double elapsed = NAN;        // clip ticks since the playing clip started, for lanes with their own loop
    double actionElapsed = NAN;  // ticks counted toward the playing clip's next action; NaN for none
    double queuedClipTime = NAN; // a jump inside the clip waiting for its beat: where it lands, in clip ticks
    // Where each playhead has read the clip to (clip ticks; NaN when it isn't reading), as the engine moves it.
    std::array<double, playheads::kMaxPlayheads> heads;

    LauncherStatus() { heads.fill(NAN); }
};

/// Transport requests from the UI thread, carried out on the next sample.
enum TransportRequest : int {
    kRequestPlay = 1,
    kRequestStop = 2,
    kRequestToggle = 4,
    kRequestReset = 8,
    kRequestRecord = 16,
};

/// The sequencer module: owns the song, runs the engine and publishes track frames on its OutputBus.
///
/// Thread ownership: the song, bus slots, snapshot builder and instance name belong to the UI thread.
/// `engine` belongs to the audio thread. Values the panel shows travel through atomics.
class TesseraModule : public rack::engine::Module {
  public:
    enum ParamId {
        PLAY_PARAM,
        RESET_PARAM,
        LOOP_PARAM,
        TAP_PARAM,
        BPM_PARAM,
        SCENE_PREV_PARAM,
        SCENE_NEXT_PARAM,
        SCENE_LAUNCH_PARAM,
        STOP_ALL_PARAM,
        MODE_PARAM,
        REC_PARAM,
        FILL_PARAM,
        PARAMS_LEN
    };
    // New IDs go last, so cables in saved patches stay on their jacks.
    enum InputId {
        RESET_INPUT,
        RUN_INPUT,
        SCENE_INPUT,
        LAUNCH_INPUT,
        REC_VOCT_INPUT,
        REC_GATE_INPUT,
        REC_VEL_INPUT,
        AUTO_REC_INPUT,
        FILL_INPUT,
        CLOCK_INPUT,
        ROLL_IN_L_INPUT,
        ROLL_IN_R_INPUT,
        INPUTS_LEN
    };
    // New ports go last, so saved patches keep their cables.
    enum OutputId {
        CLOCK_OUTPUT,
        RESET_OUTPUT,
        RUN_OUTPUT,
        EOC_OUTPUT,
        BAR_OUTPUT,
        CLICK_OUTPUT,
        MAIN_L_OUTPUT,
        MAIN_R_OUTPUT,
        OUTPUTS_LEN
    };
    enum LightId { PLAY_LIGHT, LOOP_LIGHT, BEAT_LIGHT, LAUNCH_LIGHT, MODE_LIGHT, REC_LIGHT, FILL_LIGHT, LIGHTS_LEN };

    TesseraModule();
    ~TesseraModule() override;

    void process(const ProcessArgs& args) override;
    void onAdd(const AddEvent& e) override;
    void onRemove(const RemoveEvent& e) override;
    void onReset(const ResetEvent& e) override;
    json_t* dataToJson() override;
    void dataFromJson(json_t* root) override;

    /// A project file (.tessera): the song with this Tessera's settings, transport (tempo, loop, Plays) and editor
    /// layout, without what belongs to the patch (the module's ID, the MIDI device, the panel's width).
    json_t* projectToJson();
    /// Sets tempo, loop and Plays from a project file's transport; older files without it leave them as they are.
    void applyProjectTransport(const json_t* project);
    /// The module data with `project` opened in it, saved as `path`; nullptr when it isn't a project file. Applied
    /// with dataFromJson, so the caller can record it as one undo step.
    json_t* withProject(const json_t* project, const std::string& path);
    /// The file "Save project" writes to; empty until the project is saved or opened. Saved with the patch.
    std::string projectPath;

    // UI thread

    /// Applies an edit, publishes it to the engine and records it as one Rack undo step.
    /// `selectionAfter` replaces the note selection; undo and redo restore the selection of their moment.
    /// A null command (nothing to change) is ignored.
    void perform(CommandPtr command, std::optional<NoteSelection> selectionAfter = std::nullopt);
    /// Called by undo / redo of a recorded command.
    void revertCommand(Command& command);
    void reapplyCommand(Command& command);
    /// Housekeeping each UI frame: frees snapshots the engine has moved past, collects recorded arrangement.
    void uiStep();

    const Song& song() const { return songData; }
    /// A fresh ID for something a command is about to add. IDs are never reused, even after undo.
    template <typename IdT>
    IdT newId() {
        return songData.newId<IdT>();
    }
    /// Fresh ID values for commands that create several things at once (tracks with their clips).
    NextId ids() {
        return [this] { return songData.nextId++; };
    }
    /// Changes whenever the song changes, so views can tell when to redraw cached layers.
    uint64_t songRevision() const { return revision; }

    /// The editor's layout and views, saved with the patch.
    EditorState& editor() { return editorState; }

    void requestTransport(int request) { transportRequests.fetch_or(request); }
    /// Moves the song position on the next sample; while playing it waits for its beat (Engine::seekInTime).
    void requestSeek(double tick) {
        seekTarget.store(tick);
        seekPending.store(true);
    }
    bool loopEnabled() { return params[LOOP_PARAM].getValue() > 0.5f; }
    /// Plays (or stops) a note on a track's outputs from the editor, e.g. a keyboard click.
    /// `seconds` > 0 releases it by itself; otherwise send a matching note-off.
    void audition(TrackId track, int pitch, float velocity, bool on, float seconds = 0) {
        auditions.push({track.value, int8_t(pitch), velocity, seconds, on});
    }
    /// A note played on the computer keyboard in the editor: it reaches armed tracks like a MIDI note (monitor,
    /// recording, capture) and is heard by step input.
    void playLive(int pitch, float velocity, bool on) {
        keyboardNotes.push({LiveSource::Keyboard, 0, int8_t(pitch), velocity, on});
    }
    /// Notes played on any input (MIDI, REC CV, computer keyboard) since the last call, for step input.
    std::vector<RecordEvent> takeLiveInput() { return std::exchange(liveInput, {}); }
    /// The keys held now on any live input, for lighting them in the editor.
    const HeldInput& heldInput() const { return inputKeys; }
    /// Launches or stops clips (DESIGN.md §10). Carried out on the next sample.
    void launch(const LaunchEvent& event) { launches.push(event); }
    void launchSlot(TrackId track, int slot) { launch({LaunchEvent::Kind::Slot, track.value, slot}); }
    /// `fromSlot`: the slot whose stop square was clicked, so that square blinks until the stop happens.
    void stopTrack(TrackId track, int fromSlot = -1) {
        stopScene.store(fromSlot, std::memory_order_relaxed);
        launch({LaunchEvent::Kind::StopTrack, track.value});
    }
    void launchScene(int scene) {
        stopScene.store(scene, std::memory_order_relaxed);
        launch({LaunchEvent::Kind::Scene, 0, scene});
    }
    /// The scene column whose stop squares blink while a stop waits for the launch quantize: the scene launched or
    /// the slot clicked last in the editor, else the selected scene (the panel's LAUNCH and SCENE input).
    int queuedStopScene() const {
        int s = stopScene.load(std::memory_order_relaxed);
        return s >= 0 ? s : selectedScene();
    }
    void stopAllClips() { launch({LaunchEvent::Kind::StopAll}); }

    // ---- Clip control: a MIDI controller that launches clips (docs/DECISIONS.md §179) ----

    rack::midi::InputQueue& clipControlInput() { return controlIn; }
    /// Where the pad lights go.
    rack::midi::Output& clipControlOutput() { return controlOut; }
    const clipControl::Settings& clipControlSettings() const { return controlSettings; }
    void setClipControlSettings(const clipControl::Settings& s) { controlSettings = s; }
    /// The part of the launcher a grid controller shows.
    clipControl::Window clipControlWindow() const { return controlWindow; }
    /// Learn: the next control pressed on the controller does `action` (its control fields are ignored).
    void learnClipControl(const clipControl::Binding& action) { controlLearn = action; }
    bool learningClipControl() const { return controlLearn.has_value(); }
    void cancelClipControlLearn() { controlLearn.reset(); }
    /// The control learned for `action`, if any.
    const clipControl::Binding* clipControlFor(const clipControl::Binding& action) const;
    /// Arranger mode: the tracks the launcher took over play the arrangement again: only `track` when given, else all.
    void backToArrangement(TrackId track = TrackId()) { launch({LaunchEvent::Kind::BackToArrangement, track.value}); }
    PlayMode playMode() { return params[MODE_PARAM].getValue() > 0.5f ? PlayMode::Arranger : PlayMode::Launcher; }
    /// Switches Launcher / Arranger as one undo step.
    void setPlayMode(PlayMode mode);
    /// "Record to arrangement": what the launcher plays is written onto the timeline, as one undo step when
    /// it is switched off or the transport stops.
    bool recordingArrangement() const { return captureArmed.load(); }
    void setRecordArrangement(bool on);
    /// Clips being recorded right now, for drawing them live.
    const CaptureBuilder& capture() const { return captureBuilder; }
    LauncherStatus launcherStatus(TrackId track) const;

    // Recording (DESIGN.md §14)

    /// The record button: count-in or punch in, or punch out.
    void toggleRecord() { requestTransport(kRequestRecord); }
    /// The editor's FILL key (held): OR-ed with the panel button and the FILL gate.
    void setEditorFill(bool on) { editorFill.store(on); }
    bool recording() const { return uiRecording.load(std::memory_order_relaxed); }
    bool countingIn() const { return uiCountingIn.load(std::memory_order_relaxed); }
    const RecordSettings& recordSettings() const { return recorder.settings; }
    void setRecordSettings(const RecordSettings& settings);
    /// Takes in progress, for drawing them live.
    const Recorder& takes() const { return recorder; }
    bool canCapture() const { return recorder.canCapture(); }
    /// Turns the notes last played while not recording into a new clip on `track`. One undo step.
    ClipId capture(TrackId track) { return recorder.capture(track); }
    /// The CCs the last take moved but did not record: no lane (new lanes off), or no free AUTO channel
    /// (`channelsFull`). `serial` grows with each report, so every editor shows it once.
    struct UnlinkedControls {
        uint64_t serial = 0;
        TrackId track;
        std::vector<MidiControl> controls;
        bool channelsFull = false;
    };
    const UnlinkedControls& unlinkedControls() const { return unlinked; }
    rack::midi::InputQueue& midiInput() { return midiIn; }

    // Parameter mapping (DESIGN.md §6): track lanes drive knobs on other modules, no cable needed.

    /// The next MIDI control moved, or (for a track lane) knob touched in the rack, becomes what this lane records
    /// from: the control is linked, the knob mapped. cancelLearn() stops waiting.
    void startLearn(LaneOwner owner, AutomationId lane);
    void startLearn(TrackId track, AutomationId lane) { startLearn(LaneOwner::ofTrack(track), lane); }
    /// How many channels the AUTO REC input has patched now.
    int autoRecInputs() const { return autoRecChannels.load(std::memory_order_relaxed); }
    /// The next knob touched in the rack is turned by this modulator (docs/DEVICES.md §3 "CV out").
    void startLearn(ModulatorId modulator);
    void cancelLearn() {
        learnLane = AutomationId();
        learnTrack = TrackId();
        learnModulator = ModulatorId();
    }
    bool learning() const { return learnLane.valid() || learnModulator.valid() || learnTrack.valid(); }
    /// The next knob touched in the rack becomes something every clip of `track` can move: a mapped lane on the
    /// track, with no points, which the clips' automation view then shows (docs/DECISIONS.md §221). Nothing is made
    /// until a knob is touched.
    void startLearnForClip(TrackId track);
    AutomationId learningLane() const { return learnLane; }
    /// "VCF · Frequency", or "(missing module)".
    static std::string targetName(const ParamTarget& target);
    /// True when another mapping (a MIDI-Map, another Tessera) took this target over.
    bool targetTakenOver(AutomationId lane, int index) const;
    // Devices and modulators (docs/DEVICES.md)

    /// While a device knob or modulator setting is dragged, the engine plays `value` (normalized) before the edit
    /// is committed. releaseKnob() hands the knob back to the song.
    void holdKnob(const ParamRef& ref, float value);
    void releaseKnob() { heldKnobKey.store(0, std::memory_order_release); }
    /// A knob's value as it plays now (normalized): with modulation, or as held. Otherwise its saved value.
    float liveKnob(const ParamRef& ref) const;
    /// The same, or nothing when the engine's knob table doesn't hold `ref` (yet).
    std::optional<float> knobNow(const ParamRef& ref) const;
    /// A knob's base as it plays now: what its lane sets while the song plays, else its saved value.
    float knobBase(const ParamRef& ref) const;
    /// Whether a lane turns this knob (playing or not).
    bool automated(const ParamRef& ref) const;
    /// The lane that records this knob now (its track is armed, the song records and plays), or nullptr. Turning
    /// the knob then writes the lane instead of changing the knob.
    const AutomationEnvelope* recordingKnobLane(const ParamRef& ref) const;
    /// A modulator's output now: -1..1 when bipolar, else 0..1.
    float modulatorOutput(ModulatorId id) const;
    /// The engine's roll: what modulators and devices on "New every play" draw their random values from this play.
    uint32_t currentRoll() const { return engine.currentRoll(); }
    /// The step the Arpeggiator `id` played last, counted from where its pattern started; -1 while it plays nothing.
    int64_t arpStep(DeviceId id) const;
    /// How many notes the Arpeggiator `id` holds while it plays; 0 when it plays nothing.
    int arpHeld(DeviceId id) const;

    /// Arranger mode: some track plays a launched clip (or was stopped) instead of the arrangement.
    bool anyTrackOverridden() const;
    /// The scene the panel's LAUNCH button and the LAUNCH input start.
    int selectedScene() const { return sceneSelected.load(std::memory_order_relaxed); }
    void selectScene(int scene) { sceneSelected.store(std::max(0, scene), std::memory_order_relaxed); }
    SceneCvMode sceneCvMode() const { return sceneCv.load(); }
    void setSceneCvMode(SceneCvMode mode) { sceneCv.store(mode); }
    /// The launcher's Next actions switch (docs/DECISIONS.md §184): off holds every clip where it is. Kept in the
    /// patch, like the other performance switches, not in the song's undo history.
    bool nextActionsOn() const { return nextActionsArmed.load(std::memory_order_relaxed); }
    void setNextActionsOn(bool on) { nextActionsArmed.store(on, std::memory_order_relaxed); }

    /// Sets a param from the UI with an undo step, like turning the knob by hand.
    void setParamWithUndo(int paramId, float value, const std::string& name);
    /// Records an undo step for a param the UI already changed live (e.g. at the end of a BPM drag).
    void pushParamUndo(int paramId, float oldValue, float newValue, const std::string& name);
    const std::string& instanceName() const { return name; }
    void setInstanceName(const std::string& newName) { name = newName; }
    const std::shared_ptr<OutputBus>& outputBus() const { return bus; }
    int busSlotOf(TrackId track) const { return slots.slotOf(track); }

    int clockDivision() const { return clockDivisionIndex.load(); }
    void setClockDivision(int index);
    RunInputMode runInputMode() const { return runMode.load(); }
    void setRunInputMode(RunInputMode mode) { runMode.store(mode); }

    // Live transport state for the panel, safe to read from any thread
    // ---- Audio (docs/design/AUDIO_MIXER.md) ----------------------------------------------------------------------

    /// What a drop of audio files did, for the toast and the selection.
    struct AudioDropResult {
        ImportResult made;
        std::vector<std::string> failed; // file names that weren't audio Tessera reads
        std::vector<std::string> imported;
        bool tempoSet = false; // the first loop set the song tempo
        double oldTempo = 0, newTempo = 0;
    };
    /// Imports files as one undo step (§6.5): copies them into patch storage, guesses their tempo, places their
    /// clips as `target` says. In an empty song the first loop also sets the song tempo, in the same undo step.
    AudioDropResult importAudioFiles(const std::vector<std::string>& paths, AudioDropTarget target);
    /// What the rack adds to the mix now: each track's output bus slot and the return slots feeding tracks (§8.3).
    MixPlan currentMixPlan() const;
    /// A track's index among the tracks that make sound (the player's meters), or -1. UI thread.
    int soundIndex(TrackId track) const;
    /// A group strip's index among the player's groups (its meters), or -1 when it has none. UI thread.
    int groupIndex(GroupId group) const {
        for (size_t i = 0; i < soundGroups.size(); i++)
            if (soundGroups[i] == group)
                return int(i);
        return -1;
    }
    /// Whether anything in the song makes sound: an audio track, or audio coming back on an output module's IN.
    bool makesSound() const;
    /// The output modules whose audio inputs bring sound to `track` (or the master) now, in the order of its chain
    /// (DECISIONS §153): as the user ordered them, then by place in the rack, top to bottom, then left to right. UI
    /// thread; the pointers are good for this frame only.
    std::vector<OutputModuleBase*> sourceModules(TrackId track) const;
    /// The same, with effect loops that have no IN cable yet (they still send the sound out on OUT).
    std::vector<OutputModuleBase*> chainModules(TrackId track) const;
    /// Tells each output module whether another input of its track is soloed. UI thread, every frame.
    void applyInputSolo();
    /// A track that just got a second source: the editors toast it once (§7.8, "A new second source plays at once").
    struct NewSource {
        uint64_t serial = 0;
        TrackId track;
        int count = 0;
        int64_t module = -1; // the module that came in
    };
    const NewSource& newSource() const { return sourceNews; }

    // ---- Capture (§8.6): audio recording, bounce and export, written by a writer thread.

    /// A take being recorded now, for drawing it as it grows.
    struct LiveTake {
        TrackId track;
        double startTick = 0;
        double lengthTicks = 0;
        std::vector<float> peaks; // one per 512 frames, 0..1 of full scale
    };
    std::vector<LiveTake> liveTakes() const;
    /// Bounce (§8.6): plays `track` from a bar before `from` and records its sound at IN, before the fader, onto a
    /// new audio track under it. It stops at `to`; with `untilSilent`, once past `to` the sound stays below -60 dB
    /// for a second (at most 8 bars on). False when a bounce or export already runs.
    bool startBounce(TrackId track, Tick from, Tick to, bool untilSilent, bool muteOriginal,
                     const std::vector<ArrangementId>& only = {});
    /// Export audio (§8.6): the master, and with `stems` every heard track after its fader, into WAV files at
    /// `path` (stems beside it, "<name> - <track>.wav"). It follows Plays: on the timeline, the song (or the loop)
    /// from its start; with the clips, from now until Stop. False when a bounce or export already runs.
    bool startExport(const std::string& path, bool stems, CaptureWriter::Format format);
    /// Where the song ends on the timeline: the last clip's end, rounded up to the bar.
    Tick songEnd() const;
    /// What the last export made, once, for a toast ("Exported Song.wav and 4 stems"); then empty.
    std::string exportResult;
    /// Measures the recording offset (§8.6): plays a click on CLICK four times and times how long each takes to
    /// come back on the first armed audio track's IN; the middle value becomes the offset. False when no audio
    /// track is armed. The result arrives in exportResult's place, as a message.
    bool measureOffset();
    /// Glue across files (§3.4): renders the selected audio clips of one track, with their gains and fades, into
    /// one new file on a worker thread, then puts it in their place as one undo step. False when they aren't all
    /// audio on one track, or a glue already runs.
    bool glueAudio(TrackId track, const std::vector<ArrangementId>& instances);
    /// Render to new file: plays clip `clip`'s edits into a new file, which becomes the take the whole clip plays. The
    /// clip's gain and pitch stay settings, so they aren't baked in. One undo step. False when a glue or render is running.
    bool renderClip(ClipId clip);
    /// Stops a bounce or export and leaves nothing behind.
    void cancelCapture();
    /// True while a bounce records.
    bool bouncing() const { return bounce.has_value(); }
    /// After a bounce finished: the roll it played on and the track it bounced, so the message can offer Keep it.
    /// The editor clears the roll once it has offered it.
    uint32_t bounceRoll = 0;
    TrackId bounceTrack;
    /// Ends a bounce early, keeping what was played so far.
    void stopBounce() { requestTransport(kRequestStop); }
    /// What runs now, for the progress line: "Bouncing Bass · bar 3 of 8". Empty when nothing does.
    std::string captureStatus() const;
    /// Why the last take stopped early, once ("The disk is full: the take was kept up to there"); empty when not.
    std::string takeProblem;
    /// How a project save, open or file search is going; shown as a message by the open editor.
    std::string fileMessage;
    /// Runs `work` on a worker thread: it copies audio and may take a while. `tick` gets its progress each UI frame,
    /// and `finish` its result on the UI thread once it ends. False when another one is still running.
    bool startFileJob(std::function<bool(std::atomic<float>&)> work, std::function<void(float)> tick,
                      std::function<void(bool)> finish);
    bool fileJobRunning() const { return fileJob != nullptr; }
    /// Find, when the user accepts a different recording: copies `path` in and points source `id` at it, as one undo
    /// step. False when the file isn't audio Tessera reads.
    bool relinkAudioSource(AudioSourceId id, const std::string& path);
    /// Hear: clip `clip` plays take `take` whole for now, without changing the song. An invalid clip ends it.
    void setHeardTake(ClipId clip, int take) {
        heardClip = clip;
        heardTake = take;
    }
    ClipId heardTakeClip() const { return heardClip; }
    int heardTakeIndex() const { return heardTake; }
    /// DAWproject import (docs/DECISIONS.md §178): the song becomes `in.song` and the tempo `in.tempo`, as one undo step.
    /// Each audio file in `files` (a path on disk by source ID) is copied into the patch first; a file that can't be
    /// read adds a line to `in.leftOut`.
    void applyDawProject(dawImport::Imported& in, const std::map<uint64_t, std::string>& files);
    /// Replace file: copies `path` into patch storage and gives it to audio clip `clip` (§6.5), as one undo step.
    /// False when the file isn't audio Tessera reads.
    bool replaceAudioFile(ClipId clip, const std::string& path);
    /// This module's patch storage folder, made when needed (empty without an ID).
    std::string audioStorage() {
        setupAudioFolder();
        return audioFolder;
    }
    /// The audio store, made when the song first has audio; null before.
    AudioStore* audioStore() const { return audio.get(); }
    const AudioPlayer& audioPlayer() const { return *player; }
    AudioPlayer& audioPlayer() { return *player; }
    /// Plays a fader (`pan` false) or pan at once while the mouse drags it, before the edit lands (§8.4: no
    /// snapshot rebuild). Only the dragged control wins over its lane, and records into it while the track is armed.
    /// `track` may be the master's ID.
    void holdChannel(TrackId track, float volumeDb, float pan, bool panHeld) {
        player->hold(track.value, dbToGain(volumeDb), pan, panHeld ? AudioPlayer::kHoldPan : AudioPlayer::kHoldVolume);
    }
    /// Plays a drum lane IN's level and pan at once while the mixer drags it (its Drum Out reads the hold).
    void holdDrumInput(TrackId track, int lane, Channel channel) { drumInputHolds[{track.value, lane}] = channel; }
    void releaseDrumInputHolds() { drumInputHolds.clear(); }
    std::optional<Channel> drumInputHold(TrackId track, int lane) const {
        auto it = drumInputHolds.find({track.value, lane});
        return it == drumInputHolds.end() ? std::nullopt : std::optional<Channel>(it->second);
    }
    /// Ends the holds once the snapshot with the committed values is out, so the sound never steps back.
    void releaseChannelHolds() { releaseHolds = true; }
    /// Whether MAIN L has a cable (the master's way out).
    bool mainPatched() const { return mainConnected.load(std::memory_order_relaxed); }
    /// Whether the master has sound now: for the MAIN warnings.
    bool masterSounding() const { return player->masterLevel(0) > 1e-4f || player->masterLevel(1) > 1e-4f; }

    double playheadTicks() const { return uiPlayhead.load(std::memory_order_relaxed); }
    /// Where a ruler click waiting for its beat will land, in song ticks; NaN when none waits.
    double pendingSeekTicks() const { return uiPendingSeek.load(std::memory_order_relaxed); }
    double playTicks() const { return uiPlayTick.load(std::memory_order_relaxed); }
    bool playing() const { return uiPlaying.load(std::memory_order_relaxed); }
    double tempo() const { return uiTempo.load(std::memory_order_relaxed); }
    /// Whether the tempo lane sets the tempo now (the timeline is the one playing, with no clock patched).
    bool tempoFromLane() const { return uiTempoLane.load(std::memory_order_relaxed); }
    /// A cable on CLOCK: the tempo is the clock's, and the song follows its pulses.
    bool externalClock() const { return uiExternalClock.load(std::memory_order_relaxed); }
    int clockInputPpqn() const { return clockInPpqn.load(); }
    void setClockInputPpqn(int ppqn) { clockInPpqn.store(ppqn); }
    uint64_t activeTracks() const { return uiActiveTracks.load(std::memory_order_relaxed); }

  private:
    void handleTransportControls(const ProcessArgs& args, bool slowTick);
    /// CLOCK input: its tempo and pulses drive the song while a cable is patched.
    void followClock(const ProcessArgs& args, bool slowTick);
    void writeTransportOutputs(const ProcessArgs& args);
    void handleUiRequests();
    void handleSceneControls(bool slowTick);
    void publishLauncherStatus();
    /// Queues the launcher state of a fresh song: each track plays its first clip.
    void launchFirstClips();
    void drainCapture();
    void commitCapture();
    void restoreLauncher(const json_t* launcherJ);
    void publish(const ChangeSet& changes);
    /// Hands the engine a new snapshot. A live curve shape (Wobble and so on) plays as if it were kept, while the song
    /// itself stays without it. A bounce hears the song only.
    void publishSnapshot(ChangeSet changes);
    /// Publishes again when the live shape changed since the last snapshot, at most every kHearSeconds in a drag.
    void hearLiveShape();
    void readRecordInputs(const ProcessArgs& args);
    /// One thing a MIDI message meant, played into the engine: a note, or a value for a note or the channel.
    void playMidiEvent(const MidiEvent& event);
    void syncMappings();
    void writeMappings();
    void learnTouchedParam();
    /// The edit that adds the touched knob to the lane being learned, or null.
    CommandPtr learnLaneCommand(const ParamTarget& target);
    /// The same for startLearnForClip: the new mapped lane, or null when the track already turns that knob.
    CommandPtr learnTrackCommand(const ParamTarget& target);
    /// While learning a lane: a MIDI control moved since learning started becomes the lane's source.
    void learnMovedControl();
    /// Armed lanes record their source while the transport records; a loop wrap or stop ends the pass.
    void recordAutomation();
    bool readAutomationSource(const AutomationEnvelope& lane, float& value) const;
    /// What a mixer drag holds on one part of a track (a drum lane, an input, the clips), as a lane value; false when
    /// nothing holds it.
    bool readPartSource(TrackId track, uint64_t part, bool pan, float& value) const;
    bool holds(const ParamRef& ref) const; // the mouse holds this knob (holdKnob)
    /// The knob, device knob and AUTO REC lanes an armed track records: its own, and the playing clip's device
    /// knob lanes. None when the track isn't armed or a lane is marked "don't record".
    std::vector<const AutomationEnvelope*> recordableLanes(const Track& track) const;
    /// The launcher clip `track` plays now, or nullptr.
    const Clip* playingClip(const Track& track) const;

    /// The recorder's view of this module.
    class Host : public RecorderHost {
      public:
        explicit Host(TesseraModule& m) : m(m) {}
        const Song& song() override { return m.songData; }
        void perform(CommandPtr command) override { m.perform(std::move(command)); }
        uint64_t nextId() override { return m.songData.nextId++; }
        void launchAt(TrackId track, int slot, double playTick) override;
        PlayMode playMode() override { return m.playMode(); }
        int targetScene() override { return m.selectedScene(); }
        void controlsNotRecorded(TrackId track, const std::vector<MidiControl>& controls, bool channelsFull) override {
            m.unlinked = {m.unlinked.serial + 1, track, controls, channelsFull};
        }

      private:
        TesseraModule& m;
    };

    // UI thread
    void audioStep();
    void setupAudioFolder();
    std::string audioFolder; // this module's patch storage, once it has audio

    std::unique_ptr<AudioStore> audio;
    std::unique_ptr<AudioPlayer> player = std::make_unique<AudioPlayer>();
    Exchange<AudioSnapshot> audioSnapshots;
    uint64_t audioRevision = ~uint64_t(0), audioChanges = 0;
    double audioTempo = 0;    // the tempo the snapshot's renders were picked for
    double tempoSeen = 0;     // the tempo last time, to see it settle
    double tempoSettleAt = 0; // when the tempo last moved (seconds)
    std::atomic<float> audioRate{0};
    std::atomic<bool> mainConnected{false};
    bool releaseHolds = false;
    // Buffers a new snapshot no longer uses stay in it a second longer, so fades already reading them can finish.
    std::vector<std::pair<std::shared_ptr<const AudioBuffer>, double>> retiringBuffers;

    Song songData;
    BusSlots slots;
    SnapshotBuilder snapshotBuilder;
    std::string name;
    int64_t savedId = -1; // this module's ID when its JSON was written; differs after paste or duplicate
    EditorState editorState;
    uint64_t revision = 0;
    std::optional<LiveCurveShape> heardShape; // the live shape in the last snapshot
    ChangeSet heardChanges;                   // what it changed there: built again once it moves or goes
    double hearAgainAt = 0;
    std::map<std::pair<uint64_t, int>, Channel> drumInputHolds; // mixer drags on lane strips (UI thread)
    std::vector<TrackId> soundTracks; // the tracks of the last audio snapshot, in its order (UI thread)
    std::vector<GroupId> soundGroups; // its group strips, in its order
    uint64_t audioPlanKey = 0;        // the mix plan the last audio snapshot was built from
    std::shared_ptr<OutputBus> bus = std::make_shared<OutputBus>();

    // UI thread -> audio thread
    SnapshotExchange snapshots;
    SpscQueue<AuditionEvent, 256> auditions;
    SpscQueue<LiveNote, 256> keyboardNotes;
    std::vector<RecordEvent> liveInput;
    HeldInput inputKeys;
    SpscQueue<LaunchEvent, 256> launches;
    std::atomic<bool> captureArmed{false};

    // Audio thread -> UI
    CaptureQueue captureEvents;

    // UI thread
    CaptureBuilder captureBuilder;
    bool captureSawPlaying = false;
    Host recorderHost{*this};
    Recorder recorder{recorderHost};
    UnlinkedControls unlinked;
    NewSource sourceNews;
    struct Capture {
        enum class Kind { Take, Bounce, Export } kind = Kind::Take;
        int tap = -1;
        std::shared_ptr<FrameRing> ring;
        int writer = -1;
        std::string path;
        TrackId track;
        bool finishing = false;
        double startTick = -1;
    };
    std::vector<Capture> captures;
    struct BounceJob {
        TrackId track;
        Tick from = 0, to = 0;
        bool untilSilent = false, muteOriginal = false;
        int capture = -1; // index into captures
        double quietSince = -1;
        bool restoreLauncher = false;
        bool restoreLoop = false;
        bool reachedEnd = false;         // the playhead has passed `to`
        std::vector<ArrangementId> only; // with clips selected, the only clips of this track that sound
        TrackId placed;                  // the new track, made when the bounce starts so it shows at once
        rack::history::ComplexAction* placedAction = nullptr; // its undo step; the finished clip joins it
        bool started = false;                                 // the transport has been seen playing
        bool armed = false;                                   // its tap is armed (after the jump to the start)
        bool keep = false;                                    // it reached its end: keep the file
    };
    std::optional<BounceJob> bounce;
    /// Takes away the track a bounce made at its start, when the bounce ends with nothing to put on it.
    void removeBounceTrack(const BounceJob& job);
    /// The song as a running bounce plays it: only its track, and with clips selected only those clips. A copy, so the
    /// song itself, and any patch saved meanwhile, never holds this passing state.
    Song songAsBounceHears(const BounceJob& job) const;
    struct ExportJob {
        std::vector<int> captures;        // the master first, then the stems
        std::vector<std::string> skipped; // muted tracks, left out of the stems
        Tick from = 0, to = 0;
        bool timeline = true;
        bool started = false, armed = false, finishing = false;
        std::string name;
    };
    std::optional<ExportJob> exporting;
    struct Measure {
        TrackId track;
        std::vector<int64_t> results;
        double nextAt = 0;
        bool waiting = false;
    };
    std::optional<Measure> measure;
    struct GlueJob {
        TrackId track;
        std::vector<ArrangementId> instances;
        Tick from = 0;
        std::string path;
        ClipId renderClip; // set for Render to new file, which puts the result back into this clip
        std::thread worker;
        std::atomic<bool> done{false}, ok{false};
        ~GlueJob() {
            if (worker.joinable())
                worker.join();
        }
    };
    std::unique_ptr<GlueJob> glue;
    /// Plays `solo` from `from` to `to` at `bpm` on a worker thread, writing `job`'s file. `job` then waits for glueStep().
    void startOfflineRender(std::unique_ptr<GlueJob> job, const Song& solo, Tick from, Tick to, double bpm);
    struct FileJob {
        std::thread worker;
        std::atomic<bool> done{false}, ok{false};
        std::atomic<float> progress{0};
        std::function<void(float)> tick;
        std::function<void(bool)> finish;
        ~FileJob() {
            if (worker.joinable())
                worker.join();
        }
    };
    std::unique_ptr<FileJob> fileJob;
    ClipId heardClip;
    int heardTake = -1;
    /// Reports on a running file job and finishes it once it ends. Each UI frame.
    void fileJobStep();
    /// Set while a patch from a newer Tessera is loaded: its audio may be listed in a way this version can't read.
    bool savedByNewerVersion = false;
    /// Puts a finished glue in place. Each UI frame.
    void glueStep();
    std::atomic<bool> measureClick{false};
    /// Works a running measurement: one click at a time, then the result. Each UI frame.
    void measureStep();
    /// Works a running export: arms its taps after the jump to the start, ends it, reports. Each UI frame.
    void exportStep();

    /// Works a running bounce: its end, until silent, a stop that cancels it; then its new track. Each UI frame.
    void bounceStep();
    std::unique_ptr<CaptureWriter> captureWriter;
    int takeCounter = 0;
    /// A tap no capture uses, or -1.
    int freeTap() const;
    /// Arms a tap on each armed audio track's IN, and turns finished takes into clips (one undo step). Each UI frame.
    void captureStep();
    /// A recorded file into the song: on the track's timeline at `at`, or in its first empty slot.
    struct Take {
        std::string path;
        TrackId track;
        Tick at = 0;
        bool slot = false;
    };
    void importTakes(const std::vector<Take>& takes);
    /// Ticks per sample at the tempo now: for latency and lengths.
    double ticksPerSampleNow() const;
    std::map<uint64_t, std::vector<int64_t>> sourcesSeen; // per track: its source modules last frame
    bool sourcesSeeded = false;
    double sourcesSeededAt = 0;
    /// Marks sources counted once and reports a new second source. Each UI frame.
    void sourcesStep();
    /// Every output module of this Tessera in chain order (see sourceModules()).
    std::vector<OutputModuleBase*> orderedOutputs() const;
    /// Finds each effect loop's round trip from the cables, and gives modules from older patches the Mix that keeps
    /// them sounding the same (DECISIONS §153). `cables` maps each cable's output (module, port) to its input.
    void loopsStep(const std::vector<std::pair<std::pair<int64_t, int>, std::pair<int64_t, int>>>& cables);
    // A knob held by a drag: kind, parameter and owner packed into one word (0 = none), then its value.
    std::atomic<uint64_t> heldKnobKey{0};
    std::atomic<float> heldKnobValue{0};
    struct OwnedHandle {
        uint64_t key; // lane ID * 4 + target index, or kModulatorKey | modulator ID * 8 + route index
        int64_t moduleId;
        int paramId;
        std::unique_ptr<rack::engine::ParamHandle> handle;
    };
    std::vector<OwnedHandle> handles;
    // Handles leave the engine at once but are freed a frame later, when process() can no longer be using them.
    std::vector<std::unique_ptr<rack::engine::ParamHandle>> retiredHandles;
    uint64_t mappedRevision = ~uint64_t(0);
    LaneOwner learnOwner;
    AutomationId learnLane;
    TrackId learnTrack;          // startLearnForClip: the track whose clips get the knob
    uint32_t learnMidiMoves = 0; // midiMoves when learning started: a later count is a control moved since
    // Audio thread -> UI: the last MIDI control that moved, as (kind << 8 | cc), and how many moves so far.
    std::atomic<uint32_t> lastMidiControl{0};
    std::atomic<uint32_t> midiMoves{0};
    ModulatorId learnModulator;
    // Knob and AUTO REC lanes read this pass: each one's last value (a device knob let go keeps it), and the
    // device knobs among them, which the pass holds until it ends.
    std::map<uint64_t, float> laneValues;
    std::vector<ParamRef> recordedKnobs;
    bool automationRecording = false;

    // Audio thread -> UI
    RecordQueue recordEvents;

    // Audio thread
    Engine engine;
    float engineSampleRate = 0;
    TapTempo tapTempo;
    TransportEvents lastEvents; // written to the outputs one sample late, to line up with the output bus
    rack::dsp::BooleanTrigger playButton, resetButton, tapButton;
    rack::dsp::BooleanTrigger scenePrevButton, sceneNextButton, sceneLaunchButton, stopAllButton;
    rack::dsp::SchmittTrigger resetInput, runInput, launchInput, clockInput;
    ClockSync clockSync;
    bool clockWasPlaying = false;
    std::atomic<int> clockInPpqn{24};
    std::atomic<bool> uiExternalClock{false};
    rack::dsp::ClockDivider launcherStatusDivider;
    uint32_t slowTickCount = 0; // counts samples up to the next round of settings, buttons and lights
    rack::dsp::PulseGenerator resetPulse, eocPulse, barPulse, clickPulse;
    float clickLevel = 0;
    rack::dsp::PulseGenerator beatFlash;
    rack::dsp::BooleanTrigger recButton;
    rack::midi::InputQueue midiIn;
    // Clip control (§179): the controller's input and lights, what they do, the window, and what is lit now.
    rack::midi::InputQueue controlIn;
    rack::midi::Output controlOut;
    clipControl::Settings controlSettings;
    clipControl::Window controlWindow;
    clipControl::InputState controlState;
    std::optional<clipControl::Binding> controlLearn;
    std::map<int, clipControl::Message> controlLit;
    int controlDeviceSent = -1;
    clipControl::Layout controlLayoutSent = clipControl::Layout::Off;
    /// Reads the controller, carries out what it asks, and lights its pads; once per UI frame.
    void clipControlStep();
    /// One action from the controller.
    void clipControlDo(const clipControl::Action& a);
    /// The launcher as the controller shows it, in the window.
    clipControl::Surface clipControlSurface() const;
    /// Puts a controller's lights out and gives it back its own mode (the module goes, or the layout changes).
    void clipControlRelease();
    void sendControl(const clipControl::Message& bytes);
    rack::midi::Message midiMessage; // reused: a Message holds a vector, so a new one per sample would allocate
    MidiReader midiReader;           // audio thread
    bool midiReaderMpe = false;      // the MPE setting the reader was last given
    CvNoteInput recCv;
    bool recGateHeld = false; // a REC GATE channel is high
    float recBlink = 0;

    // Settings written on the UI thread, read on the audio thread
    std::atomic<int> clockDivisionIndex;
    std::atomic<RunInputMode> runMode{RunInputMode::Toggle};
    std::atomic<SceneCvMode> sceneCv{SceneCvMode::TenthVolt};
    std::atomic<bool> nextActionsArmed{true};
    std::atomic<int> sceneSelected{0}; // written by both threads; the last write wins
    std::atomic<int> stopScene{-1};    // UI thread: see queuedStopScene()
    std::atomic<int> transportRequests{0};
    std::atomic<double> seekTarget{0};
    std::atomic<bool> seekPending{false};
    std::atomic<int> countInBars{0};
    std::atomic<int> metronomeMode{0};
    std::atomic<float> metronomeGain{0.25f};
    Metronome metronome;
    std::atomic<bool> editorFill{false};
    std::array<std::atomic<float>, kMaxAutomationLanes> autoRecVolts{};
    std::atomic<int> autoRecChannels{0};
    std::atomic<bool> liveToKey{false};
    std::atomic<bool> newControlLanes{true};
    std::atomic<bool> replaceTakes{false};
    std::atomic<bool> mpeInput{false};

    // Audio thread -> UI
    std::atomic<double> uiPlayhead{0};
    std::atomic<double> uiPendingSeek{NAN};
    std::atomic<double> uiPlayTick{0};
    std::atomic<bool> uiPlaying{false};
    std::atomic<double> uiTempo{120};
    std::atomic<bool> uiTempoLane{false};
    std::atomic<uint64_t> uiActiveTracks{0};
    std::atomic<bool> uiRecording{false};
    std::atomic<bool> uiCountingIn{false};
    std::atomic<int> uiSceneCount{1};
    struct LauncherSlot {
        std::atomic<uint64_t> track{0};
        std::atomic<int> playing{kNoSlot};
        std::atomic<int> queued{kNothingQueued};
        std::atomic<double> position{NAN};
        std::atomic<bool> overridden{false};
        std::atomic<bool> onTimeline{false};
        std::atomic<double> elapsed{NAN};
        std::atomic<double> actionElapsed{NAN};
        std::atomic<double> queuedClipTime{NAN};
        std::array<std::atomic<double>, playheads::kMaxPlayheads> heads{};
    };
    std::array<LauncherSlot, kMaxTracks> launcherSlots; // by bus slot

    // UI thread -> audio thread: the mapped knobs process() writes.
    struct MapSlot {
        std::atomic<rack::engine::ParamHandle*> handle{nullptr};
        std::atomic<int> busSlot{-1};
        std::atomic<int> output{0};
        std::atomic<float> min{0}, max{1};
        std::atomic<bool> paused{false}; // the knob is being recorded: let the hand move it
        // A modulator's Rack knob route instead of a lane: its slot, amount and whether it swings both ways.
        std::atomic<int> modSlot{-1};
        std::atomic<float> amount{0};
        std::atomic<bool> bipolar{false};
        uint64_t lane = 0;   // UI thread only
        float written = NAN; // audio thread only
    };
    static constexpr int kMaxMaps = 128;
    std::array<MapSlot, kMaxMaps> maps;
    std::atomic<int> mapCount{0};
    rack::dsp::ClockDivider mapDivider;
};

} // namespace tessera
