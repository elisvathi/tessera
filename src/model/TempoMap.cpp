#include "TempoMap.hpp"

#include "Song.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace tessera {

namespace {

/// Ticks between the nodes that trace a curved segment: a 1/32 note, fine enough that straight pieces match it.
constexpr double kCurveStep = kPpq / 8.0;

double clampTempo(double bpm) { return std::clamp(bpm, kMinTempo, kMaxTempo); }

} // namespace

const AutomationEnvelope* tempoLane(const Song& song) {
    for (const AutomationEnvelope& l : song.master.automation)
        if (l.drive == LaneDrive::Tempo)
            return &l;
    return nullptr;
}

const AutomationEnvelope* playingTempoLane(const Song& song) {
    const AutomationEnvelope* l = tempoLane(song);
    return l && !l->mute && !l->points.empty() ? l : nullptr;
}

AutomationEnvelope makeTempoLane(AutomationId id) {
    AutomationEnvelope l;
    l.id = id;
    l.name = "Tempo";
    l.drive = LaneDrive::Tempo;
    l.bipolar = true;
    l.rangeMin = -kDefaultTempoSpan;
    l.rangeMax = kDefaultTempoSpan;
    return l;
}

AutomationEnvelope tempoLaneOf(const std::vector<TempoPoint>& points, AutomationId id, bool* cut) {
    AutomationEnvelope lane = makeTempoLane(id);
    if (points.empty())
        return lane;
    double knob = points.front().bpm;
    double span = 0;
    for (const TempoPoint& p : points)
        span = std::max(span, std::fabs(p.bpm - knob));
    if (span < 1e-6)
        return lane;
    float range = kTempoSpans[std::size(kTempoSpans) - 1];
    for (float r : kTempoSpans)
        if (double(r) >= span - 1e-6) {
            range = r;
            break;
        }
    if (cut)
        *cut = span > double(range) + 1e-6;
    lane.rangeMin = -range;
    lane.rangeMax = range;
    for (const TempoPoint& p : points) {
        AutoPoint a;
        a.t = p.t;
        a.value = std::clamp(tempoValue(lane, p.bpm - knob), 0.f, 1.f);
        a.curve = p.hold ? CurveType::Hold : CurveType::Linear;
        lane.points.push_back(a);
    }
    return lane;
}

double rampSeconds(double a, double b, double bpmA, double bpmB) {
    if (b == a)
        return 0;
    if (std::fabs(bpmB - bpmA) < 1e-9)
        return (b - a) * 60.0 / (double(kPpq) * bpmA);
    double slope = (bpmB - bpmA) / (b - a);
    return 60.0 / (double(kPpq) * slope) * std::log(bpmB / bpmA);
}

TempoMap::TempoMap(double bpm) { nodes.push_back({0, clampTempo(bpm), 0}); }

TempoMap::TempoMap(double knob, const AutomationEnvelope* lane) {
    if (!lane || lane->mute || lane->points.empty()) {
        nodes.push_back({0, clampTempo(knob), 0});
        return;
    }
    auto bpmOf = [&](float value) { return clampTempo(knob + tempoShift(*lane, value)); };
    const std::vector<AutoPoint>& p = lane->points;
    add(double(p.front().t), bpmOf(p.front().value));
    for (size_t i = 0; i + 1 < p.size(); i++) {
        const AutoPoint& a = p[i];
        const AutoPoint& b = p[i + 1];
        double t0 = double(a.t), t1 = double(b.t);
        if (a.curve == CurveType::Hold || a.value == b.value) {
            add(t1, bpmOf(a.value));
        } else if (a.curve != CurveType::Linear || a.tension != 0) {
            int pieces = std::max(1, int(std::ceil((t1 - t0) / kCurveStep)));
            for (int k = 1; k < pieces; k++) {
                double x = double(k) / pieces;
                double v = double(a.value) + (double(b.value) - double(a.value)) * curveShape(a.curve, a.tension, x);
                add(t0 + (t1 - t0) * x, bpmOf(float(v)));
            }
        }
        add(t1, bpmOf(b.value));
    }

    // Drop nodes in the middle of a straight line, so a flat lane is one node and steady() holds.
    std::vector<Node> kept;
    for (size_t i = 0; i < nodes.size(); i++) {
        if (!kept.empty() && i + 1 < nodes.size()) {
            const Node& prev = kept.back();
            const Node& next = nodes[i + 1];
            double span = next.tick - prev.tick;
            if (span > 0 && nodes[i].tick > prev.tick && nodes[i].tick < next.tick) {
                double line = prev.bpm + (next.bpm - prev.bpm) * (nodes[i].tick - prev.tick) / span;
                if (std::fabs(line - nodes[i].bpm) < 1e-9)
                    continue;
            }
            if (nodes[i].bpm == prev.bpm && next.bpm == prev.bpm)
                continue;
        }
        kept.push_back(nodes[i]);
    }
    nodes = std::move(kept);
    while (nodes.size() > 1 && nodes.back().bpm == nodes[nodes.size() - 2].bpm)
        nodes.pop_back();
    while (nodes.size() > 1 && nodes[0].bpm == nodes[1].bpm)
        nodes.erase(nodes.begin());

    // Seconds from tick 0: the first node's tempo holds before it.
    Node& first = nodes.front();
    first.seconds = rampSeconds(0, first.tick, first.bpm, first.bpm);
    for (size_t i = 1; i < nodes.size(); i++)
        nodes[i].seconds =
            nodes[i - 1].seconds + rampSeconds(nodes[i - 1].tick, nodes[i].tick, nodes[i - 1].bpm, nodes[i].bpm);
}

