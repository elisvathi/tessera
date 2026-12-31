#pragma once

#include "../../model/Device.hpp"
#include "../../model/Scale.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// What a device card says in words (docs/DEVICES.md §1.1): which settings sit on which picture, the values a tag
/// steps through, how a tag reads, what typing in its panel finds, and each picture's caption. No Rack here, so it is
/// unit tested; the strip (DeviceStrip) and the pictures (DeviceTiles) draw from it.
namespace tessera::tags {

/// How a setting's tag behaves and how its panel lays out its choices.
enum class Family : uint8_t {
    Plain,     // a short list of names, chips in a grid
    Number,    // a number in steps; the panel shows a few of them
    Length,    // note lengths: straight, triplet and dotted rows (signed for a playhead's Offset)
    Rate,      // a playhead's speed: faster, normal, slower
    Curve,     // a playhead's Curve: each shape drawn
    Direction, // a playhead's direction, or a step order with its step size
    Toggle,    // a small switch
    Channels   // a set of MIDI channels (the Note Filter)
};

/// One cell under a picture: the setting it shows (a device knob, for the Playheads card a playhead setting, or a
/// modulator's setting), its icon, how many units wide it is, and the step a number moves by. A cell one unit wide
/// shows an icon alone: the choice's own, or a switch's. A wider one shows the setting's icon and its value.
struct TagSpec {
    int param;
    Family family;
    const char* icon = "";
    int units = 2;
    float step = 1;
    bool iconOnly() const { return units == 1; }
};

/// One picture of a device: its name (empty when the device has only this one) and the cells under it. The picture is
/// as wide as its cells.
struct TileSpec {
    const char* name;
    std::vector<TagSpec> tags;
    /// The cells' widths in units, together: the picture's width follows from it.
    int units() const;
};

/// The pictures of a device type, left to right. The Playheads card's tags are playhead settings.
const std::vector<TileSpec>& tilesOf(DeviceType type);
/// An Arpeggiator's one picture while it plays a written line (Pattern), with the settings that still apply.
const TileSpec& patternTile();
/// The cells of a modulator's settings, left to right. An LFO has both its rates; only the one that applies shows.
const std::vector<TagSpec>& cellsOf(ModulatorType type);

/// A device's, a modulator's and a setting's icon, as icons:: paths.
const char* iconOf(DeviceType type);
const char* iconOf(ModulatorType type);
const char* settingIcon(DeviceType type, int param);
const char* settingIcon(ModulatorType type, int param);
/// The icon of choice `index` of a setting picked by its icon ("" when its choices have none). A switch has two.
const char* choiceIcon(DeviceType type, int param, int index);
const char* choiceIcon(ModulatorType type, int param, int index);
/// The icon of a playhead's Curve or Speed curve: the shape itself.
const char* curveIcon(int index);
/// What a modulator's switch that is really a choice of two reads: "Bipolar" or "Unipolar" for its polarity. Empty for
/// a plain switch.
std::string choiceOfTwo(ModulatorType type, int param, bool on);
/// A modulator setting's value (normalized) as its cell reads it: short, so it fits. "5 ms", "0.20 s", "1 bar", "90°".
std::string cellText(ModulatorType type, int param, float normalized);
/// Whether a modulator's setting shows faint, because it does nothing now: a Steps rate while it steps once a pass.
bool dimmed(ModulatorType type, int param, const std::vector<float>& normalized);
/// Whether a modulator's setting has a cell now: an LFO shows the one rate that applies.
bool shown(ModulatorType type, int param, const std::vector<float>& normalized);

/// A playhead's Direction tag stands for two settings: values 0..3 are the directions, 4..7 the step orders after
/// "In order" (Outside in, Inside out, Odd then even, Shuffle).
constexpr int kDirectionValues = 8;

/// One note of an Arpeggiator's written line as it sounds, for its picture: its step, its height in semitones, how
/// long it is in steps and how strong (0..1).
struct LineNote {
    int step;
    float pitch, gate, velocity;
};

/// A setting's values as one device shows them now, in display units (a choice's index, a number in its units),
/// indexed by parameter. `channels` is the Note Filter's channel set (bit n = channel n + 1; 0 = any).
struct Values {
    std::array<float, 32> v{};
    uint16_t channels = 0;
    /// The key the device works in now, for captions that name notes (the Scale device on Clip or Song).
    int keyRoot = 0;
    uint16_t keyMask = 0xFFF;
    /// An Arpeggiator on Pattern: how its line sounds.
    std::vector<LineNote> line;
    float operator[](int k) const { return k >= 0 && k < int(v.size()) ? v[size_t(k)] : 0.f; }
    int i(int k) const;
};

/// Every value a tag steps through, in the order dragging goes (short to long, slow to fast, low to high).
struct ValueList {
    Family family = Family::Plain;
    std::vector<float> values;        // display units
    std::vector<std::string> labels;  // as the tag and the panel read: "1/16 T", "+3 st", "50%", "−1/8"
    int def = 0;                      // the default's place in the list
    int zero = -1;                    // a signed length list: where "0" is
    int size() const { return int(values.size()); }
    /// The place of the value nearest to `value` (display units).
    int nearest(float value) const;
};

/// The values of tag `spec` on a device of `type` (a playhead setting on the Playheads card).
ValueList valueList(DeviceType type, const TagSpec& spec);
/// The Direction tag's eight values: the directions, then the step orders.
ValueList directionList();

/// A value as the tag reads it, cut into the parts it is typeset from: "−" or "+", a whole number or a fraction, a
/// small unit ("st", "%", "×") and a small mark (T for triplet, D for dotted). Plain names are all in `text`.
struct ValueText {
    std::string sign;
    std::string text;     // a name, or the whole number
    std::string num, den; // a fraction, stacked when drawn
    std::string unit;
    std::string mark;
};
ValueText splitLabel(const std::string& label);

/// Whether a tag shows faint, because it does nothing now: Times and Curve while Piece is Off, or a Note Length
/// setting its Mode doesn't use.
bool dimmed(DeviceType type, int param, const Values& v);

/// What typing in a panel finds: the closest value's place, and whether it is exactly what was typed. "1/8t",
/// "3/16", "1.5", "reverse", "ease out", "-1/16".
struct Match {
    int index = -1;
    bool exact = false;
};
std::optional<Match> match(const ValueList& list, const std::string& query);

/// "Any", "All", "1, 2, 10", "1–4, 10": a channel set (bit n = channel n + 1) as its tag reads.
std::string channelsText(uint16_t mask);
/// "1-4, 10", "any", "all": a typed channel set; nullopt when it can't be read.
std::optional<uint16_t> parseChannels(const std::string& text);

/// Picture `tile`'s caption for a device of `type`: what the picture can't say, following the values.
std::string caption(DeviceType type, int tile, const Values& v);

/// How many sixteenths a length value lasts in 4/4 (a playhead's Piece or Offset, a device's Rate): the pictures
/// and captions draw lengths in these.
double sixteenthsOf(DeviceType type, int param, float value);
/// A playhead's speed for its Rate value (1 = normal).
double rateOf(float value);
/// The pitches a Chord device builds on middle C in C major, low to high, as the engine builds them.
std::vector<int> chordOnC(const Values& v);
/// Which of `n` held notes an Arpeggiator's `pattern` plays at step `k`, as its picture and caption show it (the
/// random patterns use fixed numbers, so the picture stays still).
int arpStep(int pattern, int n, int k);

} // namespace tessera::tags
