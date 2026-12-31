#include "Ties.hpp"

#include "Automation.hpp"
#include "AutomationEdits.hpp"
#include "ExpressionEdits.hpp"
#include "NoteCurveEdits.hpp"
#include "NoteCurves.hpp"
#include "NoteOperators.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>
#include <unordered_map>

namespace tessera::ties {

namespace {

/// Whether `a` may be continued by `b`: same channel, starts earlier, ends no sooner than `reach` before `b`
/// starts and before `b` ends.
bool canContinue(const Note& a, const Note& b, Tick reach) {
    return !a.muted && a.channel == b.channel && a.start < b.start && a.end() >= b.start - reach && a.end() < b.end();
}

/// Whether `a` suits tied note `b` better than `other` does: nearer to the pitch its tie asks for.
bool nearer(const Note& a, const Note& other, const Note& b) {
    int want = b.pitch + b.tieStep;
    return std::abs(a.pitch - want) < std::abs(other.pitch - want);
}

/// Adds `offset(t)` (semitones, at tick t) to a pitch curve across a note of [start, start + length) over
/// [from, to], holding `offset(from)` before and `offset(to)` after. Points inside are sampled so a bent glide stays
/// bent.
template <typename Offset>
void addToCurve(std::vector<ExprPoint>& curve, double start, double length, double from, double to, bool bent,
                Offset offset) {
    double len = std::max(1.0, length);
    auto posOf = [&](double t) { return std::clamp((t - start) / len, 0.0, 1.0); };
    auto tickOf = [&](double pos) { return start + pos * len; };
    double p0 = posOf(from), p1 = posOf(to);
    std::vector<double> at;
    for (const ExprPoint& p : curve)
        at.push_back(p.pos);
    int steps = bent ? 8 : 1;
    for (int k = 0; k <= steps; k++)
        at.push_back(p0 + (p1 - p0) * k / steps);
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end(), [](double a, double b) { return std::abs(a - b) < 1e-6; }), at.end());
    std::vector<ExprPoint> out;
    for (double pos : at) {
        double t = std::clamp(tickOf(pos), from, to);
        float own = expressionAt(curve, float(pos), 0);
        float tension = 0;
        for (const ExprPoint& p : curve)
            if (std::abs(p.pos - pos) < 1e-6 && (pos < p0 || pos > p1))
                tension = p.tension; // a point outside the glide keeps its bend
        out.push_back({float(pos), std::clamp(own + float(offset(t)), -48.f, 48.f), tension});
    }
    curve = std::move(out);
}

/// The pitch of `n` at clip tick `t` from its own curve, in semitones.
double curvePitch(const Note& n, double t) {
    float pos = std::clamp(float((t - double(n.start)) / double(std::max<Tick>(1, n.length))), 0.f, 1.f);
    return double(n.pitch) + double(expressionAt(n.pitchExpr, pos, 0));
}

