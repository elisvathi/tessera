#pragma once

#include "ArrangementEdits.hpp"
#include "AutomationEdits.hpp"
#include "Commands.hpp"
#include "MidiReader.hpp"
#include "NoteEdits.hpp"

#include <jansson.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

/// Turning recorded notes into song edits (DESIGN.md §14). Each function returns one undo step.
namespace tessera {

/// What recording onto the timeline does to clips already there. Merge: the take goes into the clip playing there
/// (a new clip only where none plays). Stack: a new clip on top, the old one untouched. Replace: a new clip, the
/// old ones cut around it.
enum class ArrangerRecordMode : uint8_t { Merge, Stack, Replace };

/// Recording settings of one Tessera, saved with it (not song content, so not undoable).
/// When the metronome sounds on MAIN (§8.5).
enum class MetronomeMode : uint8_t { Off, CountIn, Recording, Always };

struct RecordSettings {
    static constexpr int kMaxCountInBars = 2;

    int countInBars = 0; // 0 = off
    int clipBars = 0;    // launcher: a new clip's length; 0 = until recording stops, rounded up to the bar
    ArrangerRecordMode arranger = ArrangerRecordMode::Merge;
    Tick quantize = 0; // input quantize grid; 0 = off
    float strength = 1;
    bool toKey = false;          // incoming pitches snap to the key
    bool mpe = false;            // MIDI input reads MPE: each note on its own channel (docs/design/EXPRESSION_INPUT.md)
    bool newControlLanes = true; // a moved CC that no lane records gets one in the take's clip; off: left out
    MetronomeMode metronome = MetronomeMode::Off;
    float metronomeDb = -12; // its level on MAIN
    // How late audio comes back through the sound card and into an armed track (§8.6), measured or typed:
    // recordings are moved earlier by this much.
    int recordOffsetSamples = 0;

    bool operator==(const RecordSettings& o) const {
        return countInBars == o.countInBars && clipBars == o.clipBars && arranger == o.arranger &&
               quantize == o.quantize && strength == o.strength && toKey == o.toKey && mpe == o.mpe &&
               newControlLanes == o.newControlLanes && metronome == o.metronome && metronomeDb == o.metronomeDb &&
               recordOffsetSamples == o.recordOffsetSamples;
    }

    json_t* toJson() const;
    /// Missing or bad fields keep their defaults.
    static RecordSettings fromJson(const json_t* j);
};

/// A recorded note in the ticks of where it lands (clip ticks or timeline ticks).
struct TakeNote {
    Tick start = 0;
    Tick length = 1;
    int8_t pitch = 60;
    float velocity = 0.8f;
    float release = 0.5f;
    uint8_t channel = 1;
    bool tied = false; // continues the note before it (a key played legato on a one-voice track)
    // What was played on the note itself (poly aftertouch, MPE), across the note: pitch in semitones, else 0..1.
    std::vector<ExprPoint> pitchExpr, timbreExpr, pressureExpr;
};

/// What one source sent during a take, in the ticks of where it lands, already thinned: a MIDI control, or the
/// knob or AUTO REC channel of a track lane (`source`, whose own points don't matter).
struct TakeLane {
    MidiControl control;
    std::optional<AutomationEnvelope> source;
    std::vector<AutoPoint> points; // sorted by t
};

/// Everything a take records: the notes and the controls moved while they were played.
struct Take {
    std::vector<TakeNote> notes;
    std::vector<TakeLane> lanes;

