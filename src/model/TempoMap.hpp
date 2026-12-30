#pragma once

#include "Automation.hpp"

#include <vector>

namespace tessera {

struct Song;

constexpr double kMinTempo = 20;
constexpr double kMaxTempo = 300;
/// A new tempo lane reaches this far above and below the TEMPO knob.
constexpr float kDefaultTempoSpan = 40;
/// The spans the lane menu offers, in BPM each way.
constexpr float kTempoSpans[] = {5, 10, 20, 40, 80, 160};

/// The master's tempo lane, or null when the song has none.
const AutomationEnvelope* tempoLane(const Song& song);
/// The same, only when it changes the tempo: not muted and with points.
const AutomationEnvelope* playingTempoLane(const Song& song);
/// A new tempo lane: flat at the knob's tempo, kDefaultTempoSpan each way.
AutomationEnvelope makeTempoLane(AutomationId id);
/// How many BPM a tempo lane adds to the knob at lane value `value` (0..1; the middle adds nothing).
inline double tempoShift(const AutomationEnvelope& lane, float value) { return double(toVolts(lane, value)); }
/// The lane value that adds `shift` BPM.
inline float tempoValue(const AutomationEnvelope& lane, double shift) { return fromVolts(lane, float(shift)); }

/// A tempo read from a file: from `t` on, `bpm`, held to the next point or ramping to it.
struct TempoPoint {
    Tick t;
    double bpm;
    bool hold;
};
/// A tempo lane for `points` (sorted by t) over a knob set to the first point's tempo, with the smallest range of
/// kTempoSpans that holds them all. `cut` is set when one lies past the widest. No points when the tempo never moves.
AutomationEnvelope tempoLaneOf(const std::vector<TempoPoint>& points, AutomationId id, bool* cut = nullptr);

/// The song's tempo over its timeline: the TEMPO knob plus the tempo lane, kept within kMinTempo..kMaxTempo. Used off
/// the audio thread, to turn ticks into seconds for files and drawing (the engine reads the lane itself).
class TempoMap {
  public:
    /// One tempo throughout.
    explicit TempoMap(double bpm);
    /// The knob's tempo moved by `lane` (null, muted or empty: the knob's alone).
    TempoMap(double knob, const AutomationEnvelope* lane);
    TempoMap(double knob, const Song& song) : TempoMap(knob, playingTempoLane(song)) {}

    double bpmAt(double tick) const;
    /// Seconds from tick 0 to `tick` (negative before it).
    double secondsAt(double tick) const;
    /// The tick reached `seconds` after tick 0.
    double tickAt(double seconds) const;
    /// Whether the tempo never changes.
    bool steady() const { return nodes.size() <= 1; }
    /// Whether the tempo stays the same from `a` to `b`.
    bool steadyOver(double a, double b) const;

    /// Where the tempo is at one tick: the map is straight lines in BPM between these.
    struct Node {
        double tick;
        double bpm;
        double seconds; // from tick 0
    };
    /// The tempo as straight lines between nodes; constant before the first and after the last. Steps are two nodes
    /// at one tick.
    const std::vector<Node>& shape() const { return nodes; }

    /// A tempo change in a file that holds only steps (MIDI): from `at` on, `bpm`.
    struct Step {
        Tick at;
        double bpm;
    };
    /// The tempo from `from` to `to` as steps, the first at `from`. Ramps become steps `piece` ticks long, each
    /// lasting exactly as long as that stretch of the ramp, so every step lands at the right second.
    std::vector<Step> steps(Tick from, Tick to, Tick piece) const;

  private:
    void add(double tick, double bpm);
    std::vector<Node> nodes;
};

/// Seconds a stretch from tick `a` to `b` lasts when the tempo goes in a straight line from `bpmA` to `bpmB`.
double rampSeconds(double a, double b, double bpmA, double bpmB);

} // namespace tessera