/// When the pitch curves of `a` and `b` meet at the joint and run there like a glide (as "untie, keep the glide"
/// leaves them), turns that bend back into the glide of the tie `b` and drops it from the curves. Any other curve is
/// left as drawn.
void takeBackGlide(Note& a, Note& b) {
    if (b.glideBefore > 0 || b.glideAfter > 0 || a.pitch == b.pitch || a.pitchExpr.empty() || b.pitchExpr.empty())
        return;
    float atJoint = float(a.pitch) + expressionAt(a.pitchExpr, 1.f, 0);
    if (std::abs(atJoint - (float(b.pitch) + expressionAt(b.pitchExpr, 0.f, 0))) > 1e-3f)
        return;
    auto flat = [](const ExprPoint& p) { return std::abs(p.value) < 1e-4f; };
    float fromPos = 0, toPos = 1;
    for (const ExprPoint& p : a.pitchExpr)
        if (flat(p) && p.pos < 1.f)
            fromPos = p.pos;
    for (auto it = b.pitchExpr.rbegin(); it != b.pitchExpr.rend(); ++it)
        if (flat(*it) && it->pos > 0.f)
            toPos = it->pos;
    Tick from = a.start + Tick(std::llround(fromPos * double(a.length)));
    Tick to = b.start + Tick(std::llround(toPos * double(b.length)));
    Glide g{from, b.start, to, a.pitch, b.pitch, 0};
    // Solve the shape from where the line crosses the joint: shaped() grows with the shape at any inner x.
    double x = double(b.start - from) / double(std::max<Tick>(1, to - from));
    double y = (double(atJoint) - a.pitch) / double(b.pitch - a.pitch);
    if (x > 0 && x < 1) {
        float lo = -1, hi = 1;
        bool rising = shaped(1, x) > shaped(-1, x);
        for (int k = 0; k < 30; k++) {
            float mid = (lo + hi) / 2;
            ((shaped(mid, x) < y) == rising ? lo : hi) = mid;
        }
        g.shape = (lo + hi) / 2;
    }
    // Only a line that really is a glide: a curve someone drew stays theirs.
    double nearby = std::max(0.1, 0.03 * std::abs(b.pitch - a.pitch));
    constexpr int kChecks = 16;
    for (int k = 0; k <= kChecks; k++) {
        double t = double(from) + double(to - from) * k / kChecks;
        if (std::abs(curvePitch(t < double(b.start) ? a : b, t) - pitchAt(g, t)) > nearby)
            return;
    }
    a.pitchExpr.erase(std::remove_if(a.pitchExpr.begin(), a.pitchExpr.end(),
                                     [&](const ExprPoint& p) { return p.pos > fromPos + 1e-6f; }),
                      a.pitchExpr.end());
    b.pitchExpr.erase(std::remove_if(b.pitchExpr.begin(), b.pitchExpr.end(),
                                     [&](const ExprPoint& p) { return p.pos < toPos - 1e-6f; }),
                      b.pitchExpr.end());
    for (Note* n : {&a, &b})
        if (std::all_of(n->pitchExpr.begin(), n->pitchExpr.end(), flat))
            n->pitchExpr.clear();
    b.glideBefore = b.start - from;
    b.glideAfter = to - b.start;
    b.glideShape = g.shape;
}

/// Drops the glide of tied note `b`; the tie stays.
void clearGlide(Note& b) {
    b.glideBefore = b.glideAfter = 0;
    b.glideShape = 0;
}

/// Writes the pitch `pitchAtTick` (semitones, by clip tick) over [from, to] of the note's curve, as few points as
/// follow it within a cent or two.
template <typename Pitch>
void writeLine(Note& n, Tick from, Tick to, float tolerance, Pitch pitchAtTick) {
    from = std::max(from, n.start);
    to = std::min(to, n.end());
    if (to <= from)
        return;
    constexpr int kSamples = 64;
    curveEdits::Points line;
    for (int k = 0; k <= kSamples; k++) {
        Tick t = from + Tick(std::llround(double(to - from) * k / kSamples));
        if (!line.empty() && line.back().t == t)
            continue;
        AutoPoint p;
        p.t = t;
        p.value =
            noteCurves::toUnit(expr::Curve::Pitch, std::clamp(float(pitchAtTick(double(t)) - n.pitch), -48.f, 48.f));
        line.push_back(p);
    }
    line = autoEdits::fitCurves(line, noteCurves::toUnit(expr::Curve::Pitch, tolerance) -
                                          noteCurves::toUnit(expr::Curve::Pitch, 0));
    float rest = noteCurves::restOf(expr::Curve::Pitch, 0);
    n = noteCurves::strokeNotes({n}, {}, expr::Curve::Pitch, rest, line).front();
}

/// How far a written glide may stray from the tie's own, in semitones.
float lineTolerance(const Glide& g) { return std::max(0.01f, 0.004f * std::abs(float(g.p1 - g.p0))); }

/// Writes the glide of tie `b` into the curves of the two notes, on top of what they already do.
void glideIntoCurves(Note& a, Note& b) {
    Glide g = glideOf(a, b);
    clearGlide(b);
    if (!g.moves())
        return;
    Note first = a, second = b;
    float tolerance = lineTolerance(g);
    writeLine(a, g.from, g.joint, tolerance, [&](double t) { return curvePitch(first, t) + pitchAt(g, t) - g.p0; });
    writeLine(b, g.joint, g.to, tolerance, [&](double t) { return curvePitch(second, t) + pitchAt(g, t) - g.p1; });
}