    Take() = default;
    Take(std::vector<TakeNote> notes) : notes(std::move(notes)) {}
    bool empty() const { return notes.empty() && lanes.empty(); }
};

/// The name a lane recording `control` gets, e.g. "Pitch bend", "Mod wheel (CC 1)", "CC 20".
std::string midiControlName(MidiControl control);

/// A new lane for a MIDI control: pitch bend on the voices' pitch (±2 semitones), pressure on PRESS, a CC on AUTO
/// channel `output` (0..10 V; switch controls such as sustain step instead of gliding).
AutomationEnvelope makeMidiLane(AutomationId id, MidiControl control, int output, uint32_t color);

/// A timeline take's knob and AUTO REC values written into the track's own lanes (Arranger mode keeps them there,
/// song-wide like a mix). Null when there is nothing to write.
CommandPtr recordTrackLanes(const Song& song, TrackId track, const std::vector<TakeLane>& take);

/// Whether a take records into a lane now (shown on the lane): Off when its track isn't armed or it has no source,
/// Records, Missing when its source isn't there (`why` says what), Kept when it is marked "don't record".
enum class LaneRecordState { Off, Records, Missing, Kept };
/// `autoRecInputs` is how many AUTO REC channels are patched; `knobExists` says whether a mapped rack knob is there.
LaneRecordState laneRecordState(const Song& song, LaneOwner owner, const AutomationEnvelope& lane, int autoRecInputs,
                                const std::function<bool(const ParamTarget&)>& knobExists, std::string* why = nullptr);
/// What a lane records from, short: "CC 1", "bend", "pressure", "knob", "AUTO REC 3", "device knob"; "" for none.
std::string laneSourceLabel(const AutomationEnvelope& lane);
/// Where a lane plays: "AUTO 3", "V/OCT", "PRESS", or "knob".
std::string laneOutputLabel(const AutomationEnvelope& lane);

/// Every clip a track plays: its launcher clips and the clips on its timeline.
std::vector<const Clip*> clipsOf(const Song& song, const Track& track);
/// The AUTO channel a CC lane of `track` should use: the one a lane for the same control has anywhere on the track,
/// else the first channel no lane or note curve of the track uses (`pending` counts too: lanes about to be added),
/// one no modulator moves first. -1 when all channels are taken.
int midiLaneOutput(const Song& song, const Track& track, MidiControl control,
                   const std::vector<AutomationEnvelope>& pending);

/// The lane that records `control` on the track itself, else on one of its clips; null when there is none. A take's
/// new lane for that CC copies it, so the CC keeps one AUTO channel on the track.
const AutomationEnvelope* midiLaneOf(const Song& song, const Track& track, MidiControl control);

/// Bank select (CC 0 and 32) and the channel mode messages (CC 120-127, such as "all notes off"): they pick a sound
/// or reset a synth, so they never get a lane.
bool isSetupControl(MidiControl control);

/// Values over time, as (tick, value) pairs in increasing tick order.
using TimedValues = std::vector<std::pair<double, float>>;

/// A note's curve from what its key played, across the note from `start` for `length` ticks, thinned. Pressure and
/// bend start from 0 when the key moved them only later; a curve that stayed at rest is empty.
std::vector<ExprPoint> noteCurve(NoteCurve curve, const TimedValues& values, double start, double length);

/// A lane's points from what a control sent (values 0..1), thinned. Switch controls (sustain and the other pedals,
/// CC 64-69) step between off and on instead.
std::vector<AutoPoint> lanePoints(MidiControl control, const TimedValues& values);

/// Which of `values` (at increasing ticks `ticks`) to keep so the line through the kept ones stays within
/// `tolerance` of every value; never more than `maxPoints`. The first and last are always kept.
std::vector<size_t> thinValues(const std::vector<double>& ticks, const std::vector<float>& values, float tolerance,
                               size_t maxPoints);

/// The smallest whole number of bars that holds `length` (at least one bar).
Tick wholeBars(Tick length, TimeSig ts);

/// A new looping clip of `length` holding the take, in an empty launcher slot. `nextId` gives the clip and
/// note IDs; `noteIds` receives the notes' IDs. Null when the slot is taken or doesn't exist.
CommandPtr recordNewClip(const Song& song, TrackId track, int slot, Tick length, const Take& take, const NextId& nextId,
                         ClipId* clipId = nullptr, edits::IdSet* noteIds = nullptr, const std::string& name = "");

/// Adds the take to an existing clip (loop overdub: every pass merges). Notes and lane values land modulo the
/// clip loop; a take's values replace the lane's points over the stretch they cover. Null when nothing changed.
CommandPtr recordIntoClip(const Song& song, ClipId clip, const Take& take, const NextId& nextId,
                          edits::IdSet* noteIds = nullptr);

/// Where Merge's new clip for notes outside every clip goes (timeline ticks).
struct MergeClipPlace {
    Tick origin; // where the clip itself starts: the bar line before the first note, so its grid is the song's
    Tick start;  // where it starts playing: `origin`, or later when a clip ends after that bar line
};
/// The place for Merge's new clip whose first note or value is at `first`. It never covers a clip that ends
/// between the bar line and `first`; then it starts playing where that clip ends, partway into itself, and
/// quantizing still lands on the song's beats.
MergeClipPlace mergeClipPlace(const Track& track, double first, TimeSig ts);

/// A new clip on the timeline over [from, to) holding the take (timeline ticks). The clip itself starts at
/// `origin` (at most `from`; -1 means `from`) and plays from `from`. With Stack it stacks over the clips already
/// there, which stay as they were; with Replace they are trimmed or split around it.
CommandPtr recordToArrangement(const Song& song, TrackId track, Tick from, Tick to, const Take& take,
                               ArrangerRecordMode mode, const NextId& nextId, ClipId* clipId = nullptr,
                               edits::IdSet* noteIds = nullptr, Tick origin = -1);

/// A timeline take (timeline ticks) merged into the clips playing on the track where it was played: each note and
/// lane value goes into the clip of the top instance there, at the clip time it plays (loops and stretch
/// followed), like a loop overdub. What fell where no clip plays is left in `rest`, for a new clip. `noteIds`
/// receives each changed clip with the IDs of the notes added to it. Null when nothing landed in a clip.
CommandPtr mergeIntoArrangement(const Song& song, TrackId track, const Take& take, const NextId& nextId, Take& rest,
                                std::vector<std::pair<ClipId, edits::IdSet>>* noteIds = nullptr);

/// Moves note starts toward the grid by `strength` (0..1). Lengths stay.
edits::NoteList quantizeStarts(const edits::NoteList& notes, const edits::IdSet& ids, Tick grid, float strength);

/// The recorded notes of a clip quantized, as a separate undo step so undo brings back the played timing.
CommandPtr quantizeTake(const Song& song, ClipId clip, const edits::IdSet& ids, Tick grid, float strength);

} // namespace tessera
