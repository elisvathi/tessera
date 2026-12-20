#include "DeviceTypes.hpp"

#include "Chord.hpp"
#include "Lengths.hpp"
#include "Playheads.hpp"
#include "Scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tessera::devices {

namespace {

using K = ParamInfo::Kind;

ParamInfo number(const char* name, float min, float max, float def, const char* unit) {
    return {name, K::Number, min, max, def, unit, {}};
}
ParamInfo integer(const char* name, float min, float max, float def, const char* unit = "") {
    return {name, K::Integer, min, max, def, unit, {}};
}
ParamInfo exponential(const char* name, float min, float max, float def, const char* unit) {
    return {name, K::Exponential, min, max, def, unit, {}};
}
ParamInfo choice(const char* name, std::vector<std::string> choices, int def) {
    return {name, K::Choice, 0, float(choices.size() - 1), float(def), "", std::move(choices)};
}
ParamInfo toggle(const char* name, bool def) { return {name, K::Toggle, 0, 1, def ? 1.f : 0.f, "", {}}; }
ParamInfo mask(const char* name) { return {name, K::Mask, 0, 65535, 0, "", {}}; }

/// Note devices' lengths and rates, and modulators' synced rates, from the one scale (Lengths.hpp), short to long.
std::vector<std::string> rates() { return lengths::names(lengths::noteValues()); }
std::vector<std::string> slowRates() { return lengths::names(lengths::slowValues()); }
/// The place of a length in rates() or slowRates() (the same up to 8 bars).
int rateAt(const char* name) { return playheads::choiceIndex(rates(), name); }

std::vector<std::string> noteNames() { return {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; }

std::vector<std::string> scaleNames() {
    std::vector<std::string> out;
    for (const ScaleDef& s : builtinScales())
        out.push_back(s.name);
    return out;
}

std::vector<std::string> chordNames() {
    std::vector<std::string> out;
    for (const ChordShapeInfo& c : chordShapes())
        out.push_back(c.name);
    return out;
}

/// "Step 5 velocity" and the like, for the Arpeggiator's 64 step settings: built once and never changed, so the
/// names its ParamInfos point at stay put.
const std::vector<std::string>& arpStepNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> out;
        for (const char* what : {"velocity", "gate", "octave", "move"})
            for (int k = 1; k <= 16; k++)
                out.push_back("Step " + std::to_string(k) + " " + what);
        return out;
    }();
    return names;
}

/// The Arpeggiator's Pattern line settings after its first seven: the Move row's unit, the four rows' lengths, then
/// each row's 16 steps.
void addArpLineParams(std::vector<ParamInfo>& params) {
    params.push_back(choice("Move by", {"Semitones", "Key steps", "Chord notes"}, 0));
    for (const char* row : {"Velocity steps", "Gate steps", "Octave steps", "Move steps"})
        params.push_back(integer(row, 1, 16, 16));
    const std::vector<std::string>& names = arpStepNames();
    for (int k = 0; k < 16; k++)
        params.push_back(number(names[size_t(k)].c_str(), 0, 100, 100, "%"));
    for (int k = 0; k < 16; k++)
        params.push_back(number(names[size_t(16 + k)].c_str(), 5, 200, 50, "%"));
    for (int k = 0; k < 16; k++)
        params.push_back(integer(names[size_t(32 + k)].c_str(), -3, 3, 0, "oct"));
    for (int k = 0; k < 16; k++)
        params.push_back(integer(names[size_t(48 + k)].c_str(), -12, 12, 0));
    // Each row's whole-row setting, added to every step (the engine clamps the sum to the step's range).
    params.push_back(number("Velocity, every step", -100, 100, 0, "%"));
    params.push_back(number("Gate, every step", -200, 200, 0, "%"));
    params.push_back(integer("Octave, every step", -3, 3, 0, "oct"));
    params.push_back(integer("Move, every step", -12, 12, 0));
}

