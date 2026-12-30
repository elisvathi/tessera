#include "Lengths.hpp"

#include <algorithm>
#include <cassert>

namespace tessera::lengths {

namespace {

/// The whole scale, short to long: each note value from 1/64 to 1/2 straight, triplet (T) and dotted (D); from 1/64
/// to 1/4 also as quintuplets (5:4, five in the time of four) and septuplets (7:4, seven in the time of four); then
/// whole bars.
const std::vector<Length>& scale() {
    static const std::vector<Length> all = [] {
        static const char* const kValues[] = {"1/64", "1/32", "1/16", "1/8", "1/4", "1/2"};
        std::vector<Length> l;
        for (int k = 0; k < 6; k++) {
            double value = 1.0 / double(64 >> k);
            std::string name = kValues[k];
            l.push_back({name, value});
            l.push_back({name + " T", value * 2 / 3});
            l.push_back({name + " D", value * 3 / 2});
            if (value <= 0.25) {
                l.push_back({name + " 5:4", value * 4 / 5});
                l.push_back({name + " 7:4", value * 4 / 7});
            }
        }
        for (int bars : {1, 2, 4, 8, 16, 32, 64})
            l.push_back({bars == 1 ? std::string("1 bar") : std::to_string(bars) + " bars", double(bars), true});
        std::stable_sort(l.begin(), l.end(), [](const Length& a, const Length& b) { return a.wholes < b.wholes; });
        return l;
    }();
    return all;
}

/// The place of `name` on the scale; it must be on it.
int find(const std::string& name) {
    const std::vector<Length>& all = scale();
    auto it = std::find_if(all.begin(), all.end(), [&](const Length& l) { return l.name == name; });
    assert(it != all.end());
    return int(it - all.begin());
}

} // namespace

std::vector<Length> range(const std::string& shortest, const std::string& longest) {
    const std::vector<Length>& all = scale();
    return std::vector<Length>(all.begin() + find(shortest), all.begin() + find(longest) + 1);
}

std::vector<std::string> names(const std::vector<Length>& list) {
    std::vector<std::string> out;
    for (const Length& l : list)
        out.push_back(l.name);
    return out;
}

double ticks(const Length& l, TimeSig ts) {
    return l.bars ? l.wholes * double(ticksPerBar(ts)) : l.wholes * 4 * double(kPpq);
}

double ticksAt(const std::vector<Length>& list, int index, TimeSig ts) {
    if (list.empty())
        return 0;
    return ticks(list[size_t(std::clamp(index, 0, int(list.size()) - 1))], ts);
}

const std::vector<Length>& noteValues() {
    static const std::vector<Length> list = range(kShortest, "8 bars");
    return list;
}

const std::vector<Length>& slowValues() {
    static const std::vector<Length> list = range(kShortest, "32 bars");
    return list;
}

} // namespace tessera::lengths