/// Draws the glide just given to tie `b` as the line of the two curves: from where the first is when it starts to
/// where the second is when it ends. A glide the curves already had there goes first, so it can also get shorter.
void redrawGlide(Note& a, Note& b) {
    Tick before = b.glideBefore, after = b.glideAfter;
    float shape = b.glideShape;
    clearGlide(b);
    takeBackGlide(a, b);
    b.glideBefore = before;
    b.glideAfter = after;
    b.glideShape = shape;
    Glide g = glideOf(a, b);
    clearGlide(b);
    if (g.to <= g.from)
        return;
    double p0 = curvePitch(a, double(g.from)), p1 = curvePitch(b, double(g.to));
    auto line = [&](double t) { return p0 + (p1 - p0) * shaped(shape, (t - double(g.from)) / double(g.to - g.from)); };
    float tolerance = std::max(0.01f, 0.004f * float(std::abs(p1 - p0)));
    writeLine(a, g.from, g.joint, tolerance, line);
    writeLine(b, g.joint, g.to, tolerance, line);
}

/// The part of a pitch curve that bends toward one end of its note: from its point `anchor` to its point `end`, the
/// curve's last or first one.
struct Bend {
    size_t anchor = 0, end = 0;
    bool found = false;
};

/// The bend toward the end (`atEnd`) or the start of a note's curve: the points that keep rising, or keep falling, up
/// to it. Of a curve that is level there, its last segment. None when the curve has no point on the note's edge.
Bend bendAt(const std::vector<ExprPoint>& points, bool atEnd) {
    Bend out;
    if (points.size() < 2 || std::abs((atEnd ? points.back().pos : points.front().pos) - (atEnd ? 1.f : 0.f)) > 1e-4f)
        return out;
    int step = atEnd ? -1 : 1;
    int at = atEnd ? int(points.size()) - 1 : 0;
    out.end = size_t(at);
    auto rise = [&](int i) { return points[size_t(i)].value - points[size_t(i + step)].value; };
    float first = rise(at);
    at += step;
    while (at + step >= 0 && at + step < int(points.size()) && rise(at) * first > 1e-6f)
        at += step;
    out.anchor = size_t(at);
    out.found = true;
    return out;
}

/// Moves the end of bend `b` to `value`, its anchor staying: the points between keep their place in the bend.
void stretchBend(std::vector<ExprPoint>& points, const Bend& b, float value) {
    float from = points[b.anchor].value, height = points[b.end].value - from;
    float start = points[b.anchor].pos, span = points[b.end].pos - start;
    for (size_t i = std::min(b.anchor, b.end); i <= std::max(b.anchor, b.end); i++) {
        if (i == b.anchor)
            continue;
        float x = std::abs(height) > 1e-4f ? (points[i].value - from) / height
                  : span != 0              ? (points[i].pos - start) / span
                                           : 1.f;
        points[i].value = std::clamp(from + (value - from) * x, -48.f, 48.f);
    }
}

/// The pitch at the joint of tied notes `a` and `b` from each side, in semitones.
std::pair<float, float> jointPitches(const Note& a, const Note& b) {
    return {float(a.pitch) + expressionAt(a.pitchExpr, 1.f, 0), float(b.pitch) + expressionAt(b.pitchExpr, 0.f, 0)};
}

