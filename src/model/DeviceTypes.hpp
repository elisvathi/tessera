#pragma once

#include "Clip.hpp"
#include "Device.hpp"

#include <string>
#include <vector>

/// What each device and modulator knob means (docs/DEVICES.md §2–3): name, range, unit, default. Knobs are
/// stored normalized (0..1); these tables turn that into what the user sees. The lists are append-only, so
/// saved patches keep their meaning: new knobs go at the end.
namespace tessera::devices {

struct ParamInfo {
    /// Mask: a set of up to 16 things (the Note Filter's channels), bit n for the n-th; stored as the set's number
    /// over 65535, which a float holds exactly. Modulators, lanes and curves never move it.
    enum class Kind : uint8_t { Number, Integer, Exponential, Choice, Toggle, Mask };
    const char* name;
    Kind kind = Kind::Number;
    float min = 0, max = 1; // display units; Exponential needs min > 0
    float def = 0;          // display units (a choice's index, 0/1 for a toggle)
    const char* unit = "";  // "%", "st", "ms", "Hz", "°", "bars"...
    std::vector<std::string> choices;

    /// Knobs that can go below zero draw from their middle.
    bool bipolar() const { return kind != Kind::Choice && kind != Kind::Toggle && min < 0 && max > 0; }
    /// Whether modulators, automation lanes and curves may move it.
    bool movable() const { return kind != Kind::Mask; }
};

struct TypeInfo {
    const char* name;
    std::vector<ParamInfo> params;
    // For the browser: its group ("Pitch", "Rhythm", "Feel"; "Motion" etc. for modulators), what it does in a few
    // words, and other words people search for ("delay" finds Echo).
    const char* group = "";
    const char* description = "";
    const char* keywords = "";
};

const TypeInfo& deviceInfo(DeviceType type);
const TypeInfo& modulatorInfo(ModulatorType type);
/// The settings every playhead in a Playheads device has (docs/design/PLAYHEADS.md §4).
const TypeInfo& playheadInfo();
const ParamInfo* playheadParamInfo(int param);
/// A Motion device's knobs (docs/design/PLAYHEADS.md §6): the same as deviceInfo(DeviceType::Motion).
const TypeInfo& motionInfo();
/// The parameter list a reference points into, or nullptr when the type is unknown.
const ParamInfo* paramInfo(DeviceType type, int param);
const ParamInfo* paramInfo(ModulatorType type, int param);

/// Normalized (0..1) to display units and back. Integers and choices land on whole values.
float display(const ParamInfo& p, float normalized);
float normalize(const ParamInfo& p, float value);
float defaultNormalized(const ParamInfo& p);
/// "+3 st", "75%", "1/16", "On": a knob's value as the user reads it.
std::string format(const ParamInfo& p, float normalized);

/// A new device or modulator with every knob at its default and the type's name.
Device makeDevice(DeviceType type, DeviceId id);
Modulator makeModulator(ModulatorType type, ModulatorId id);
/// The `index`-th playhead of a device (from 0): named "Playhead 1"…, on channel 1…, every setting at its default.
Playhead makePlayhead(PlayheadId id, int index);

/// The lengths and rates note devices offer (Note Length, Arpeggiator, Note Repeat, Echo): 1/64 to 8 bars with the
/// triplets, dotted values, quintuplets and septuplets, short to long (Lengths.hpp).
const std::vector<std::string>& rateNames();
/// The length of rate choice `index` in ticks (bars follow the time signature), at least one. Not rounded: a 1/16 7:4
/// is 137.14 ticks, so seven of them still make a beat.
double rateTicks(int index, TimeSig ts);
/// The synced rates modulators offer (LFO, Steps, Random): the same, on to 32 bars.
const std::vector<std::string>& slowRateNames();
/// The length of slow rate choice `index` in ticks, not rounded, at least one.
double slowRateTicks(int index, TimeSig ts);
/// The choice of length `name` ("1/16", "1/8 T", "2 bars") in either list: they agree up to 8 bars.
int rateIndex(const std::string& name);

} // namespace tessera::devices
