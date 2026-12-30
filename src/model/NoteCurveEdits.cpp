#include "NoteCurveEdits.hpp"

#include "NoteOperators.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::noteCurves {

namespace {

constexpr float kSame = 1e-5f;

/// The note's curve with one slice changed by `edit`; the note unchanged when the edit changes nothing.
void editNote(Note& note, expr::Curve curve, float rest, Part part, const Edit& edit) {
    Part s = slice(note, part);
    if (s.empty())
        return;
    Points before = toCurve(note, curve);
    Points after = edit(before, s);
    if (after == before)
        return;
    fromCurve(note, curve, after, rest);
}

} // namespace

float toUnit(expr::Curve curve, float value) {
    const expr::Info& i = expr::info(curve);
    return i.max > i.min ? (value - i.min) / (i.max - i.min) : 0.f;
}

float fromUnit(expr::Curve curve, float unit) {
    const expr::Info& i = expr::info(curve);
    return i.min + unit * (i.max - i.min);
}

float detailOf(expr::Curve curve) { return curve == expr::Curve::Pitch ? 1 / 24.f : 1; }

float restOf(expr::Curve curve, float restValue) { return std::clamp(toUnit(curve, restValue), 0.f, 1.f); }

Points toCurve(const Note& note, expr::Curve curve) {
    Points out;
    double length = double(std::max<Tick>(1, note.length));
    for (const ExprPoint& p : expr::points(note, curve)) {
        AutoPoint a;
        a.t = note.start + Tick(std::llround(double(p.pos) * length));
        a.value = std::clamp(toUnit(curve, p.value), 0.f, 1.f);
        a.curve = p.curve;
        a.tension = p.tension;
        out.push_back(a);
    }
    return out;
}

void fromCurve(Note& note, expr::Curve curve, const Points& points, float rest) {
    std::vector<ExprPoint>& out = expr::points(note, curve);
    out.clear();
    double length = double(std::max<Tick>(1, note.length));
    bool resting = true;
    for (const AutoPoint& a : points) {
        if (a.t < note.start || a.t > note.end())
            continue;
        ExprPoint p;
        p.pos = float(std::clamp(double(a.t - note.start) / length, 0.0, 1.0));
        p.value = fromUnit(curve, std::clamp(a.value, 0.f, 1.f));
        p.tension = a.tension;
        p.curve = a.curve;
        out.push_back(p);
        resting &= std::fabs(a.value - rest) < kSame;
    }
    // An edit's edge copy at the note's start or end is outside the note's own time: keep the point inside, so the
    // note starts and ends on the edited value.
    while (out.size() > 1 && out[0].pos == 0 && out[1].pos == 0)
        out.erase(out.begin());
    while (out.size() > 1 && out[out.size() - 1].pos == 1 && out[out.size() - 2].pos == 1)
        out.pop_back();
    if (resting)
        out.clear();
}

bool reaches(const IdSet& picked, NoteId note) { return picked.empty() || picked.count(note) > 0; }

bool anyUnder(const NoteList& notes, const IdSet& picked, const Part& part) {
    return std::any_of(notes.begin(), notes.end(), [&](const Note& n) {
        return picked.count(n.id) > 0 && n.end() > part.from && n.start < part.to;
    });
}

Part slice(const Note& note, Part part) {
    if (part.empty())
        return Part{note.start, note.end()};
    return Part{std::max(note.start, part.from), std::min(note.end(), part.to)};
}

NoteList editNotes(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part,
                   const Edit& edit) {
    NoteList out = notes;
    for (Note& n : out)
        if (reaches(picked, n.id))
            editNote(n, curve, rest, part, edit);
    return out;
}

