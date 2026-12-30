#include "Snap.hpp"

#include "Axes.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

int tupletSpace(int n) {
    int space = 1;
    while (space * 2 < n)
        space *= 2;
    return space;
}

bool validTuplet(int n) { return n >= kMinTuplet && n <= kMaxTuplet && (n & (n - 1)) != 0; }

namespace {

/// What a feel does to a straight step: a triplet is 2/3 of it, dotted 3/2, a tuplet of n space/n.
double feelScale(GridFeel feel, int tuplet) {
    switch (feel) {
    case GridFeel::Triplet:
        return 2.0 / 3;
    case GridFeel::Dotted:
        return 1.5;
    case GridFeel::Tuplet:
        return validTuplet(tuplet) ? double(tupletSpace(tuplet)) / double(tuplet) : 1;
    case GridFeel::Straight:
    default:
        return 1;
    }
}

} // namespace

double divisionTicks(GridDivision division, GridFeel feel, TimeSig ts, int tuplet) {
    Tick base = 0;
    switch (division) {
    case GridDivision::Bar:
        base = ticksPerBar(ts);
        break;
    case GridDivision::Half:
        base = kPpq * 2;
        break;
    case GridDivision::Quarter:
        base = kPpq;
        break;
    case GridDivision::Eighth:
        base = kPpq / 2;
        break;
    case GridDivision::Sixteenth:
        base = kPpq / 4;
        break;
    case GridDivision::ThirtySecond:
        base = kPpq / 8;
        break;
    case GridDivision::SixtyFourth:
        base = kPpq / 16;
        break;
    }
    return double(base) * feelScale(feel, tuplet);
}

double snapStep(const SnapSetting& snap, double pxPerTick, TimeSig ts) {
    if (!snap.enabled)
        return 0;
    if (snap.adaptive) {
        double line = double(gridSpacing(pxPerTick, ts).line);
        // Dotted lines don't follow the zoom's bars and beats, so adaptive keeps them straight, as before.
        return snap.feel == GridFeel::Dotted ? line : line * feelScale(snap.feel, snap.tuplet);
    }
    return divisionTicks(snap.division, snap.feel, ts, snap.tuplet);
}

Tick gridLine(int64_t k, double step) { return Tick(std::llround(double(k) * step)); }

Tick snapPosition(double tick, double step) {
    if (step <= 0)
        return Tick(std::llround(tick));
    return gridLine(std::llround(tick / step), step);
}

Tick gridLineBefore(double tick, double step) {
    if (step <= 0)
        return Tick(std::floor(tick));
    int64_t k = int64_t(std::floor(tick / step));
    // Rounding can put line k a little past `tick`, or line k + 1 a little before it.
    while (double(gridLine(k, step)) > tick)
        k--;
    while (double(gridLine(k + 1, step)) <= tick)
        k++;
    return gridLine(k, step);
}

Tick nextGridLine(Tick tick, double step) {
    if (step <= 0)
        return tick + 1;
    int64_t k = int64_t(std::floor(double(tick) / step));
    // A line rounded up past `tick` is still the one at or before it.
    while (gridLine(k, step) <= tick)
        k++;
    return gridLine(k, step);
}

Tick snapMoveDelta(Tick start, double delta, double step) {
    if (step <= 0)
        return Tick(std::llround(delta));
    Tick moved = snapPosition(double(start) + delta, step) - start;
    if ((delta > 0 && moved < 0) || (delta < 0 && moved > 0))
        return 0;
    return moved;
}

TimeGrid::TimeGrid(const SnapSetting& snap, double pxPerTick, Meter meter)
    : setting(snap), pxPerTick(pxPerTick), bars(std::move(meter)) {}

void TimeGrid::stretch(double tick, double& origin, double& end, double& step) const {
    const Meter::Section& s = bars.sectionAt(Tick(std::floor(tick)));
    origin = double(std::max<Tick>(s.start, 0));
    end = s.end == Meter::kNever ? INFINITY : double(s.end);
    step = snapStep(setting, pxPerTick, s.sig);
}