/// Makes the curves of tied notes `a` and `b` meet at the joint again, as they did on `wasA` and `wasB`: as far between
/// the two bends' far ends as it was then.
void rejoin(const Note& wasA, const Note& wasB, Note& a, Note& b) {
    Bend out = bendAt(a.pitchExpr, true), in = bendAt(b.pitchExpr, false);
    if (!out.found && !in.found)
        return;
    auto [endA, startB] = jointPitches(a, b);
    // The far ends, before and now. A side without a bend is level: its far end is the joint itself.
    auto farEnd = [](const Note& n, const Bend& bend, float joint) {
        return bend.found ? float(n.pitch) + n.pitchExpr[bend.anchor].value : joint;
    };
    float joint = jointPitches(wasA, wasB).first;
    float was0 = farEnd(wasA, out, joint), was1 = farEnd(wasB, in, joint);
    float now0 = farEnd(a, out, endA), now1 = farEnd(b, in, startB);
    float share;
    if (!out.found || !in.found) {
        share = out.found ? 1.f : 0.f;
    } else if (std::abs(was1 - was0) > 1e-3f) {
        share = std::clamp((joint - was0) / (was1 - was0), 0.f, 1.f);
    } else { // the notes were on one pitch: the bend starts as a straight line
        double before = double(a.pitchExpr[out.end].pos - a.pitchExpr[out.anchor].pos) * double(a.length);
        double after = double(b.pitchExpr[in.anchor].pos - b.pitchExpr[in.end].pos) * double(b.length);
        share = before + after > 0 ? float(before / (before + after)) : 0.5f;
    }
    float meet = now0 + (now1 - now0) * share;
    if (out.found)
        stretchBend(a.pitchExpr, out, meet - float(a.pitch));
    if (in.found)
        stretchBend(b.pitchExpr, in, meet - float(b.pitch));
}

/// Whether two versions of a note put its pitch line in the same place.
bool sameLine(const Note& x, const Note& y) {
    return x.start == y.start && x.length == y.length && x.pitch == y.pitch && x.tied == y.tied &&
           x.glideBefore == y.glideBefore && x.glideAfter == y.glideAfter && x.pitchExpr == y.pitchExpr;
}

/// Whether any tie among the notes has a glide: most clips have none, and have nothing to do here.
bool anyGlide(const NoteList& notes) {
    return std::any_of(notes.begin(), notes.end(),
                       [](const Note& n) { return n.tied && (n.glideBefore > 0 || n.glideAfter > 0); });
}

} // namespace

void addGlide(std::vector<ExprPoint>& first, double firstStart, double firstLength, std::vector<ExprPoint>& second,
              double secondStart, double secondLength, const Glide& g) {
    if (!g.moves())
        return;
    bool bent = g.shape != 0;
    addToCurve(first, firstStart, firstLength, double(g.from), double(g.joint), bent,
               [&](double t) { return pitchAt(g, t) - g.p0; });
    addToCurve(second, secondStart, secondLength, double(g.joint), double(g.to), bent,
               [&](double t) { return pitchAt(g, t) - g.p1; });
}

std::vector<int> partners(const NoteList& notes, Tick loopStart, Tick loopEnd) {
    std::vector<int> out(notes.size(), -1);
    std::vector<char> taken(notes.size(), 0);
    for (size_t i = 0; i < notes.size(); i++) {
        const Note& b = notes[i];
        if (!b.tied || b.muted)
            continue;
        int best = -1;
        for (size_t j = 0; j < notes.size(); j++) {
            if (j == i || taken[j] || !canContinue(notes[j], b, 0))
                continue;
            if (best < 0 || nearer(notes[j], notes[size_t(best)], b))
                best = int(j);
        }
        if (best < 0 && loopEnd > loopStart && b.start == loopStart)
            for (size_t j = 0; j < notes.size(); j++) {
                const Note& a = notes[j];
                if (j == i || taken[j] || a.muted || a.channel != b.channel || a.start < loopStart ||
                    a.start >= loopEnd || a.end() < loopEnd)
                    continue;
                if (best < 0 || nearer(a, notes[size_t(best)], b))
                    best = int(j);
            }
        if (best >= 0) {
            out[i] = best;
            taken[size_t(best)] = 1;
        }
    }
    return out;
}

std::vector<char> continued(const std::vector<int>& partners) {
    std::vector<char> out(partners.size(), 0);
    for (int p : partners)
        if (p >= 0)
            out[size_t(p)] = 1;
    return out;
}