NoteList addPoint(const NoteList& notes, NoteId id, expr::Curve curve, float rest, Tick t, std::optional<float> unit,
                  CurveType first) {
    const auto note = std::find_if(notes.begin(), notes.end(), [&](const Note& n) { return n.id == id; });
    if (note == notes.end() || t < note->start || t > note->end())
        return notes;
    NoteList out = editNotes(notes, IdSet{id}, curve, rest, Part{}, [&](const Points& points, Part whole) {
        Points out = points;
        if (out.empty() && t > whole.from)
            autoEdits::addPoint(out, whole.from, rest, first);
        if (unit)
            autoEdits::addPoint(out, t, *unit, curveEdits::kindAt(out, t, first));
        else
            autoEdits::insertOnCurve(out, t, rest);
        return out;
    });
    // A curve that only rests is dropped after an edit, but a point asked for on a flat note has to be there to drag.
    for (Note& n : out)
        if (n.id == id && expr::points(n, curve).empty()) {
            float value = fromUnit(curve, rest);
            std::vector<ExprPoint>& points = expr::points(n, curve);
            points = expr::points(*note, curve);
            if (points.empty())
                expr::addPoint(points, 0, value, value, first);
            expr::addPoint(points, float(double(t - n.start) / double(std::max<Tick>(1, n.length))), value, value,
                           first);
        }
    return out;
}

NoteList strokeNotes(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, const Points& stroke) {
    if (stroke.size() < 2 || stroke.back().t <= stroke.front().t)
        return notes;
    Part span{stroke.front().t, stroke.back().t};
    return editNotes(notes, picked, curve, rest, span, [&](const Points& points, Part s) {
        // The stroke between the slice's edges, as a shape that fills it.
        curveEdits::CurveShape shape;
        size_t cursor = 0;
        double width = double(s.to - s.from);
        auto add = [&](Tick t, float v, CurveType kind, float tension) {
            shape.points.push_back({double(t - s.from) / width, v, kind, tension});
        };
        // A stroke point right on the edge keeps the bend of the segment it starts.
        auto edge = std::find_if(stroke.begin(), stroke.end(), [&](const AutoPoint& p) { return p.t == s.from; });
        bool on = edge != stroke.end();
        add(s.from, evaluateAt(stroke, double(s.from), cursor, rest), on ? edge->curve : CurveType::Linear,
            on ? edge->tension : 0);
        for (const AutoPoint& p : stroke)
            if (p.t > s.from && p.t < s.to)
                add(p.t, p.value, p.curve, p.tension);
        cursor = 0;
        add(s.to, evaluateAt(stroke, double(s.to), cursor, rest), CurveType::Linear, 0);
        return curveEdits::pasteShape(points, s, rest, shape);
    });
}

NoteList erasePoints(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Tick from, Tick to) {
    NoteList out = notes;
    for (Note& n : out) {
        if (!reaches(picked, n.id) || n.end() < from || n.start > to)
            continue;
        Points p = toCurve(n, curve);
        Points kept;
        for (const AutoPoint& a : p)
            if (a.t < from || a.t > to)
                kept.push_back(a);
        if (kept.size() != p.size())
            fromCurve(n, curve, kept, rest);
    }
    return out;
}

curveEdits::CurveShape copyShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part) {
    const Note* first = nullptr;
    for (const Note& n : notes)
        if (reaches(picked, n.id) && !slice(n, part).empty() && (!first || n.start < first->start))
            first = &n;
    if (!first)
        return {};
    return curveEdits::copyShape(toCurve(*first, curve), slice(*first, part), rest);
}

NoteList pasteShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part,
                    const curveEdits::CurveShape& shape) {
    if (shape.empty())
        return notes;
    return editNotes(notes, picked, curve, rest, part,
                     [&](const Points& points, Part s) { return curveEdits::pasteShape(points, s, rest, shape); });
}

NoteList bakeShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest,
                   const curveEdits::LiveShape& shape) {
    return editNotes(notes, picked, curve, rest, shape.part, [&](const Points& points, Part s) {
        return curveEdits::bakeShapeIn(points, shape, rest, s, detailOf(curve));
    });
}