std::vector<TypeInfo> buildDevices() {
    std::vector<TypeInfo> t(kDeviceTypeCount);
    t[size_t(DeviceType::Transpose)] = {"Transpose",
                                        {integer("Semitones", -24, 24, 0, "st"), integer("Octaves", -4, 4, 0, "oct"),
                                         integer("Key steps", -14, 14, 0, "steps")}};
    t[size_t(DeviceType::Scale)] = {"Scale",
                                    {choice("Key from", {"Clip", "Song", "Fixed"}, 0), choice("Root", noteNames(), 0),
                                     choice("Scale", scaleNames(), 0),
                                     choice("Notes off key", {"Nearest", "Up", "Down", "Drop"}, 0)}};
    t[size_t(DeviceType::Velocity)] = {"Velocity",
                                       {number("Curve", -100, 100, 0, "%"), number("Min", 0, 100, 0, "%"),
                                        number("Max", 0, 100, 100, "%"), number("Random", 0, 100, 0, "%")}};
    t[size_t(DeviceType::NoteLength)] = {
        "Note Length",
        {choice("Mode", {"Scale", "Fixed", "Legato"}, 0), exponential("Scale", 5, 400, 100, "%"),
         choice("Length", rates(), rateAt("1/16")), number("Overlap", 0, 100, 0, "% of 1/16")}};
    t[size_t(DeviceType::Chord)] = {"Chord",
                                    {choice("Chord", chordNames(), 0), toggle("In key", true),
                                     integer("Inversion", -3, 3, 0), choice("Voicing", {"Close", "Open", "Drop 2"}, 0),
                                     number("Strum", 0, 100, 0, "% of 1/16")}};
    t[size_t(DeviceType::Arpeggiator)] = {
        "Arpeggiator",
        {choice("Pattern",
                {"Up", "Down", "Up-down", "Up & down", "Down-up", "Down & up", "Converge", "Diverge",
                 "Converge & diverge", "Thumb up", "Thumb up-down", "Pinky up", "Pinky up-down", "As played", "Random",
                 "Random other", "Random once", "Shuffle", "Walk", "Pattern", "Chord"},
                0),
         choice("Rate", rates(), rateAt("1/16")), number("Gate", 5, 200, 80, "%"), integer("Octaves", 1, 4, 1),
         number("Swing", 0, 100, 0, "%"), choice("Velocity", {"As played", "Fixed", "Accent"}, 0),
         toggle("Hold", false)}};
    addArpLineParams(t[size_t(DeviceType::Arpeggiator)].params);
    t[size_t(DeviceType::NoteRepeat)] = {
        "Note Repeat",
        {choice("Rate", rates(), rateAt("1/16")), number("Gate", 5, 100, 50, "%"), number("Decay", 0, 100, 0, "%")}};
    t[size_t(DeviceType::Echo)] = {"Echo",
                                   {choice("Time", rates(), rateAt("1/8")), integer("Repeats", 1, 16, 3),
                                    number("Decay", 0, 100, 30, "%"), integer("Pitch", -12, 12, 0, "st"),
                                    number("Gate", 5, 100, 50, "%")}};
    t[size_t(DeviceType::Random)] = {
        "Random", {integer("Pitch", 0, 12, 0, "steps"), toggle("In key", true), number("Drop", 0, 100, 0, "%")}};
    t[size_t(DeviceType::Humanize)] = {"Humanize",
                                       {number("Timing", 0, 50, 0, "% of 1/16"), number("Velocity", 0, 100, 0, "%"),
                                        number("Length", 0, 100, 0, "%")}};
    t[size_t(DeviceType::Groove)] = {"Groove", {number("Swing", 50, 75, 58, "%"), choice("Grid", {"1/16", "1/8"}, 0)}};
    t[size_t(DeviceType::NoteFilter)] = {
        "Note Filter",
        {integer("Lowest", 0, 127, 0), integer("Highest", 0, 127, 127), number("Min velocity", 0, 100, 0, "%"),
         number("Max velocity", 0, 100, 100, "%"), integer("Every", 1, 16, 1), integer("Offset", 0, 15, 0),
         mask("Channels")}};
    t[size_t(DeviceType::Playheads)] = {"Playheads",
                                        {choice("Restart", {"Clip start", "Every N bars"}, 0),
                                         integer("Restart bars", 1, 64, 4, "bars"),
                                         choice("Same note", {"Play each", "Play once"}, 1)}};
    t[size_t(DeviceType::Motion)] = {"Motion",
                                     {integer("Pitch", -24, 24, 0, "steps"), integer("Time", 0, 16, 0, "steps"),
                                      number("Length", -90, 400, 0, "%"), number("Velocity", -100, 100, 0, "%"),
                                      toggle("In key", true)}};
    auto about = [&t](DeviceType type, const char* group, const char* description, const char* keywords) {
        TypeInfo& info = t[size_t(type)];
        info.group = group;
        info.description = description;
        info.keywords = keywords;
    };
    about(DeviceType::Transpose, "Pitch", "moves notes up or down, also within the key",
          "shift octave pitch key semitone");
    about(DeviceType::Scale, "Pitch", "keeps every note in a key", "key quantize mode snap");
    about(DeviceType::Chord, "Pitch", "turns each note into a chord", "harmony triad stack voicing");
    about(DeviceType::Arpeggiator, "Rhythm", "plays held notes one at a time", "arp pattern sequence");
    about(DeviceType::Echo, "Rhythm", "repeats notes, fading out", "delay repeat feedback");
    about(DeviceType::NoteRepeat, "Rhythm", "plays every note again while it lasts, chords too",
          "repeat retrigger ratchet stutter roll");
    about(DeviceType::NoteLength, "Rhythm", "shorter, longer or legato notes", "gate legato duration staccato");
    about(DeviceType::Velocity, "Feel", "softer, harder, or within a range", "dynamics accent compress loudness");
    about(DeviceType::Humanize, "Feel", "loosens timing, velocity and length a little on every pass",
          "humanize loose feel timing velocity length");
    about(DeviceType::Groove, "Feel", "swings this track its own way, in place of the song's swing",
          "swing shuffle groove triplet feel");
    about(DeviceType::Random, "Feel", "changes pitches and drops notes on every pass", "variation chance random drop");
    about(DeviceType::NoteFilter, "Feel", "lets only some notes through", "filter range every skip thin channel part");
    about(DeviceType::Playheads, "Source", "reads the clip with several playheads",
          "playhead canon reverse speed time bend");
    about(DeviceType::Motion, "Source", "moves chosen notes a little on every pass: drift, evolve",
          "motion drift evolve move notes per pass");
    return t;
}

