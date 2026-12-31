#include "doctest.h"

#include "../src/model/DeviceTypes.hpp"
#include "../src/model/Devices.hpp"
#include "../src/model/Modulators.hpp"
#include "../src/model/Playheads.hpp"
#include "../src/ui/interaction/DeviceTags.hpp"

#include <set>
#include <string>

using namespace tessera;
using namespace tessera::tags;
namespace mk = mods::knob;

namespace {

/// The tag spec for `param` on a device of `type`.
TagSpec specOf(DeviceType type, int param) {
    for (const TileSpec& t : tilesOf(type))
        for (const TagSpec& s : t.tags)
            if (s.param == param)
                return s;
    FAIL("no tag for that setting");
    return {};
}

/// The label typing `query` lands on.
std::string found(const ValueList& list, const std::string& query) {
    auto m = match(list, query);
    return m ? list.labels[size_t(m->index)] : "(none)";
}

} // namespace

TEST_SUITE("device tags") {
    TEST_CASE("every device has one to three pictures, the Playheads card four") {
        for (int t = 0; t < kDeviceTypeCount; t++) {
            const auto& tiles = tilesOf(DeviceType(t));
            CHECK(tiles.size() >= 1);
            CHECK(tiles.size() <= (DeviceType(t) == DeviceType::Playheads ? 4u : 3u));
        }
    }

    TEST_CASE("a device's lengths drag from short to long, and read typeset") {
        ValueList rates = valueList(DeviceType::Echo, specOf(DeviceType::Echo, chain::knob::kTime));
        REQUIRE(rates.size() == 32);
        CHECK(rates.labels.front() == "1/64 7:4");
        CHECK(rates.labels.back() == "8 bars");
        for (int k = 1; k < rates.size(); k++)
            CHECK(sixteenthsOf(DeviceType::Echo, chain::knob::kTime, rates.values[size_t(k)]) >
                  sixteenthsOf(DeviceType::Echo, chain::knob::kTime, rates.values[size_t(k - 1)]));
        CHECK(rates.labels[size_t(rates.def)] == "1/8");

        ValueText t = splitLabel("1/16 T");
        CHECK(t.num == "1");
        CHECK(t.den == "16");
        CHECK(t.mark == "T");
        ValueText semis = splitLabel("−3 st");
        ValueText septuplet = splitLabel("1/16 7:4");
        CHECK(septuplet.num == "1");
        CHECK(septuplet.den == "16");
        CHECK(septuplet.mark == "7:4");
        CHECK(semis.sign == "−");
        CHECK(semis.text == "3");
        CHECK(semis.unit == "st");
        CHECK(splitLabel("2 bars").text == "2 bars");
        CHECK(splitLabel("3/2x").unit == "×");
    }

    TEST_CASE("typing finds the closest choice") {
        ValueList lengths = valueList(DeviceType::Echo, specOf(DeviceType::Echo, chain::knob::kTime));
        CHECK(found(lengths, "1/8t") == "1/8 T");
        CHECK(found(lengths, "3/16") == "1/8 D");
        CHECK(match(lengths, "3/16")->exact);
        CHECK(found(lengths, "1 bar") == "1 bar");
        CHECK(found(lengths, "2bars") == "2 bars");
        CHECK(!match(lengths, "1/9")->exact);
        // Tuplets, by their mark, by name, or as the part of a whole note they are.
        CHECK(found(lengths, "1/16 7:4") == "1/16 7:4");
        CHECK(found(lengths, "1/16 sept") == "1/16 7:4");
        CHECK(found(lengths, "1/28") == "1/16 7:4");
        CHECK(match(lengths, "1/28")->exact);
        CHECK(found(lengths, "1/8 quint") == "1/8 5:4");
        CHECK(found(lengths, "1/20") == "1/16 5:4");

        ValueList over = valueList(DeviceType::Playheads, specOf(DeviceType::Playheads, playheads::knob::kSpeedOver));
        CHECK(found(over, "1/2") == "1/2");
        CHECK(found(over, "2bars") == "2 bars");

        ValueList rate = valueList(DeviceType::Playheads, specOf(DeviceType::Playheads, playheads::knob::kRate));
        CHECK(found(rate, "1.5") == "3/2x");
        CHECK(found(rate, "2") == "2x");
        CHECK(found(rate, "7") == "7x");
        CHECK(found(rate, "5/2") == "5/2x");
        CHECK(found(rate, "64x") == "64x");

        CHECK(found(directionList(), "reverse") == "Backward");
        CHECK(found(directionList(), "shuffle") == "Shuffle");

        ValueList curve = valueList(DeviceType::Playheads, specOf(DeviceType::Playheads, playheads::knob::kCurve));
        CHECK(found(curve, "ease out") == "Ease out");
        CHECK(found(curve, "swing") == "Swing light");

        ValueList offset = valueList(DeviceType::Playheads, specOf(DeviceType::Playheads, playheads::knob::kTimeOffset));
        CHECK(found(offset, "1/8") == "+1/8");
        CHECK(found(offset, "-1/16") == "−1/16");
        CHECK(offset.labels[size_t(offset.zero)] == "0");

        ValueList gate = valueList(DeviceType::Echo, specOf(DeviceType::Echo, chain::knob::kEchoGate));
        CHECK(found(gate, "52") == "50%");
        CHECK(found(gate, "zzz") == "(none)");
    }

    TEST_CASE("numbers step by their tag's step, with sign and unit") {
        ValueList pitch = valueList(DeviceType::Echo, specOf(DeviceType::Echo, chain::knob::kEchoPitch));
        CHECK(pitch.labels.front() == "−12 st");
        CHECK(pitch.labels[size_t(pitch.def)] == "0 st");
        CHECK(pitch.labels.back() == "+12 st");
        ValueList gate = valueList(DeviceType::Echo, specOf(DeviceType::Echo, chain::knob::kEchoGate));
        CHECK(gate.values[1] - gate.values[0] == doctest::Approx(5));
        ValueList lowest = valueList(DeviceType::NoteFilter, specOf(DeviceType::NoteFilter, chain::knob::kLowest));
        CHECK(lowest.labels[60] == "C4");
    }

    TEST_CASE("channel sets read as runs and are typed the same way") {
        CHECK(channelsText(0) == "Any");
        CHECK(channelsText(0xFFFF) == "All");
        CHECK(channelsText(0b1000000011) == "1, 2, 10");
        CHECK(channelsText(0b1000001111) == "1–4, 10");
        CHECK(parseChannels("1-4, 10") == uint16_t(0b1000001111));
        CHECK(parseChannels("any") == uint16_t(0));
        CHECK(parseChannels("ALL") == uint16_t(0xFFFF));
        CHECK(parseChannels("3 5") == uint16_t(0b10100));
        CHECK(!parseChannels("17"));
        CHECK(!parseChannels("4-2"));
        CHECK(!parseChannels("x"));
    }

    TEST_CASE("captions say what the picture can't") {
        Values v;
        v.v[size_t(chain::knob::kSemitones)] = 7;
        CHECK(caption(DeviceType::Transpose, 0, v) == "A fifth up");
        v.v[size_t(chain::knob::kOctaves)] = -1;
        CHECK(caption(DeviceType::Transpose, 0, v) == "A fourth down");

        Values chord; // Major, close, in root position
        chord.v[size_t(chain::knob::kChord)] = 3;
        CHECK(caption(DeviceType::Chord, 0, chord) == "On C: C E G");
        chord.v[size_t(chain::knob::kInversion)] = 1;
        CHECK(caption(DeviceType::Chord, 0, chord) == "On C: E G C");

        Values arp;
        arp.v[size_t(chain::knob::kArpOctaves)] = 1;
        CHECK(caption(DeviceType::Arpeggiator, 0, arp) == "On C E G: C E G C E G C E …");

        Values groove;
        groove.v[size_t(chain::knob::kGrooveSwing)] = 62;
        CHECK(caption(DeviceType::Groove, 0, groove) == "Lazy");

        Values ph;
        int plus8 = playheads::choiceIndex(playheads::offsetNames(), "+1/8");
        ph.v[size_t(playheads::knob::kTimeOffset)] = float(plus8);
        CHECK(caption(DeviceType::Playheads, 2, ph) == "A canon, 1/8 behind");
        ph.v[size_t(playheads::knob::kRate)] = float(playheads::choiceIndex(playheads::rateNames(), "2x"));
        CHECK(caption(DeviceType::Playheads, 0, ph) == "2 passes a bar");
        ph.v[size_t(playheads::knob::kRepeatSize)] = float(playheads::choiceIndex(playheads::repeatNames(), "1/8"));
        ph.v[size_t(playheads::knob::kRepeatTimes)] = 4;
        CHECK(caption(DeviceType::Playheads, 3, ph) == "Fills 1/2, then moves on");
        CHECK(caption(DeviceType::Playheads, 1, ph) == "Steady speed");
        ph.v[size_t(playheads::knob::kSpeedCurve)] = float(playheads::choiceIndex(playheads::curveNames(), "Ease in"));
        ph.v[size_t(playheads::knob::kSpeedOver)] = float(playheads::choiceIndex(playheads::speedOverNames(), "1/2"));
        CHECK(caption(DeviceType::Playheads, 1, ph) == "Starts slow, catches up each 1/2");

        Values filter;
        filter.v[size_t(chain::knob::kEvery)] = 1;
        filter.channels = 0b11;
        CHECK(caption(DeviceType::NoteFilter, 1, filter) == "Only 2 of the 16 channels");
    }

    TEST_CASE("settings that don't apply are dimmed") {
        Values v;
        CHECK(dimmed(DeviceType::Playheads, playheads::knob::kRepeatTimes, v));
        v.v[size_t(playheads::knob::kRepeatSize)] = 3;
        CHECK(!dimmed(DeviceType::Playheads, playheads::knob::kRepeatTimes, v));
        CHECK(dimmed(DeviceType::Playheads, playheads::knob::kSpeedOver, v));
        v.v[size_t(playheads::knob::kSpeedCurve)] = 2;
        CHECK(!dimmed(DeviceType::Playheads, playheads::knob::kSpeedOver, v));
        Values len; // Mode Scale
        CHECK(!dimmed(DeviceType::NoteLength, chain::knob::kScaleBy, len));
        CHECK(dimmed(DeviceType::NoteLength, chain::knob::kLength, len));
        CHECK(dimmed(DeviceType::NoteLength, chain::knob::kOverlap, len));
    }

    TEST_CASE("every cell has an icon, and one picked by its icon has one for each choice") {
        for (int t = 0; t < kDeviceTypeCount; t++) {
            auto type = DeviceType(t);
            CHECK(std::string(iconOf(type)) != "");
            std::vector<TileSpec> tiles = tilesOf(type);
            if (type == DeviceType::Arpeggiator)
                tiles.push_back(patternTile());
            for (const TileSpec& tile : tiles)
                for (const TagSpec& s : tile.tags) {
                    CAPTURE(devices::deviceInfo(type).name);
                    CAPTURE(s.param);
                    CHECK(std::string(s.icon) != "");
                    CHECK(std::string(settingIcon(type, s.param)) == s.icon);
                    if (!s.iconOnly() || s.family == Family::Toggle)
                        continue;
                    int n = s.family == Family::Direction ? kDirectionValues : valueList(type, s).size();
                    std::set<std::string> seen;
                    for (int k = 0; k < n; k++)
                        seen.insert(choiceIcon(type, s.param, k));
                    CHECK(seen.count("") == 0);
                    CHECK(int(seen.size()) == n); // no two choices look the same
                }
        }
        for (int t = 0; t < kModulatorTypeCount; t++) {
            auto type = ModulatorType(t);
            CHECK(std::string(iconOf(type)) != "");
            for (const TagSpec& s : cellsOf(type)) {
                CAPTURE(devices::modulatorInfo(type).name);
                CAPTURE(s.param);
                const devices::ParamInfo* info = devices::paramInfo(type, s.param);
                REQUIRE(info);
                CHECK(std::string(s.icon) != "");
                if (!s.iconOnly() || s.family == Family::Toggle)
                    continue;
                int n = info->kind == devices::ParamInfo::Kind::Toggle ? 2 : int(info->choices.size());
                std::set<std::string> seen;
                for (int k = 0; k < n; k++)
                    seen.insert(choiceIcon(type, s.param, k));
                CHECK(seen.count("") == 0);
                CHECK(int(seen.size()) == n);
            }
        }
    }

    TEST_CASE("every setting of a modulator has a cell") {
        for (int t = 0; t < kModulatorTypeCount; t++) {
            auto type = ModulatorType(t);
            if (type == ModulatorType::Curve)
                continue; // drawn, not set
            CHECK(cellsOf(type).size() == devices::modulatorInfo(type).params.size());
        }
    }

    TEST_CASE("a modulator's cell reads its value short") {
        auto text = [](ModulatorType type, int param, float value) {
            return cellText(type, param, devices::normalize(*devices::paramInfo(type, param), value));
        };
        CHECK(text(ModulatorType::Envelope, mk::kAttack, 5) == "5 ms");
        CHECK(text(ModulatorType::Envelope, mk::kRelease, 200) == "0.20 s");
        CHECK(text(ModulatorType::Lfo, mk::kPhase, 90) == "90°");
        CHECK(text(ModulatorType::Lfo, mk::kRate, 1) == "1.00 Hz");
        CHECK(text(ModulatorType::Ramp, mk::kBars, 1) == "1 bar");
    }

    TEST_CASE("an LFO has a cell for the one rate that applies") {
        std::vector<float> values(devices::modulatorInfo(ModulatorType::Lfo).params.size(), 0.f);
        values[size_t(mk::kSync)] = 1;
        CHECK(shown(ModulatorType::Lfo, mk::kSyncedRate, values));
        CHECK_FALSE(shown(ModulatorType::Lfo, mk::kRate, values));
        values[size_t(mk::kSync)] = 0;
        CHECK_FALSE(shown(ModulatorType::Lfo, mk::kSyncedRate, values));
        CHECK(shown(ModulatorType::Lfo, mk::kRate, values));
        CHECK(shown(ModulatorType::Lfo, mk::kShape, values));
    }

    TEST_CASE("the rate of Steps is faint while it moves one step a pass") {
        std::vector<float> values(devices::modulatorInfo(ModulatorType::Steps).params.size(), 0.f);
        values[size_t(mk::kStepPerPass)] = 0;
        CHECK_FALSE(dimmed(ModulatorType::Steps, mk::kStepRate, values));
        values[size_t(mk::kStepPerPass)] = 1;
        CHECK(dimmed(ModulatorType::Steps, mk::kStepRate, values));
        CHECK_FALSE(dimmed(ModulatorType::Steps, mk::kStepCount, values));
    }
}
