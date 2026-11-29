#include "Meter.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

namespace {

/// Floor division for ticks, so negative positions land in the bar before.
int64_t floorDiv(Tick a, Tick b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

constexpr int kBeatUnits[] = {1, 2, 4, 8, 16, 32};

} // namespace

bool validDenominator(int den) { return den == 1 || den == 2 || den == 4 || den == 8 || den == 16 || den == 32; }

bool validSig(TimeSig ts) { return ts.num >= 1 && ts.num <= kMaxBeatsPerBar && validDenominator(ts.den); }

TimeSig stepBeats(TimeSig ts, int by) { return {std::clamp(ts.num + by, 1, kMaxBeatsPerBar), ts.den}; }

TimeSig stepBeatUnit(TimeSig ts, int by) {
    constexpr int count = int(sizeof(kBeatUnits) / sizeof(kBeatUnits[0]));
    int i = int(std::find(kBeatUnits, kBeatUnits + count, ts.den) - kBeatUnits);
    if (i == count) // not a unit Tessera plays: start from a quarter
        i = 2;
    return {ts.num, kBeatUnits[std::clamp(i + by, 0, count - 1)]};
}

std::optional<TimeSig> parseTimeSig(const std::string& text, TimeSig now) {
    std::vector<int> numbers;
    bool inNumber = false;
    for (char ch : text) {
        if (ch >= '0' && ch <= '9') {
            if (!inNumber)
                numbers.push_back(0);
            inNumber = true;
            numbers.back() = std::min(numbers.back() * 10 + (ch - '0'), 1000);
        } else if (ch == '/' || ch == ' ' || ch == ':') {
            inNumber = false;
        } else {
            return std::nullopt;
        }
    }
    TimeSig ts = now;
    if (numbers.size() == 1)
        ts.num = numbers[0];
    else if (numbers.size() == 2)
        ts = {numbers[0], numbers[1]};
    else
        return std::nullopt;
    if (!validSig(ts))
        return std::nullopt;
    return ts;
}

Meter::Meter(TimeSig sig) { sections.push_back({std::numeric_limits<Tick>::min(), kNever, sig, 0}); }

Meter::Meter(TimeSig first, const std::vector<MeterChange>& changes) : Meter(first) {
    for (const MeterChange& c : changes) {
        if (int(sections.size()) > kMaxMeterChanges)
            break;
        Section& last = sections.back();
        if (c.at <= 0 || c.at <= last.start || c.sig == last.sig || !validSig(c.sig))
            continue;
        Tick bar = ticksPerBar(last.sig);
        Tick from = std::max<Tick>(last.start, 0);
        // A cut bar still counts as a bar.
        int64_t bars = (last.start < 0 ? 0 : last.firstBar) + (c.at - from + bar - 1) / bar;
        last.end = c.at;
        sections.push_back({c.at, kNever, c.sig, bars});
    }
}

const Meter::Section& Meter::sectionAt(Tick t) const {
    // Few sections, read often from the start of the song: a linear scan from the back is fine and allocation free.
    for (size_t i = sections.size(); i-- > 1;)
        if (t >= sections[i].start)
            return sections[i];
    return sections.front();
}

int64_t Meter::barIndex(Tick t) const {
    const Section& s = sectionAt(t);
    Tick from = s.start < 0 ? 0 : s.start;
    return s.firstBar + floorDiv(t - from, ticksPerBar(s.sig));
}

Tick Meter::barStart(int64_t bar) const {
    for (size_t i = sections.size(); i-- > 1;)
        if (bar >= sections[i].firstBar)
            return sections[i].start + (bar - sections[i].firstBar) * ticksPerBar(sections[i].sig);
    return bar * ticksPerBar(sections.front().sig);
}

Tick Meter::barLineAtOrBefore(Tick t) const {
    const Section& s = sectionAt(t);
    Tick from = s.start < 0 ? 0 : s.start;
    Tick bar = ticksPerBar(s.sig);
    return from + floorDiv(t - from, bar) * bar;
}

Tick Meter::nextBarLine(Tick t) const {
    const Section& s = sectionAt(t);
    Tick next = barLineAtOrBefore(t) + ticksPerBar(s.sig);
    return std::min(next, s.end);
}

Tick Meter::barLength(Tick t) const {
    Tick start = barLineAtOrBefore(t);
    return nextBarLine(start) - start;
}

Tick Meter::beatLineAtOrAfter(Tick t) const {
    Tick bar = barLineAtOrBefore(t);
    Tick beat = ticksPerBeat(sectionAt(t).sig);
    Tick line = bar + (t - bar + beat - 1) / beat * beat;
    return std::min(line, nextBarLine(t));
}

double Meter::nextLine(double t, double spacing) const {
    if (spacing <= 0)
        return t;
    const Section& s = sectionAt(Tick(std::floor(t)));
    double origin = double(std::max<Tick>(s.start, 0));
    Tick baseBar = ticksPerBar(base());
    double step = spacing;
    if (changes() && Tick(spacing) % baseBar == 0)
        step = double(Tick(spacing) / baseBar * ticksPerBar(s.sig));
    double next = origin + std::ceil((t - origin) / step - 1e-9) * step;
    return s.end == kNever ? next : std::min(next, double(s.end));
}

bool Meter::isBarLine(Tick t) const { return barLineAtOrBefore(t) == t; }

bool Meter::isBeatLine(Tick t) const {
    const Section& s = sectionAt(t);
    return (t - barLineAtOrBefore(t)) % ticksPerBeat(s.sig) == 0;
}

BarBeatTick Meter::barBeatTick(Tick t) const {
    const Section& s = sectionAt(t);
    Tick inBar = t - barLineAtOrBefore(t);
    Tick beat = ticksPerBeat(s.sig);
    return {barIndex(t) + 1, int(inBar / beat) + 1, inBar % beat};
}

bool Meter::operator==(const Meter& o) const {
    if (sections.size() != o.sections.size())
        return false;
    for (size_t i = 0; i < sections.size(); i++)
        if (sections[i].start != o.sections[i].start || sections[i].sig != o.sections[i].sig)
            return false;
    return true;
}

void normalizeMeterChanges(std::vector<MeterChange>& changes, TimeSig first) {
    std::stable_sort(changes.begin(), changes.end(),
                     [](const MeterChange& a, const MeterChange& b) { return a.at < b.at; });
    std::vector<MeterChange> kept;
    TimeSig playing = first;
    for (const MeterChange& c : changes) {
        if (c.at <= 0 || !validSig(c.sig))
            continue;
        if (!kept.empty() && kept.back().at == c.at) {
            // The later one at the same tick wins.
            kept.pop_back();
            playing = kept.empty() ? first : kept.back().sig;
        }
        if (c.sig == playing || int(kept.size()) >= kMaxMeterChanges)
            continue;
        kept.push_back(c);
        playing = c.sig;
    }
    changes = std::move(kept);
}

} // namespace tessera