std::vector<TypeInfo> buildModulators() {
    std::vector<TypeInfo> t(kModulatorTypeCount);
    t[size_t(ModulatorType::Lfo)] = {
        "LFO",
        {choice("Shape", {"Sine", "Triangle", "Saw up", "Saw down", "Square", "Sample & hold", "Smooth random"}, 0),
         toggle("Sync", true), exponential("Rate", 0.01f, 50, 1, "Hz"),
         choice("Synced rate", slowRates(), rateAt("1 bar")), number("Phase", 0, 360, 0, "°"), toggle("Bipolar", true),
         choice("Restart", {"Free", "Each bar", "Each note"}, 0)}};
    t[size_t(ModulatorType::Envelope)] = {
        "Envelope",
        {exponential("Attack", 1, 10000, 5, "ms"), exponential("Decay", 1, 10000, 200, "ms"),
         number("Sustain", 0, 100, 60, "%"), exponential("Release", 1, 10000, 300, "ms")}};
    t[size_t(ModulatorType::Steps)] = {"Steps",
                                       {integer("Steps", 1, kMaxSteps, 8), choice("Rate", slowRates(), rateAt("1/16")),
                                        number("Smooth", 0, 100, 0, "%"), toggle("Bipolar", false),
                                        toggle("Per pass", false)}};
    t[size_t(ModulatorType::Random)] = {
        "Random",
        {choice("Rate", slowRates(), rateAt("1/4")), number("Smooth", 0, 100, 0, "%"), toggle("Bipolar", false)}};
    t[size_t(ModulatorType::Ramp)] = {"Ramp",
                                      {integer("Length", 1, 64, 8, "bars"), choice("Direction", {"Rise", "Fall"}, 0),
                                       choice("Then", {"Hold", "Loop"}, 0), number("Curve", -100, 100, 0, "%"),
                                       toggle("Per pass", false)}};
    t[size_t(ModulatorType::Macro)] = {"Macro", {number("Value", 0, 100, 0, "%")}};
    t[size_t(ModulatorType::Note)] = {
        "Note",
        // Note curves follow by slot; the editor shows the track's own names.
        {choice("Follows",
                {"Velocity", "Pitch", "Release", "Timbre", "Pressure", "Curve 1", "Curve 2", "Curve 3", "Curve 4",
                 "Curve 5", "Curve 6", "Curve 7", "Curve 8"},
                0),
         exponential("Smooth", 1, 2000, 1, "ms")}};
    t[size_t(ModulatorType::Curve)] = {"Curve",
                                       // Kept so saved knobs keep their places; none is read or shown: a curve
                                       // plays its segment from when its track's clip started.
                                       {toggle("Sync", true), exponential("Rate", 0.01f, 20, 0.5f, "Hz"),
                                        choice("Restart", {"Free", "Each bar", "Each note"}, 0),
                                        choice("Counts in", {"Time", "Passes"}, 0)}};
    auto about = [&t](ModulatorType type, const char* group, const char* description, const char* keywords) {
        TypeInfo& info = t[size_t(type)];
        info.group = group;
        info.description = description;
        info.keywords = keywords;
    };
    about(ModulatorType::Lfo, "Motion", "a wave that keeps moving: sine, saw, square…", "oscillator wobble sweep");
    about(ModulatorType::Steps, "Motion", "a pattern of values you draw", "sequence step pattern");
    about(ModulatorType::Curve, "Motion", "a shape you draw, of any length; a part of it plays and repeats",
          "draw shape curve lfo");
    about(ModulatorType::Random, "Motion", "a new random value at a steady rate", "noise sample hold chaos");
    about(ModulatorType::Ramp, "Motion", "rises or falls over several bars: builds, fades", "build riser fade");
    about(ModulatorType::Envelope, "Notes", "rises and falls with each note", "adsr attack decay");
    about(ModulatorType::Note, "Notes", "follows the last note's velocity, pitch…", "key track velocity follow");
    about(ModulatorType::Macro, "Hand", "one knob that turns many", "control knob master");
    return t;
}

