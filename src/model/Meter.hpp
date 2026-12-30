#pragma once

#include "Types.hpp"

#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace tessera {

/// A time signature change on the song's timeline: from `at` on, bars have `sig`. A change starts a new bar where it
/// is, so one placed inside a bar cuts that bar short.
struct MeterChange {
    Tick at = 0;
    TimeSig sig;

    bool operator==(const MeterChange& o) const { return at == o.at && sig == o.sig; }
    bool operator!=(const MeterChange& o) const { return !(*this == o); }
};

constexpr int kMaxMeterChanges = 256;

/// The bars of the song's timeline: the song's time signature from the start, then its changes. Clips count their
/// own bars in the song's first signature; the timeline (ruler, grid, metronome, launch lines, files) reads this.
/// Built from a single signature, it is that signature everywhere, so code that shows a clip can pass a TimeSig.
class Meter {
  public:
    /// One stretch of bars in one signature. The first starts at minus infinity (the count-in reads it too).
    struct Section {
        Tick start;
        Tick end; // the next section's start; kNever for the last
        TimeSig sig;
        int64_t firstBar; // 0-based number of the bar at `start`
    };
    static constexpr Tick kNever = std::numeric_limits<Tick>::max();

    Meter() : Meter(TimeSig{}) {}
    Meter(TimeSig sig); // implicit on purpose: one signature throughout
    /// `changes` sorted by `at`; changes at or before 0, repeats of the signature already playing and changes past the
    /// first `kMaxMeterChanges` are left out.
    Meter(TimeSig first, const std::vector<MeterChange>& changes);

    TimeSig base() const { return sections.front().sig; }
    bool changes() const { return sections.size() > 1; }
    const std::vector<Section>& all() const { return sections; }

    const Section& sectionAt(Tick t) const;
    TimeSig at(Tick t) const { return sectionAt(t).sig; }

    /// The 0-based bar `t` is in (floor, so the count-in's negative ticks read as bars before the first).
    int64_t barIndex(Tick t) const;
    /// Where 0-based bar `bar` starts.
    Tick barStart(int64_t bar) const;
    /// The start of the bar `t` is in (t itself on a bar line).
    Tick barLineAtOrBefore(Tick t) const;
    /// The first bar line after `t`.
    Tick nextBarLine(Tick t) const;
    /// `t` when it is a bar line, else the next one.
    Tick barLineAtOrAfter(Tick t) const { return isBarLine(t) ? t : nextBarLine(t); }
    /// `t` when it is a beat line, else the next one (bar lines are beat lines).
    Tick beatLineAtOrAfter(Tick t) const;
    /// The next line of a grid `spacing` long that starts again at each change: `spacing` ticks in the song's first
    /// signature, so a grid of N of its bars is N bars of each section's own signature. The next change's start when
    /// that comes first. Used for launch lines.
    double nextLine(double t, double spacing) const;
    /// The length of the bar `t` is in: shorter than its signature's when a change cuts it.
    Tick barLength(Tick t) const;
    bool isBarLine(Tick t) const;
    bool isBeatLine(Tick t) const;
    /// Bars, beats and ticks, 1-based like toBarBeatTick.
    BarBeatTick barBeatTick(Tick t) const;

    bool operator==(const Meter& o) const;

  private:
    std::vector<Section> sections;
};

/// The song's changes with bad ones removed: sorted, after 0, valid signatures, no two at one tick, none repeating the
/// signature before it, at most kMaxMeterChanges.
void normalizeMeterChanges(std::vector<MeterChange>& changes, TimeSig first);

/// Whether `den` is a beat unit a time signature can have: 1, 2, 4, 8, 16 or 32.
bool validDenominator(int den);
/// Whether Tessera can play `ts`: 1 to kMaxBeatsPerBar beats of a valid beat unit.
bool validSig(TimeSig ts);
constexpr int kMaxBeatsPerBar = 32;
/// `ts` with `by` more beats in a bar (fewer when negative), kept from 1 to kMaxBeatsPerBar. Dragging or scrolling
/// the top number of a time signature uses it.
TimeSig stepBeats(TimeSig ts, int by);
/// `ts` with its beat unit `by` places along 1, 2, 4, 8, 16, 32 (up is a shorter beat), kept at the ends. Dragging or
/// scrolling the bottom number uses it.
TimeSig stepBeatUnit(TimeSig ts, int by);
/// A typed time signature: "7/8", "7 8" or "7:8"; a lone number changes only the beats and keeps `now`'s unit.
/// Spaces are ignored. Nothing when it isn't one Tessera can play.
std::optional<TimeSig> parseTimeSig(const std::string& text, TimeSig now);

} // namespace tessera
