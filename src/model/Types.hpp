#pragma once

#include <cstdint>
#include <functional>

namespace tessera {

using Tick = int64_t;

/// Shape of the segment that starts at a point, on automation lanes and in notes' curves. Saved as its index: only
/// ever append.
enum class CurveType : uint8_t { Hold, Linear, Exponential, SCurve };

constexpr Tick kPpq = 960;
constexpr int kMaxTracks = 64;
constexpr int kMaxVoices = 16;
// Voices a track holds in all: with playheads, each channel has up to kMaxVoices of its own.
constexpr int kMaxTrackVoices = 64;
constexpr int kMaxAutomationLanes = 8;
constexpr int kMaxKnobLanes = 16; // lanes that turn device knobs, per track and per clip
// Lanes played into the voices instead of an AUTO channel: pitch bend (on V/OCT) and pressure (on PRESS). The
// engine keeps them after the AUTO channels, at these slots.
constexpr int kPitchLaneSlot = kMaxAutomationLanes;
constexpr int kPressureLaneSlot = kMaxAutomationLanes + 1;
// Lanes that move a track's mixer strip (docs/design/AUDIO_MIXER.md §7.3): its fader and its pan.
constexpr int kVolumeLaneSlot = kMaxAutomationLanes + 2;
constexpr int kPanLaneSlot = kMaxAutomationLanes + 3;
constexpr int kMaxPlayedLanes = kMaxAutomationLanes + 4;

/// A strongly typed ID. The Tag keeps a TrackId from being passed where a ClipId is expected.
/// Value 0 means "no ID".
template <typename Tag>
struct Id {
    uint64_t value = 0;

    constexpr Id() = default;
    constexpr explicit Id(uint64_t v) : value(v) {}

    constexpr bool valid() const { return value != 0; }
    constexpr bool operator==(Id o) const { return value == o.value; }
    constexpr bool operator!=(Id o) const { return value != o.value; }
    constexpr bool operator<(Id o) const { return value < o.value; }
};

using TrackId = Id<struct TrackTag>;
using ClipId = Id<struct ClipTag>;
using NoteId = Id<struct NoteTag>;
using ArrangementId = Id<struct ArrangementTag>;
using AutomationId = Id<struct AutomationTag>;
using GroupId = Id<struct GroupTag>;
using MarkerId = Id<struct MarkerTag>;
using DeviceId = Id<struct DeviceTag>;
using ModulatorId = Id<struct ModulatorTag>;
using PlayheadId = Id<struct PlayheadTag>;
using AudioSourceId = Id<struct AudioSourceTag>;
using AudioRegionId = Id<struct AudioRegionTag>;

struct TimeSig {
    int num = 4;
    int den = 4;

    bool operator==(const TimeSig& o) const { return num == o.num && den == o.den; }
    bool operator!=(const TimeSig& o) const { return !(*this == o); }
};

constexpr Tick ticksPerBeat(TimeSig ts) { return kPpq * 4 / ts.den; }
constexpr Tick ticksPerBar(TimeSig ts) { return ticksPerBeat(ts) * ts.num; }

/// Bars, beats and ticks are 1-based for display ("1.1.0" is the song start).
struct BarBeatTick {
    int64_t bar;
    int beat;
    Tick tick;
};

inline BarBeatTick toBarBeatTick(Tick t, TimeSig ts) {
    Tick bar = ticksPerBar(ts);
    Tick beat = ticksPerBeat(ts);
    // Floor division so negative positions (count-in) still read sensibly.
    int64_t barIndex = t >= 0 ? t / bar : -((-t + bar - 1) / bar);
    Tick inBar = t - barIndex * bar;
    return {barIndex + 1, int(inBar / beat) + 1, inBar % beat};
}

/// Which voice (poly channel) a new note takes (docs/design/TIES_VOICES.md §3).
enum class VoiceAllocation : uint8_t {
    Rotate, // the next free voice after the last one used
    Reuse,  // the voice that played this pitch last, even while it still sounds
    Reset,  // the lowest free voice; notes starting together go low to high
    Channel // note channel N plays on voice N (wrapping past the voice count)
};

} // namespace tessera

namespace std {
template <typename Tag>
struct hash<tessera::Id<Tag>> {
    size_t operator()(tessera::Id<Tag> id) const noexcept { return hash<uint64_t>()(id.value); }
};
} // namespace std