Glide glideOf(const Note& a, const Note& b) {
    Glide g;
    g.joint = b.start;
    g.from = std::max(a.start, b.start - std::max<Tick>(0, b.glideBefore));
    g.to = std::min(b.end(), b.start + std::max<Tick>(0, b.glideAfter));
    g.p0 = a.pitch;
    g.p1 = b.pitch;
    g.shape = b.glideShape;
    return g;
}

double shaped(float shape, double x) { return curveShape(CurveType::Linear, shape, x); }

double pitchAt(const Glide& g, double t) {
    if (t <= double(g.from))
        return g.p0;
    if (t >= double(g.to))
        return g.p1;
    double x = (t - double(g.from)) / double(g.to - g.from);
    return g.p0 + (g.p1 - g.p0) * shaped(g.shape, x);
}

NoteList keepPartners(const NoteList& was, NoteList now) {
    if (std::none_of(was.begin(), was.end(), [](const Note& n) { return n.tied; }))
        return now;
    std::vector<int> before = partners(was), after = partners(now);
    std::unordered_map<NoteId, size_t> at;
    for (size_t i = 0; i < now.size(); i++)
        at[now[i].id] = i;
    std::vector<std::pair<size_t, size_t>> kept; // tied note, the note it continues
    bool moved = false;
    for (size_t i = 0; i < was.size(); i++) {
        if (before[i] < 0)
            continue;
        auto b = at.find(was[i].id), a = at.find(was[size_t(before[i])].id);
        if (a == at.end() || b == at.end())
            continue;
        const Note& tied = now[b->second];
        if (!tied.tied || tied.tieStep != was[i].tieStep || !canContinue(now[a->second], tied, 0))
            continue;
        kept.push_back({b->second, a->second});
        moved = moved || after[b->second] != int(a->second);
    }
    // All of them, not only those that moved: a tie before another in the list could still take its note.
    if (moved)
        for (auto [b, a] : kept)
            now[b].tieStep = int8_t(now[a].pitch - now[b].pitch);
    return now;
}

NoteList keepLines(const NoteList& was, NoteList now) {
    now = keepPartners(was, std::move(now));
    if (std::none_of(now.begin(), now.end(), [](const Note& n) { return n.tied && !n.pitchExpr.empty(); }) &&
        std::none_of(was.begin(), was.end(), [](const Note& n) { return n.tied; }))
        return now;
    // An edit made on the pitch curve starts from the glides drawn as curves.
    NoteList drawn = glidesAsCurves(was);
    std::vector<int> before = partners(was), after = partners(now);
    std::unordered_map<NoteId, size_t> at;
    for (size_t i = 0; i < was.size(); i++)
        at[was[i].id] = i;
    NoteList out = now;
    for (size_t i = 0; i < now.size(); i++) {
        if (after[i] < 0)
            continue;
        const Note &a = now[size_t(after[i])], &b = now[i];
        auto wasB = at.find(b.id), wasA = at.find(a.id);
        if (wasB == at.end() || wasA == at.end() || before[wasB->second] != int(wasA->second) || glideOf(a, b).moves())
            continue;
        for (const NoteList* list : {&was, static_cast<const NoteList*>(&drawn)}) {
            const Note &oldA = (*list)[wasA->second], &oldB = (*list)[wasB->second];
            if (a.pitchExpr != oldA.pitchExpr || b.pitchExpr != oldB.pitchExpr || glideOf(oldA, oldB).moves() ||
                a.pitch - b.pitch == oldA.pitch - oldB.pitch)
                continue; // the curve itself was edited, or the two moved together
            auto [end, start] = jointPitches(oldA, oldB);
            if (std::abs(end - start) > 0.02f)
                continue; // they never met: a jump someone drew
            rejoin(oldA, oldB, out[size_t(after[i])], out[i]);
            break;
        }
    }
    return out;
}