double TimeGrid::stepAt(double tick) const {
    return snapStep(setting, pxPerTick, bars.at(Tick(std::floor(tick))));
}

Tick TimeGrid::snap(double tick) const {
    double origin, end, step;
    stretch(tick, origin, end, step);
    if (step <= 0)
        return Tick(std::llround(tick));
    double line = origin + double(snapPosition(tick - origin, step));
    // The next stretch starts on a line of its own, which may be nearer than this stretch's last.
    if (line > end || std::fabs(end - tick) < std::fabs(line - tick))
        line = end;
    return Tick(line);
}

Tick TimeGrid::lineBefore(double tick) const {
    double origin, end, step;
    stretch(tick, origin, end, step);
    if (step <= 0)
        return Tick(std::floor(tick));
    return Tick(origin) + gridLineBefore(tick - origin, step);
}

Tick TimeGrid::nextLine(Tick tick) const {
    double origin, end, step;
    stretch(double(tick), origin, end, step);
    if (step <= 0)
        return tick + 1;
    double line = origin + double(nextGridLine(tick - Tick(origin), step));
    return Tick(std::min(line, end));
}

Tick TimeGrid::moveDelta(Tick start, double delta) const {
    if (!bars.changes())
        return snapMoveDelta(start, delta, step());
    if (stepAt(double(start) + delta) <= 0)
        return Tick(std::llround(delta));
    Tick moved = snap(double(start) + delta) - start;
    if ((delta > 0 && moved < 0) || (delta < 0 && moved > 0))
        return 0;
    return moved;
}

Tick snapToEvents(double tick, const std::vector<Tick>& targets, double tolerance, double step) {
    Tick best = 0;
    double bestDistance = tolerance;
    bool found = false;
    for (Tick t : targets) {
        double d = std::fabs(double(t) - tick);
        if (d <= bestDistance) {
            bestDistance = d;
            best = t;
            found = true;
        }
    }
    return found ? best : snapPosition(tick, step);
}

namespace {

SnapSetting fixedFrom(SnapSetting s) {
    // Leaving adaptive: start from the 1/16 the user most likely sees.
    if (s.adaptive) {
        s.adaptive = false;
        s.division = GridDivision::Sixteenth;
    }
    s.enabled = true;
    return s;
}

} // namespace

SnapSetting narrower(SnapSetting s) {
    s = fixedFrom(s);
    s.division = GridDivision(std::min(int(s.division) + 1, int(GridDivision::SixtyFourth)));
    return s;
}

SnapSetting wider(SnapSetting s) {
    s = fixedFrom(s);
    s.division = GridDivision(std::max(int(s.division) - 1, int(GridDivision::Bar)));
    return s;
}

SnapSetting toggledTriplet(SnapSetting s) {
    s.feel = s.feel == GridFeel::Triplet ? GridFeel::Straight : GridFeel::Triplet;
    return s;
}

SnapSetting toggledSnap(SnapSetting s) {
    s.enabled = !s.enabled;
    return s;
}

std::string tupletLabel(int n) { return std::to_string(n) + ":" + std::to_string(tupletSpace(n)); }

std::string divisionLabel(GridDivision division, GridFeel feel, int tuplet) {
    static const char* const names[] = {"Bar", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64"};
    std::string s = names[int(division)];
    if (feel == GridFeel::Triplet)
        s += "T";
    else if (feel == GridFeel::Dotted)
        s += ".";
    else if (feel == GridFeel::Tuplet && validTuplet(tuplet))
        s += " " + tupletLabel(tuplet);
    return s;
}

std::string snapLabel(const SnapSetting& s) {
    if (!s.enabled)
        return "Snap off";
    std::string label = "Adaptive";
    if (!s.adaptive)
        label = divisionLabel(s.division, s.feel, s.tuplet);
    else if (s.feel == GridFeel::Triplet)
        label += " T";
    else if (s.feel == GridFeel::Tuplet && validTuplet(s.tuplet))
        label += " " + tupletLabel(s.tuplet);
    return s.events ? label + " + events" : label;
}

} // namespace tessera