TypeInfo buildPlayhead() {
    using namespace playheads;
    return {"Playhead",
            {choice("Rate", playheads::rateNames(), choiceIndex(playheads::rateNames(), "1x")),
             choice("Direction", {"Forward", "Backward", "Ping-pong", "Freeze"}, 0),
             integer("Start", 0, 256, 0, "steps"),
             integer("Region start", 0, kMaxRegionSteps, 0, "steps"),
             integer("Region length", 0, kMaxRegionSteps, 0, "steps"),
             choice("Piece", repeatNames(), 0),
             integer("Times", 2, 16, 2),
             choice("Curve", curveNames(), 0),
             number("Bend amount", 0, 100, 50, "%"),
             choice("Bend cycle", cycleNames(), 2),
             integer("Old offset", -16, 16, 0, "steps"),
             choice("Length", {"As written", "Follows playhead", "Fixed"}, 1),
             choice("Fixed length", fixedLengthNames(), choiceIndex(fixedLengthNames(), "1/16")),
             choice("Path", {"From settings", "Drawn"}, 0),
             choice("Path cycle", pathCycleNames(), choiceIndex(pathCycleNames(), "1 bar")),
             integer("Octave", -4, 4, 0, "oct"),
             integer("Steps", -14, 14, 0, "steps"),
             choice("Notes", {"All", "Lowest", "Highest"}, 0),
             toggle("Invert", false),
             number("Velocity", -100, 100, 0, "%"),
             choice("Order", {"In order", "Outside in", "Inside out", "Odd then even", "Shuffle"}, 0),
             choice("Order step", orderStepNames(), choiceIndex(orderStepNames(), "1/8")),
             choice("On a jump", {"Retrigger", "Let ring"}, 0),
             toggle("On", true),
             choice("Offset", playheads::offsetNames(), choiceIndex(playheads::offsetNames(), "0")),
             choice("Speed curve", curveNames(), 0),
             choice("Speed over", speedOverNames(), choiceIndex(speedOverNames(), "1 bar"))}};
}

const std::vector<TypeInfo>& deviceTable() {
    static const std::vector<TypeInfo> table = buildDevices();
    return table;
}

const std::vector<TypeInfo>& modulatorTable() {
    static const std::vector<TypeInfo> table = buildModulators();
    return table;
}

} // namespace

const TypeInfo& deviceInfo(DeviceType type) {
    return deviceTable()[size_t(std::clamp(int(type), 0, kDeviceTypeCount - 1))];
}

const TypeInfo& modulatorInfo(ModulatorType type) {
    return modulatorTable()[size_t(std::clamp(int(type), 0, kModulatorTypeCount - 1))];
}

const TypeInfo& playheadInfo() {
    static const TypeInfo info = buildPlayhead();
    return info;
}

const TypeInfo& motionInfo() { return deviceInfo(DeviceType::Motion); }

const ParamInfo* playheadParamInfo(int param) {
    const TypeInfo& t = playheadInfo();
    return param >= 0 && param < int(t.params.size()) ? &t.params[size_t(param)] : nullptr;
}

const ParamInfo* paramInfo(DeviceType type, int param) {
    const TypeInfo& t = deviceInfo(type);
    return param >= 0 && param < int(t.params.size()) ? &t.params[size_t(param)] : nullptr;
}

const ParamInfo* paramInfo(ModulatorType type, int param) {
    const TypeInfo& t = modulatorInfo(type);
    return param >= 0 && param < int(t.params.size()) ? &t.params[size_t(param)] : nullptr;
}