NoteList tie(const NoteList& notes, const IdSet& ids, IdSet* tiedIds) {
    NoteList out = notes;
    std::sort(out.begin(), out.end(), noteOrder);
    size_t chosen = 0;
    for (const Note& n : out)
        chosen += ids.count(n.id);
    // Notes already continued by a tie that stays are not free. A tie inside the selection stays too.
    std::vector<int> before = partners(out);
    std::vector<char> taken(out.size(), 0);
    for (size_t i = 0; i < out.size(); i++) {
        if (before[i] >= 0 && ids.count(out[i].id) && chosen > 1 && !ids.count(out[size_t(before[i])].id))
            before[i] = -1; // tied to a note that is not selected: it goes to one that is
        if (before[i] >= 0)
            taken[size_t(before[i])] = 1;
    }
    std::set<Tick> joints;
    for (size_t i = 0; i < out.size(); i++) {
        Note& b = out[i];
        if (!ids.count(b.id) || b.muted)
            continue;
        int best = before[i];
        for (size_t j = 0; before[i] < 0 && j < out.size(); j++) {
            const Note& a = out[j];
            if (j == i || taken[j] || !canContinue(a, b, kTieReach) || (chosen > 1 && !ids.count(a.id)))
                continue;
            if (best < 0 || nearer(a, out[size_t(best)], b))
                best = int(j);
        }
        if (best < 0)
            continue;
        Note& a = out[size_t(best)];
        Tick oldStart = a.start, oldLength = a.length;
        a.length = b.start - a.start;
        if (a.length != oldLength)
            expr::keepInTime(a, oldStart, oldLength);
        b.tied = true;
        b.tieStep = int8_t(a.pitch - b.pitch);
        takeBackGlide(a, b);
        taken[size_t(best)] = 1;
        joints.insert(b.start);
        if (tiedIds)
            tiedIds->insert(b.id);
    }
    // The other ties of the same chord hold on to their notes, or one of them could take the note just tied.
    for (size_t i = 0; i < out.size(); i++)
        if (before[i] >= 0 && !ids.count(out[i].id) && joints.count(out[i].start))
            out[i].tieStep = int8_t(out[size_t(before[i])].pitch - out[i].pitch);
    return out;
}

NoteList untie(const NoteList& notes, const IdSet& ids, bool keepGlide) {
    NoteList out = notes;
    std::sort(out.begin(), out.end(), noteOrder);
    std::vector<int> p = partners(out);
    for (size_t i = 0; i < out.size(); i++) {
        Note& b = out[i];
        if (!b.tied || !ids.count(b.id))
            continue;
        if (keepGlide && p[i] >= 0) {
            glideIntoCurves(out[size_t(p[i])], b);
        }
        b.tied = false;
        b.tieStep = 0;
        b.glideBefore = b.glideAfter = 0;
        b.glideShape = 0;
    }
    return out;
}

NoteList glidesAsCurves(const NoteList& notes) {
    if (!anyGlide(notes))
        return notes;
    NoteList out = notes;
    std::vector<int> p = partners(notes);
    for (size_t i = 0; i < out.size(); i++)
        if (p[i] >= 0 && glideOf(notes[size_t(p[i])], notes[i]).moves())
            glideIntoCurves(out[size_t(p[i])], out[i]);
    return out;
}

