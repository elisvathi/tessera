#pragma once

#include "Device.hpp"
#include "Note.hpp"

#include <array>
#include <cmath>
#include <cstdint>

/// Modulator outputs (docs/DEVICES.md §3). Pure and allocation free; the engine calls evaluate() once per control
/// block for each modulator. Randomness depends only on the song seed, the modulator and the cycle, so a loop
/// plays (and exports) the same each time.
namespace tessera::mods {

namespace knob {
enum Lfo { kShape, kSync, kRate, kSyncedRate, kPhase, kBipolar, kRestart };
enum Macro { kValue };
enum Envelope { kAttack, kDecay, kSustain, kRelease };
enum Steps { kStepCount, kStepRate, kStepSmooth, kStepBipolar, kStepPerPass };
enum Random { kRandomRate, kRandomSmooth, kRandomBipolar };
enum Ramp { kBars, kDirection, kThen, kCurve, kRampPerPass };
enum NoteFollow { kFollows, kSmooth };
enum Curve { kCurveSync, kCurveRate, kCurveRestart, kCurvePerPass }; // kept for saved songs; none is read
} // namespace knob

enum class Shape : uint8_t { Sine, Triangle, SawUp, SawDown, Square, SampleHold, SmoothRandom };
enum class Restart : uint8_t { Free, EachBar, EachNote };

/// What the last note on a modulator's track was, for Envelope and Note.
constexpr int kNoteShapeSamples = 32;
/// A curve inside a note, sampled evenly from the note's start (first) to its end (last), 0..1.
using NoteShape = std::array<float, kNoteShapeSamples>;
/// Timbre, Pressure, then the note curves by slot: the Follows choices that change while a note plays.
using NoteShapes = std::array<NoteShape, 2 + kMaxNoteCurves>;
constexpr int kFirstShapedFollow = 3; // Follows: Timbre

struct NoteValues {
    float velocity = 0, pitch = 0, release = 0, timbre = 0, pressure = 0; // 0..1 (pitch: note / 127)
    std::array<float, kMaxNoteCurves> curves{}; // the note's note curves by slot, where it starts (0..1)
    // The curves across the note, so a Note modulator follows them while it plays; null: they hold their start values.
    // Only read during trigger(), which keeps the one curve the modulator follows.
    const NoteShapes* shapes = nullptr;
};

/// What a modulator remembers between blocks.
struct State {
    uint64_t owner = 0;   // the modulator ID this state belongs to (a reused slot starts over)
    double phase = 0;     // free-running (Hz) LFOs: cycles since the last restart
    double noteAt = NAN;  // song tick of the last note, for "each note"
    bool noteNow = false; // a note started since the last block
    int64_t bar = INT64_MIN;
    float out = 0;
    float applied = 0; // the output the knob table holds now: the one before this block's
    // Envelope: seconds since the note started, how long it is held (infinite while a key is down), the level when
    // it was let go.
    double envTime = 1e9, envHold = 0;
    float envLevel = 0, releaseFrom = 0;
    NoteValues note; // Note: the last note's values
    // Note: the curve it follows across the last note (`shapeOf` is that Follows choice, -1 none), and the Follows
    // choice seen at the last block, which says which curve the next note keeps.
    NoteShape shape{};
    int8_t shapeOf = -1, follows = 0;
};

/// Where the song is for this block.
struct Clock {
    double songTick = 0;
    /// The song position as if the song loop never jumped back. A synced LFO left to run free counts from here, so a
    /// wave longer than the loop goes on instead of starting over at each wrap. NaN: the same as songTick.
    double unlooped = NAN;
    double seconds = 0; // length of this block
    TimeSig timeSig;
    uint32_t seed = 1;
    double ticksPerSecond = 1920; // the tempo, for envelopes timing a note's length
    /// The pass a note is on, for Steps and Ramp set to "Per pass" (one step per pass); -1 when there is no note,
    /// and they step once a bar instead.
    int64_t pass = -1;
    /// Ticks since the modulator's track started its clip (launched, or reached on the timeline). A Curve counts
    /// from there; NaN (a song modulator, or no clip playing) counts from the song's start instead.
    double sinceClip = NAN;
};

/// Curves saved when they could count passes drew this many ticks per pass.
constexpr Tick kPassTicks = 4 * kPpq;

/// A Curve modulator's drawn shape: points over `length` ticks, of which the segment [from, to) plays.
struct Drawn {
    const AutoPoint* points = nullptr;
    int count = 0;
    Tick length = 0;
    Tick from = 0, to = 0;
};

/// The shape of Curve modulator `m`, for evaluate().
inline Drawn drawnOf(const Modulator& m) {
    return {m.points.data(), int(m.points.size()), m.length, m.segmentStart, m.segmentEnd};
}
/// The route a Curve is drawn in: its first route to a setting, which turns that setting all the way and has no
/// amount of its own (a point's height is the setting's value). -1 for other modulators, or a Curve without one.
inline int drawnRoute(const Modulator& m) {
    if (m.type != ModulatorType::Curve)
        return -1;
    for (size_t i = 0; i < m.routes.size(); i++)
        if (m.routes[i].kind == Modulation::Kind::Param)
            return int(i);
    return -1;
}
/// Where in its drawing a Curve reads `elapsed` ticks after it started: from the segment's start, round and round.
double drawnPlace(const Drawn& drawn, double elapsed);

/// The modulator's output: -1..1 when bipolar, else 0..1. `steps` are a Steps modulator's drawn values, `drawn` a
/// Curve modulator's shape.
float evaluate(ModulatorType type, uint64_t id, const float* knobs, State& state, const Clock& clock,
               const float* steps = nullptr, int stepCount = 0, const Drawn* drawn = nullptr);
/// A Curve's value (0..1) at `t` ticks into its cycle.
float drawnAt(const Drawn& drawn, double t);
bool bipolar(ModulatorType type, const float* knobs);
/// Whether a Steps or Ramp modulator counts passes instead of time.
bool perPass(ModulatorType type, const float* knobs);
/// A "Per pass" modulator's value on pass `pass` of a note (pure: no state, no time), for drifting notes.
float passValue(ModulatorType type, uint64_t id, const float* knobs, int64_t pass, TimeSig ts, const float* steps,
                int stepCount, const Drawn* drawn = nullptr);
/// A note started on the modulator's track, lasting `lengthTicks` (infinite while a key is held).
void trigger(State& state, double songTick, double lengthTicks, const NoteValues& values, const Clock& clock);
/// A held key was let go: an envelope still holding starts its release now.
inline void releaseNote(State& state) {
    if (state.envTime < state.envHold)
        state.envHold = state.envTime;
}

/// One LFO cycle at `frac` (0..1) as -1..1; random shapes take their values for this cycle and the next.
float lfoShape(Shape shape, double frac, float thisCycle, float nextCycle);

} // namespace tessera::mods