void TempoMap::add(double tick, double bpm) {
    // A third node at one tick would be a step inside a step: only the first and last matter.
    if (nodes.size() >= 2 && nodes.back().tick == tick && nodes[nodes.size() - 2].tick == tick) {
        nodes.back().bpm = bpm;
        return;
    }
    if (!nodes.empty() && nodes.back().tick == tick && nodes.back().bpm == bpm)
        return;
    nodes.push_back({tick, bpm, 0});
}

double TempoMap::bpmAt(double tick) const {
    if (tick < nodes.front().tick)
        return nodes.front().bpm;
    if (tick >= nodes.back().tick)
        return nodes.back().bpm;
    auto it = std::upper_bound(nodes.begin(), nodes.end(), tick, [](double t, const Node& n) { return t < n.tick; });
    const Node& b = *it;
    const Node& a = *(it - 1);
    if (b.tick <= a.tick)
        return b.bpm;
    return a.bpm + (b.bpm - a.bpm) * (tick - a.tick) / (b.tick - a.tick);
}

double TempoMap::secondsAt(double tick) const {
    const Node& first = nodes.front();
    if (tick <= first.tick)
        return first.seconds - rampSeconds(tick, first.tick, first.bpm, first.bpm);
    const Node& last = nodes.back();
    if (tick >= last.tick)
        return last.seconds + rampSeconds(last.tick, tick, last.bpm, last.bpm);
    auto it = std::upper_bound(nodes.begin(), nodes.end(), tick, [](double t, const Node& n) { return t < n.tick; });
    const Node& a = *(it - 1);
    return a.seconds + rampSeconds(a.tick, tick, a.bpm, bpmAt(tick));
}

double TempoMap::tickAt(double seconds) const {
    auto ticksIn = [](const Node& a, double s, double slope) {
        // Inverts rampSeconds: a straight tempo line from `a` with `slope` BPM per tick.
        if (std::fabs(slope) < 1e-12)
            return a.tick + s * double(kPpq) * a.bpm / 60.0;
        double bpm = a.bpm * std::exp(s * double(kPpq) * slope / 60.0);
        return a.tick + (bpm - a.bpm) / slope;
    };
    const Node& first = nodes.front();
    if (seconds <= first.seconds)
        return ticksIn(first, seconds - first.seconds, 0);
    const Node& last = nodes.back();
    if (seconds >= last.seconds)
        return ticksIn(last, seconds - last.seconds, 0);
    auto it = std::upper_bound(nodes.begin(), nodes.end(), seconds,
                               [](double s, const Node& n) { return s < n.seconds; });
    const Node& b = *it;
    const Node& a = *(it - 1);
    double slope = b.tick > a.tick ? (b.bpm - a.bpm) / (b.tick - a.tick) : 0;
    return std::min(b.tick, ticksIn(a, seconds - a.seconds, slope));
}

std::vector<TempoMap::Step> TempoMap::steps(Tick from, Tick to, Tick piece) const {
    std::vector<Step> out;
    auto push = [&](Tick at, double bpm) {
        if (!out.empty() && std::fabs(out.back().bpm - bpm) < 1e-9)
            return;
        if (!out.empty() && out.back().at == at)
            out.back().bpm = bpm;
        else
            out.push_back({at, bpm});
    };
    Tick t = from;
    while (t < to) {
        // The next place the shape bends, after t.
        Tick bend = to;
        for (const Node& n : nodes)
            if (n.tick > double(t)) {
                bend = std::min(bend, Tick(std::ceil(n.tick)));
                break;
            }
        bool ramp = std::fabs(bpmAt(double(t)) - bpmAt(double(bend) - 1e-6)) > 1e-9;
        Tick next = ramp ? std::min(bend, t + std::max<Tick>(1, piece)) : bend;
        double seconds = secondsAt(double(next)) - secondsAt(double(t));
        push(t, seconds > 0 ? 60.0 * double(next - t) / (double(kPpq) * seconds) : bpmAt(double(t)));
        t = next;
    }
    if (out.empty())
        out.push_back({from, bpmAt(double(from))});
    return out;
}

bool TempoMap::steadyOver(double a, double b) const {
    double bpm = bpmAt(a);
    if (std::fabs(bpmAt(b) - bpm) > 1e-9)
        return false;
    for (const Node& n : nodes)
        if (n.tick >= a && n.tick <= b && std::fabs(n.bpm - bpm) > 1e-9)
            return false;
    return true;
}

} // namespace tessera