NoteList oneLine(const NoteList& was, const NoteList& edited) {
    NoteList now = keepLines(was, edited);
    bool had = anyGlide(was);
    if (!had && !anyGlide(now))
        return now;
    NoteList out = now;
    std::unordered_map<NoteId, size_t> at, atWas;
    for (size_t i = 0; i < out.size(); i++)
        at[out[i].id] = i;
    for (size_t i = 0; i < was.size(); i++)
        atWas[was[i].id] = i;
    if (had) {
        NoteList drawn = glidesAsCurves(was);
        // Notes tied one after another share their curves, so a line goes back to its ties as a whole or not at all.
        std::vector<int> p = partners(was);
        std::vector<size_t> line(was.size());
        std::vector<char> glides(was.size(), 0), touched(was.size(), 0);
        for (size_t i = 0; i < was.size(); i++)
            line[i] = i;
        auto root = [&](size_t i) {
            while (line[i] != i)
                i = line[i] = line[line[i]];
            return i;
        };
        for (size_t i = 0; i < was.size(); i++)
            if (p[i] >= 0)
                line[root(i)] = root(size_t(p[i]));
        for (size_t i = 0; i < was.size(); i++) {
            size_t r = root(i);
            glides[r] |= p[i] >= 0 && glideOf(was[size_t(p[i])], was[i]).moves();
            auto it = at.find(was[i].id);
            touched[r] |= it != at.end() && !sameLine(out[it->second], drawn[i]);
        }
        for (size_t i = 0; i < was.size(); i++) {
            auto it = at.find(was[i].id);
            if (it == at.end() || !glides[root(i)] || touched[root(i)])
                continue;
            Note& n = out[it->second];
            n.pitchExpr = was[i].pitchExpr;
            n.glideBefore = was[i].glideBefore;
            n.glideAfter = was[i].glideAfter;
            n.glideShape = was[i].glideShape;
        }
    }
    std::vector<int> p = partners(out);
    // A curve anywhere on a line of tied notes takes in the glides next to it, and theirs, until none is left.
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < out.size(); i++) {
            if (p[i] < 0)
                continue;
            Note &a = out[size_t(p[i])], &b = out[i];
            if (!glideOf(a, b).moves() || (a.pitchExpr.empty() && b.pitchExpr.empty()))
                continue;
            auto it = atWas.find(b.id);
            const Note* old = it == atWas.end() ? nullptr : &was[it->second];
            bool made = !old || !old->tied || old->glideBefore != b.glideBefore || old->glideAfter != b.glideAfter ||
                        old->glideShape != b.glideShape;
            made ? redrawGlide(a, b) : glideIntoCurves(a, b);
            again = true;
        }
    }
    return out;
}

NoteList tieHandovers(const NoteList& notes) {
    NoteList out = notes;
    for (int ch = 1; ch <= kMaxNoteChannel; ch++) {
        std::vector<size_t> line;
        for (size_t i = 0; i < out.size(); i++)
            if (out[i].channel == ch && !out[i].muted)
                line.push_back(i);
        // One line: each note overlaps at most the next, briefly, and ends before it.
        bool oneLine = line.size() > 1, handover = false;
        for (size_t k = 0; oneLine && k + 1 < line.size(); k++) {
            const Note& a = out[line[k]];
            const Note& b = out[line[k + 1]];
            if (k + 2 < line.size() && out[line[k + 2]].start < a.end())
                oneLine = false; // three at once: a chord
            if (b.start >= a.end())
                continue;
            Tick overlap = a.end() - b.start;
            if (b.start <= a.start || a.end() >= b.end() || overlap > kPpq / 2 || overlap * 2 > a.length)
                oneLine = false;
            handover = true;
        }
        if (!oneLine || !handover)
            continue;
        for (size_t k = 0; k + 1 < line.size(); k++) {
            Note& a = out[line[k]];
            Note& b = out[line[k + 1]];
            if (b.start >= a.end())
                continue;
            Tick oldStart = a.start, oldLength = a.length;
            a.length = b.start - a.start;
            expr::keepInTime(a, oldStart, oldLength);
            b.tied = true;
        }
    }
    return out;
}

namespace {

/// For each tied note, the note it continues.
std::unordered_map<NoteId, NoteId> partnerIds(const NoteList& notes) {
    std::unordered_map<NoteId, NoteId> out;
    std::vector<int> p = partners(notes);
    for (size_t i = 0; i < notes.size(); i++)
        if (p[i] >= 0)
            out[notes[i].id] = notes[size_t(p[i])].id;
    return out;
}

} // namespace

bool allTied(const NoteList& notes, const IdSet& ids) {
    bool any = false;
    for (const Note& n : notes)
        any = any || (n.tied && ids.count(n.id));
    if (!any)
        return false;
    IdSet tied;
    NoteList after = tie(notes, ids, &tied);
    std::unordered_map<NoteId, NoteId> now = partnerIds(notes), then = partnerIds(after);
    return std::all_of(tied.begin(), tied.end(), [&](NoteId id) { return now.count(id) && now[id] == then[id]; });
}

} // namespace tessera::ties