Points reachEdges(Points stroke, const Note& note, Tick slack) {
    if (stroke.empty())
        return stroke;
    slack = std::min(slack, note.length / 4);
    AutoPoint first = stroke.front(), last = stroke.back();
    if (first.t > note.start && first.t - note.start <= slack) {
        first.t = note.start;
        stroke.insert(stroke.begin(), first);
    }
    if (last.t < note.end() && note.end() - last.t <= slack) {
        last.t = note.end();
        stroke.push_back(last);
    }
    return stroke;
}

Boxed boxed(const NoteList& notes, const IdSet& picked, Part part) {
    Boxed out;
    out.part = out.bounds = part;
    for (const Note& n : notes) {
        if (!reaches(picked, n.id))
            continue;
        Part here = slice(n, part);
        if (here.empty())
            continue;
        if (++out.count > 1) {
            out.part = out.bounds = part;
            break;
        }
        out.part = here;
        out.bounds = Part{n.start, n.end()};
    }
    return out;
}

curveEdits::Extent extentOn(const Note& note, expr::Curve curve, float restValue, Part slice) {
    const std::vector<ExprPoint>& points = expr::points(note, curve);
    double length = double(std::max<Tick>(1, note.length));
    float from = float(double(slice.from - note.start) / length), to = float(double(slice.to - note.start) / length);
    curveEdits::Extent e;
    e.add(toUnit(curve, expressionAt(points, from, restValue)));
    e.add(toUnit(curve, expressionAt(points, to, restValue)));
    for (const ExprPoint& p : points)
        if (p.pos >= from && p.pos <= to)
            e.add(toUnit(curve, p.value));
    return e;
}

std::optional<CurveType> kindOf(const NoteList& notes, const IdSet& reach, expr::Curve curve, Part part,
                                const std::vector<expr::PointRef>& picked) {
    curveEdits::SharedKind shared;
    for (const Note& n : notes) {
        const std::vector<ExprPoint>& points = expr::points(n, curve);
        if (points.empty() || (picked.empty() && !reaches(reach, n.id)))
            continue;
        autoEdits::Selection own = picked.empty() ? autoEdits::Selection() : pickedOn(n, curve, picked);
        double length = double(std::max<Tick>(1, n.length));
        auto on = [&](size_t i) {
            if (!picked.empty())
                return own.count(i) > 0;
            return part.empty() || part.contains(n.start + Tick(std::llround(double(points[i].pos) * length)));
        };
        curveEdits::eachLine(
            points.size(), [&](size_t i) { return points[i].pos; }, on, [&](size_t i) { shared.add(points[i].curve); });
    }
    return shared.kind();
}

autoEdits::Selection pickedOn(const Note& note, expr::Curve curve, const std::vector<expr::PointRef>& picked) {
    autoEdits::Selection out;
    for (const expr::PointRef& r : picked)
        if (r.note == note.id)
            if (int i = expr::findPoint(expr::points(note, curve), r.pos, r.value); i >= 0)
                out.insert(size_t(i));
    return out;
}

NoteList changePicked(const NoteList& notes, expr::Curve curve, float rest, const std::vector<expr::PointRef>& picked,
                      curveEdits::Change change, Tick grid, std::vector<expr::PointRef>* after) {
    if (after)
        after->clear();
    NoteList out = notes;
    for (Note& n : out) {
        curveEdits::Pick pick{Part(), pickedOn(n, curve, picked)};
        if (pick.points.empty())
            continue;
        autoEdits::Selection still;
        Points before = toCurve(n, curve);
        Points changed = curveEdits::applyTo(before, pick, change, rest, grid, detailOf(curve), &still);
        // On the grid a point near a note's edge would leave the note.
        for (AutoPoint& p : changed)
            p.t = std::clamp(p.t, n.start, n.end());
        if (!(changed == before))
            fromCurve(n, curve, changed, rest);
        if (!after)
            continue;
        const std::vector<ExprPoint>& points = expr::points(n, curve);
        for (size_t i : still)
            if (i < points.size())
                after->push_back({n.id, points[i].pos, points[i].value});
    }
    return out;
}

} // namespace tessera::noteCurves