float display(const ParamInfo& p, float n) {
    n = std::clamp(n, 0.f, 1.f);
    switch (p.kind) {
    case K::Integer:
    case K::Choice:
    case K::Mask:
        return std::round(p.min + n * (p.max - p.min));
    case K::Toggle:
        return n >= 0.5f ? 1.f : 0.f;
    case K::Exponential:
        return p.min * std::pow(p.max / p.min, n);
    case K::Number:
    default:
        return p.min + n * (p.max - p.min);
    }
}

float normalize(const ParamInfo& p, float v) {
    if (p.max <= p.min)
        return 0;
    float n;
    switch (p.kind) {
    case K::Toggle:
        return v >= 0.5f ? 1.f : 0.f;
    case K::Exponential:
        n = std::log(std::max(v, p.min) / p.min) / std::log(p.max / p.min);
        break;
    case K::Integer:
    case K::Choice:
    case K::Mask:
        n = (std::round(v) - p.min) / (p.max - p.min);
        break;
    case K::Number:
    default:
        n = (v - p.min) / (p.max - p.min);
        break;
    }
    return std::clamp(n, 0.f, 1.f);
}

float defaultNormalized(const ParamInfo& p) { return normalize(p, p.def); }

std::string format(const ParamInfo& p, float n) {
    float v = display(p, n);
    char text[64];
    switch (p.kind) {
    case K::Choice: {
        size_t i = size_t(std::clamp<int>(int(v), 0, int(p.choices.size()) - 1));
        return p.choices.empty() ? "" : p.choices[i];
    }
    case K::Toggle:
        return v > 0.5f ? "On" : "Off";
    case K::Mask: {
        int bits = int(v);
        if (bits == 0)
            return "Any";
        std::string out;
        for (int k = 0; k < 16; k++)
            if (bits & (1 << k))
                out += (out.empty() ? "" : ", ") + std::to_string(k + 1);
        return out;
    }
    case K::Integer:
        snprintf(text, sizeof(text), p.min < 0 ? "%+.0f%s%s" : "%.0f%s%s", double(v), p.unit[0] ? " " : "", p.unit);
        return text;
    case K::Exponential:
        snprintf(text, sizeof(text), v < 10 ? "%.2f %s" : "%.0f %s", double(v), p.unit);
        return text;
    case K::Number:
    default: {
        bool percent = p.unit[0] == '%';
        snprintf(text, sizeof(text), p.min < 0 ? "%+.0f%s%s" : "%.0f%s%s", double(v), percent ? "" : " ", p.unit);
        return text;
    }
    }
}

Device makeDevice(DeviceType type, DeviceId id) {
    Device d;
    d.id = id;
    d.type = type;
    d.name = deviceInfo(type).name;
    for (const ParamInfo& p : deviceInfo(type).params)
        d.params.push_back(defaultNormalized(p));
    return d;
}

Playhead makePlayhead(PlayheadId id, int index) {
    Playhead p;
    p.id = id;
    p.name = "Playhead " + std::to_string(index + 1);
    p.color = uint8_t(index % 16);
    p.channel = uint8_t(index % 16 + 1);
    for (const ParamInfo& info : playheadInfo().params)
        p.params.push_back(defaultNormalized(info));
    return p;
}

Modulator makeModulator(ModulatorType type, ModulatorId id) {
    Modulator m;
    m.id = id;
    m.type = type;
    m.name = modulatorInfo(type).name;
    for (const ParamInfo& p : modulatorInfo(type).params)
        m.params.push_back(defaultNormalized(p));
    if (type == ModulatorType::Steps)
        m.steps = {1, 0.25f, 0.75f, 0.5f, 1, 0, 0.6f, 0.3f};
    if (type == ModulatorType::Curve) {
        // One bar, up and down around "no change".
        Tick bar = 4 * kPpq;
        m.length = bar;
        m.points = {{0, 0.5f, CurveType::Linear, 0},
                    {bar / 4, 1, CurveType::Linear, 0},
                    {bar * 3 / 4, 0, CurveType::Linear, 0},
                    {bar, 0.5f, CurveType::Linear, 0}};
        m.segmentEnd = bar;
    }
    return m;
}

const std::vector<std::string>& rateNames() {
    static const std::vector<std::string> names = rates();
    return names;
}

double rateTicks(int index, TimeSig ts) { return std::max(1.0, lengths::ticksAt(lengths::noteValues(), index, ts)); }

const std::vector<std::string>& slowRateNames() {
    static const std::vector<std::string> names = slowRates();
    return names;
}

int rateIndex(const std::string& name) { return playheads::choiceIndex(slowRateNames(), name); }

double slowRateTicks(int index, TimeSig ts) {
    return std::max(1.0, lengths::ticksAt(lengths::slowValues(), index, ts));
}

} // namespace tessera::devices
