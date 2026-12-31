// Curves on the notes: the piano roll's curve toolbox (docs/design/CURVES.md step 4). The picked curve is drawn on
// every note, resting on the note's row, with one scale for every note; Select picks a part across the clip, Draw
// writes every note under the stroke, and the selected notes limit an edit to them.
#include "../../model/NoteCurveEdits.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/NoteOperators.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/NoteCurveDraw.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/PointReach.hpp"
#include "../interaction/Snap.hpp"
#include "../widgets/Draw.hpp"
#include "AutomationEditor.hpp"
#include "NoteGrid.hpp"
#include "PianoRoll.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace tessera {

using edits::IdSet;
using edits::NoteList;
using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kSemitones = 96;    // Pitch's span: −48..48
constexpr float kFineFactor = 0.1f; // Shift on a drag
constexpr double kLineClick = 5;    // px from a curve's line where a click adds a point to it

/// Base for the grid's curve gestures: the curve, its rest, the notes it reaches and the notes as they were.
class CurveGesture : public DragGesture {
  public:
    CurveGesture(PianoRollView& view, expr::Curve curve)
        : view(view), ctx(view.context()), curve(curve), before(view.committedNotes()),
          reach(noteCurveActions::reached(view.context())), rest(noteCurveActions::rest(view.context())) {}
    void cancel() override { view.clearPreview(); }

  protected:
    double tickAt(Vec p) { return view.viewport.time.xToTick(p.x); }
    Tick snapped(double tick, bool free) {
        double step = free ? 0 : view.snapStep();
        return std::max<Tick>(0, step > 0 ? snapPosition(tick, step) : Tick(std::llround(tick)));
    }
    void finish(const NoteList& after, const std::string& name) {
        view.clearPreview();
        noteCurveActions::commit(ctx, name, before, after);
    }

    PianoRollView& view;
    EditorContext& ctx;
    expr::Curve curve;
    NoteList before;
    IdSet reach;
    float rest;
};

/// A box drawn over the notes: it picks the notes it touches and the time it covers (on the grid; Alt free), both at
/// once, so a part of one chord note takes one drag. A box over nothing picks nothing.
class PickNotePart : public CurveGesture {
  public:
    /// `grabbed`: the note whose curve the press was on, picked when the box is too thin to touch a note.
    PickNotePart(PianoRollView& view, expr::Curve curve, CurveY yOf, Vec press, NoteId grabbed = NoteId())
        : CurveGesture(view, curve), yOf(std::move(yOf)), pressTick(tickAt(press)), press(press), current(press),
          grabbed(grabbed), was(ctx.state().noteCurve.part), wasPicked(view.selectedIds()) {}
    void update(Vec pos, Modifiers mods) override {
        current = pos;
        Tick a = snapped(pressTick, mods.alt), b = snapped(tickAt(pos), mods.alt);
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        TimeAxis& time = view.viewport.time;
        // A narrow box, less than a grid step, picks its notes whole.
        double x0 = time.tickToX(part.empty() ? pressTick : double(part.from));
        double x1 = part.empty() ? pos.x : time.tickToX(double(part.to));
        IdSet touched = notesInCurveBox(view.committedNotes(), time, curve, curveRest(view.track(), curve), yOf,
                                        view.pitch.rowHeight(), x0, press.y, x1, pos.y);
        if (touched.empty() && grabbed.valid())
            touched.insert(grabbed);
        if (touched.empty())
            part = curveEdits::Part{};
        if (touched != view.selectedIds())
            view.select(touched);
        ctx.state().noteCurve.part = part;
        ctx.state().noteCurve.partNotes.clear();
        view.curvePoints.clear();
    }
    void cancel() override {
        ctx.state().noteCurve.part = was;
        view.select(wasPicked);
    }
    std::string readout() const override { return part.empty() ? "" : beatsText(part.to - part.from); }
    CursorShape cursor() const override { return CursorShape::Arrow; }
    bool autoScrollX() const override { return true; }
    void drawOverlay(NVGcontext* vg) override {
        const theme::Palette& c = theme::colors();
        float x = float(view.viewport.time.tickToX(pressTick));
        Rect r = Rect(Vec(std::min(x, current.x), std::min(press.y, current.y)),
                      Vec(std::fabs(current.x - x), std::fabs(current.y - press.y)));
        draw::roundedRect(vg, r, 0, nvgTransRGBAf(c.select, 0.1f));
        draw::roundedRectStroke(vg, r, 0, nvgTransRGBAf(c.select, 0.7f), 1);
    }

  protected:
    CurveY yOf;
    double pressTick;
    Vec press, current;
    NoteId grabbed;
    curveEdits::Part was, part;
    IdSet wasPicked;
};

/// The note under the pointer at (tick, y), and the curve's value there on it; an invalid id when no note is reached.
struct CurveSample {
    NoteId id;
    float unit = 0;
};

/// Draw (a freehand stroke) or Line (a straight one) across the notes. At each moment the stroke writes only on the
/// note whose curve is under the pointer, so over a chord it draws on the one note it passes over; moving up or
/// down onto another note of the chord carries on there.
class StrokeNoteCurves : public CurveGesture {
  public:
    StrokeNoteCurves(PianoRollView& view, NoteGrid& grid, expr::Curve curve, Vec press, bool straight,
                     std::function<CurveSample(double tick, double y)> sampleAt)
        : CurveGesture(view, curve), straight(straight), sampleAt(std::move(sampleAt)), press(press),
          pressTick(tickAt(press)), last(pressTick) {
        add(pressTick, press.y);
    }
    void update(Vec pos, Modifiers mods) override {
        double tick = tickAt(pos);
        if (straight || mods.shift) {
            // Sampled along its length, so a line that crosses from one note of a chord to another changes note.
            samples.clear();
            constexpr int kSteps = 48;
            for (int i = 0; i <= kSteps; i++) {
                double f = double(i) / kSteps;
                add(pressTick + (tick - pressTick) * f, press.y + (pos.y - press.y) * f);
            }
        } else {
            // Drawing back over the stroke redraws it there.
            Tick from = Tick(std::llround(std::min(last, tick))), to = Tick(std::llround(std::max(last, tick)));
            if (to > from)
                samples.erase(samples.upper_bound(from), samples.lower_bound(to));
            add(tick, pos.y);
        }
        last = tick;
        if (!samples.empty())
            shownUnit = samples.rbegin()->second.unit;
        view.setPreview(apply(false));
    }
    void commit() override {
        NoteList result = apply(true);
        // A click draws nothing along the note: it adds a point there, as on a lane.
        bool clicked = samples.size() == 1;
        if (clicked) {
            const auto& [t, s] = *samples.begin();
            result = noteCurves::addPoint(before, s.id, curve, rest, t, s.unit, view.context().state().pointKind);
        }
        if (result == before) {
            view.clearPreview();
            return;
        }
        if (clicked)
            markPointAdded();
        finish(result,
               clicked ? "Add " + noteCurveActions::what(ctx) + " point" : "Draw " + noteCurveActions::what(ctx));
    }
    std::string readout() const override {
        return samples.empty() ? "" : noteCurveActions::unitText(noteCurveActions::track(ctx), curve, shownUnit - rest);
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }
    bool autoScrollX() const override { return true; }

  private:
    void add(double tick, double y) {
        CurveSample s = sampleAt(tick, y);
        if (s.id.valid())
            samples[Tick(std::llround(tick))] = s;
    }
    /// The stroke written run by run: each stretch the pointer spent on one note goes on that note alone. `clean`
    /// turns each run into a few clean points, as on a lane.
    NoteList apply(bool clean) const {
        NoteList result = before;
        curveEdits::Points run;
        NoteId owner;
        auto flush = [&] {
            if (run.size() >= 2) {
                for (const Note& n : before)
                    if (n.id == owner)
                        run = noteCurves::reachEdges(run, n, slack());
                if (clean && run.size() > 2)
                    run = autoEdits::fitCurves(run, 0.004f);
                result = noteCurves::strokeNotes(result, IdSet{owner}, curve, rest, run);
            }
            run.clear();
        };
        for (const auto& [t, s] : samples) {
            if (!(s.id == owner))
                flush();
            owner = s.id;
            AutoPoint p;
            p.t = t;
            p.value = s.unit;
            run.push_back(p);
        }
        flush();
        return result;
    }

    /// How short of a note's edge a stroke may stop and still go on to it.
    Tick slack() const { return Tick(theme::metrics::kEdgeHit * 1.5 / std::max(1e-9, view.viewport.time.pxPerTick())); }

    bool straight;
    std::function<CurveSample(double, double)> sampleAt;
    Vec press;
    double pressTick, last = 0;
    std::map<Tick, CurveSample> samples;
    float shownUnit = 0;
};

/// Erase: sweeps across the notes, removing the reached notes' points it passes.
class EraseNoteCurves : public CurveGesture {
  public:
    EraseNoteCurves(PianoRollView& view, expr::Curve curve, Vec press, std::function<NoteId(double, double)> noteAt)
        : CurveGesture(view, curve), noteAt(std::move(noteAt)), lastTick(tickAt(press)) {
        sweep(lastTick, press.y);
    }
    void update(Vec pos, Modifiers mods) override {
        double t = tickAt(pos);
        // Every step of the sweep erases on the note under the pointer only, so over a chord it clears one note.
        constexpr int kSteps = 8;
        for (int i = 1; i <= kSteps; i++)
            sweep(lastTick + (t - lastTick) * i / kSteps, lastY + (pos.y - lastY) * i / kSteps);
        result = before;
        for (const auto& [id, range] : swept)
            result = noteCurves::erasePoints(result, IdSet{id}, curve, rest, range.first, range.second);
        view.setPreview(result);
    }
    void commit() override {
        if (result.empty())
            view.clearPreview();
        else
            finish(result, "Erase " + noteCurveActions::what(ctx) + " points");
    }
    CursorShape cursor() const override { return CursorShape::NotAllowed; }
    bool autoScrollX() const override { return true; }

  private:
    /// Widens the swept time of the note under (tick, y) to take in tick.
    void sweep(double tick, double y) {
        Tick from = Tick(std::floor(std::min(lastTick, tick))), to = Tick(std::ceil(std::max(lastTick, tick)));
        lastTick = tick;
        lastY = y;
        NoteId id = noteAt(tick, y);
        if (!id.valid())
            return;
        auto it = swept.find(id);
        if (it == swept.end())
            swept[id] = {from, to};
        else
            it->second = {std::min(it->second.first, from), std::max(it->second.second, to)};
    }

    std::function<NoteId(double, double)> noteAt;
    double lastTick, lastY = 0;
    std::map<NoteId, std::pair<Tick, Tick>> swept;
    NoteList result;
};

/// An armed shape: draw a box over the notes to pick what it goes on, then its handles show.
class PlaceNoteShape : public PickNotePart {
  public:
    PlaceNoteShape(PianoRollView& view, expr::Curve curve, CurveY yOf, Vec press, curveEdits::ShapeKind kind)
        : PickNotePart(view, curve, std::move(yOf), press), kind(kind) {}
    void commit() override {
        if (view.selectedIds().empty())
            return; // over nothing: still armed, for another try
        ctx.state().armedShape.reset();
        noteCurveActions::placeShape(ctx, kind);
    }
    std::string readout() const override {
        std::string name = curveEdits::shapeName(kind);
        return part.empty() ? name : name + " on " + beatsText(part.to - part.from);
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    curveEdits::ShapeKind kind;
};

/// The height grip: how tall this curve draws on every note of the track. A view setting, not an edit, so no undo step.
class CurveHeight : public DragGesture {
  public:
    /// `reach`: how far the box's grip is from the note's line, as a share of the range; below 0 it is under it.
    CurveHeight(PianoRollView& view, expr::Curve curve, Vec press, float reach)
        : view(view), track(view.track() ? view.track()->id : TrackId()), curve(curve), pressY(press.y),
          start(view.context().state().curveRowsOf(track, curve)), reach(reach) {}
    void update(Vec pos, Modifiers mods) override {
        float row = float(std::max(1.0, view.pitch.rowHeight()));
        // The curve's top (or bottom) follows the grip.
        float share = std::copysign(std::max(0.05f, std::fabs(reach)), reach);
        float rows = start + (pressY - pos.y) / row / share;
        view.context().state().setCurveRows(track, curve, rows);
    }
    void cancel() override { view.context().state().setCurveRows(track, curve, start); }
    std::string readout() const override {
        char text[32];
        snprintf(text, sizeof(text), "Curve height %.1f rows",
                 double(view.context().state().curveRowsOf(track, curve)));
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    PianoRollView& view;
    TrackId track;
    expr::Curve curve;
    float pressY, start, reach;
};

} // namespace

// ---- Geometry -----------------------------------------------------------------------------------------------

std::optional<expr::Curve> NoteGrid::curveOnNotes() {
    if (owner.drumMode())
        return std::nullopt;
    return owner.notesCurve();
}

float NoteGrid::curveSpanPx(expr::Curve curve) {
    float row = float(owner.pitch.rowHeight());
    if (curve == expr::Curve::Pitch)
        return row * kSemitones;
    const Track* t = owner.track();
    return std::max(4.f, ctx.state().curveRowsOf(t ? t->id : TrackId(), curve) * row);
}

CurveY NoteGrid::noteCurveY(expr::Curve curve) {
    PitchAxis* axis = &owner.pitch;
    if (curve == expr::Curve::Pitch)
        return [axis](const Note& n, float value) { return axis->bentPitchToY(n.pitch + double(value)); };
    float span = curveSpanPx(curve);
    float rest = noteCurveActions::rest(ctx);
    return [axis, span, rest, curve](const Note& n, float value) {
        return axis->bentPitchToY(n.pitch) - double(noteCurves::toUnit(curve, value) - rest) * span;
    };
}

float NoteGrid::unitAt(const Note& n, expr::Curve curve, double y) {
    if (curve == expr::Curve::Pitch) {
        double semis = owner.pitch.yToBentPitch(y) - n.pitch;
        return std::clamp(float((semis + kSemitones / 2) / kSemitones), 0.f, 1.f);
    }
    float rest = noteCurveActions::rest(ctx);
    double base = owner.pitch.bentPitchToY(n.pitch);
    return std::clamp(float(rest + (base - y) / curveSpanPx(curve)), 0.f, 1.f);
}

const Note* NoteGrid::noteForCurve(const NoteList& notes, double tick, double y, const IdSet& reach,
                                   expr::Curve curve) {
    // Sounding notes first, by row; in a gap between notes, the nearest in time, so a fast stroke that skips the gap
    // still reaches across it. Over a chord, a curve rises from its note's row, so the pointer belongs to the
    // nearest row at or below it (within half a row, so the note's own body counts); a row above the pointer only
    // wins when no row is below.
    const Note* best = nullptr;
    double bestGap = 0, bestDy = 0;
    double half = std::max(1.0, owner.pitch.rowHeight()) / 2;
    for (const Note& n : notes) {
        if (!noteCurves::reaches(reach, n.id))
            continue;
        double gap = std::max({0.0, double(n.start) - tick, tick - double(n.end())});
        double below = owner.pitch.bentPitchToY(n.pitch) - y; // > 0: the row is under the pointer
        double dy = std::fabs(below);
        if (curve != expr::Curve::Pitch && below < -half)
            dy += 1e6;
        if (!best || gap < bestGap || (gap == bestGap && dy < bestDy)) {
            best = &n;
            bestGap = gap;
            bestDy = dy;
        }
    }
    return best;
}

BendHit NoteGrid::noteCurveHit(Vec pos) {
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve)
        return BendHit();
    if (*curve == expr::Curve::Pitch)
        return bendAt(pos);
    using namespace theme::metrics;
    return hitTestCurves(owner.committedNotes(), time(), *curve, curveRest(owner.track(), *curve), noteCurveY(*curve),
                         pos.x, pos.y, kEdgeHit, kEdgeHit, nullptr);
}

bool NoteGrid::curveNear(Vec pos) {
    std::optional<expr::Curve> curve = curveOnNotes();
    return curve && hitTestCurves(owner.committedNotes(), time(), *curve, curveRest(owner.track(), *curve),
                                  noteCurveY(*curve), pos.x, pos.y, theme::metrics::kEdgeHit, kLineClick, nullptr)
                        .any();
}

IdSet NoteGrid::strokeReach(Vec pos, expr::Curve curve) {
    IdSet reach = noteCurveActions::reached(ctx);
    double tick = std::max(0.0, time().xToTick(pos.x));
    // noteForCurve reaches across gaps, so ask whether the note it finds is really there at this time.
    auto noteHere = [&](const IdSet& among) -> const Note* {
        const Note* n = noteForCurve(owner.committedNotes(), tick, pos.y, among, curve);
        return n && double(n->start) <= tick && tick <= double(n->end()) ? n : nullptr;
    };
    if (reach.empty() || noteHere(reach))
        return reach;
    const Note* n = noteHere(IdSet());
    if (!n)
        return reach;
    IdSet only{n->id};
    ctx.state().noteCurve.part = curveEdits::Part();
    owner.select(only);
    return only;
}

NoteGrid::RangeBox NoteGrid::rangeBoxAt(Vec pos) {
    using namespace theme::metrics;
    RangeBox best;
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || *curve == expr::Curve::Pitch)
        return best;
    float span = curveSpanPx(*curve), half = float(owner.pitch.rowHeight()) / 2;
    float rest = noteCurveActions::rest(ctx), restValue = curveRest(owner.track(), *curve);
    // While drawing, how high the range goes matters; otherwise the box only goes around what is there.
    Tool tool = ctx.state().tool;
    bool whole = tool == Tool::Draw || tool == Tool::Paint;
    double tick = time().xToTick(pos.x);
    double bestDy = 0;
    for (const Note& n : owner.committedNotes()) {
        if (double(n.start) > tick)
            break;
        if (double(n.end()) < tick)
            continue;
        curveEdits::Extent e;
        e.add(rest);
        if (whole) {
            e.add(0);
            e.add(1);
        } else if (!expr::points(n, *curve).empty()) {
            curveEdits::Extent own = noteCurves::extentOn(n, *curve, restValue, curveEdits::Part{n.start, n.end()});
            e.add(own.lo);
            e.add(own.hi);
        }
        if (e.hi - e.lo < 0.01f)
            continue; // a flat line has no height to set
        bool up = e.hi - rest >= rest - e.lo;
        float base = float(owner.pitch.bentPitchToY(n.pitch));
        float top = base - (e.hi - rest) * span, bottom = base + (rest - e.lo) * span;
        if (!whole) {
            // Clear of the curve's own points, on the side the grip is.
            top = std::min(top, base - half) - (up ? kNoteCurveGripRoom : 0);
            bottom = std::max(bottom, base + half) + (up ? 0 : kNoteCurveGripRoom);
        }
        if (pos.y < top - kNoteCurveGripHit || pos.y > bottom + kNoteCurveGripHit)
            continue;
        double dy = std::fabs(base - pos.y);
        if (best.rect.size.x > 0 && dy >= bestDy)
            continue;
        float x0 = float(time().tickToX(double(n.start))), x1 = float(time().tickToX(double(n.end())));
        best = {Rect(x0, top, x1 - x0, bottom - top), up ? e.hi - rest : e.lo - rest, whole};
        bestDy = dy;
    }
    return best;
}

NoteId NoteGrid::nextNoteAt(Vec pos) {
    const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    // A shape on every note has no other note to go on to.
    if (!live || !live->noteCurve || live->notes.empty())
        return NoteId();
    NoteHit note = hitAt(pos);
    return note.any() && !live->notes.count(note.id) ? note.id : NoteId();
}

NoteGrid::CurveHandles NoteGrid::curveHandles() {
    using namespace theme::metrics;
    CurveHandles h;
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || !owner.editingNoteCurve())
        return h;
    const EditorState& state = ctx.state();
    TimeAxis& t = time();
    const LiveCurveShape* live = state.liveShape && state.liveShape->noteCurve ? &*state.liveShape : nullptr;
    const curveEdits::Part& picked = live ? live->shape.part : state.noteCurve.part;
    if (!picked.empty()) {
        // One box around the curves of every note it changes, and no taller.
        HandleTarget target;
        IdSet reach = live ? live->notes : noteCurveActions::reached(ctx);
        curveEdits::Part part = picked;
        target.rest = noteCurveActions::rest(ctx);
        if (live)
            target.live = &live->shape;
        else
            part = noteCurves::boxed(owner.notes(), reach, picked).part;
        CurveY yOf = noteCurveY(*curve);
        float restValue = curveRest(owner.track(), *curve);
        int count = 0;
        for (const Note& n : owner.notes()) {
            curveEdits::Part slice = noteCurves::reaches(reach, n.id) ? noteCurves::slice(n, part) : curveEdits::Part{};
            if (slice.empty())
                continue;
            curveEdits::Extent e = noteCurves::extentOn(n, *curve, restValue, slice);
            if (live) {
                target.bothWays = curveEdits::swingsBothWays(e, live->shape);
                e = curveEdits::withSwing(e, live->shape, target.rest);
            }
            float top = float(yOf(n, noteCurves::fromUnit(*curve, e.hi)));
            float bottom = float(yOf(n, noteCurves::fromUnit(*curve, e.lo)));
            target.top = count ? std::min(target.top, top) : top;
            target.bottom = count ? std::max(target.bottom, bottom) : bottom;
            count++;
        }
        target.part = &part;
        target.many = count > 1;
        target.box = count == 1 && state.tool == Tool::Pointer;
        if (count > 0 && !owner.curveToolsInLane()) // the lower lane shows them while the tools are there
            h.shape = layoutHandles(
                Rect(0, 0, box.size.x, box.size.y), [&](double tick) { return float(t.tickToX(tick)); }, target);
    }
    if (hovering && !hasGesture())
        if (RangeBox b = rangeBoxAt(hoverPos); b.rect.size.x > 0) {
            float x0 = b.rect.pos.x, x1 = b.rect.getRight();
            float cx = std::clamp(hoverPos.x, x0 + kNoteCurveGrip / 2,
                                  std::max(x0 + kNoteCurveGrip / 2, x1 - kNoteCurveGrip / 2));
            // Where the box runs out of view, the grip waits at the edge: a tall curve must stay easy to make lower.
            float y = std::clamp(b.reach > 0 ? b.rect.pos.y : b.rect.getBottom(), 3.f, std::max(3.f, box.size.y - 3));
            h.grip = Rect(cx - kNoteCurveGrip / 2, y - 1.5f, kNoteCurveGrip, 3);
            h.reach = b.reach;
        }
    return h;
}

// ---- Mouse --------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> NoteGrid::noteCurveGesture(Vec pos, int button, Modifiers mods, bool& handled) {
    using namespace theme::metrics;
    handled = false;
    std::optional<expr::Curve> curveOpt = curveOnNotes();
    if (!curveOpt || button != GLFW_MOUSE_BUTTON_LEFT)
        return nullptr;
    expr::Curve curve = *curveOpt;
    EditorState& state = ctx.state();
    if (!owner.editingNoteCurve()) {
        // A press on a faint curve line, off the notes, only switches the strip to the curve: nothing changes yet.
        if (curve != expr::Curve::Pitch && curveInView() && !hitAt(pos).any() && noteCurveHit(pos).any()) {
            owner.editNoteCurve(curve);
            handled = true;
        }
        return nullptr;
    }
    handled = true;
    float span = curveSpanPx(curve);
    NoteHit note = hitAt(pos);
    EditorContext* c = &ctx;
    PianoRollView* view = &owner;
    auto pick = [c, view, note, mods] {
        // A click on a note beside its line picks it, to limit edits to it (Shift adds or takes away); a click on
        // nothing lets go of the part, the points and the notes.
        view->curvePoints.clear();
        if (note.any()) {
            IdSet next = mods.shift ? view->selectedIds() : IdSet{};
            if (mods.shift && next.count(note.id))
                next.erase(note.id);
            else
                next.insert(note.id);
            view->select(next);
            // A part kept from another note would put the next shape there, on nothing.
            curveEdits::Part& part = c->state().noteCurve.part;
            if (!next.empty() && !noteCurves::anyUnder(view->committedNotes(), next, part))
                part = curveEdits::Part();
        } else {
            c->state().noteCurve.part = curveEdits::Part();
            view->select(IdSet{});
        }
    };
    CurveHandles h = curveHandles();
    using Grip = ShapeHandles::Grip;
    if (h.shape.live) {
        // Its handles, its edges and its body, which moves it; a press outside keeps the shape, and only that.
        // On another note, a click keeps it too and goes on with that note, so a chord takes one click per note.
        Grip grip = h.shape.at(pos);
        bool next = nextNoteAt(pos).valid();
        if (grip == Grip::Body && next)
            return std::make_unique<ClickOrDrag>(dragLiveShape(ctx, curveDragHost(curve), pos, grip), pos, [c, pick] {
                AutomationEditor::keepShape(*c);
                pick();
            });
        if (grip == Grip::Keep || grip == Grip::None) {
            AutomationEditor::keepShape(ctx);
            // The same press can draw the next box; a click only keeps the shape, or goes on with another note.
            if (grip == Grip::None && state.tool == Tool::Pointer)
                return std::make_unique<ClickOrDrag>(
                    std::make_unique<PickNotePart>(owner, curve, noteCurveY(curve), pos), pos,
                    next ? std::function<void()>(pick) : nullptr);
            if (grip == Grip::None && next)
                pick();
        } else if (grip == Grip::Cancel) {
            state.liveShape.reset();
        } else {
            return dragLiveShape(ctx, curveDragHost(curve), pos, grip);
        }
        return nullptr;
    }
    if (state.armedShape) {
        curveEdits::ShapeKind kind = *state.armedShape;
        EditorContext* c = &ctx;
        return std::make_unique<ClickOrDrag>(
            std::make_unique<PlaceNoteShape>(owner, curve, noteCurveY(curve), pos, kind), pos,
            [c] { c->state().armedShape.reset(); });
    }
    if (h.shape.chipAt(pos) == Grip::Scale)
        return dragBox(curveBoxHost(curve), pos, Grip::Scale);
    if (h.grip.size.x > 0 && h.grip.grow(Vec(2, kNoteCurveGripHit)).contains(pos))
        return std::make_unique<CurveHeight>(owner, curve, pos, h.reach);

    Tool tool = state.tool;
    if (tool == Tool::Erase) {
        IdSet reach = strokeReach(pos, curve);
        PianoRollView* view = &owner;
        auto noteAt = [this, view, curve, reach](double tick, double y) {
            const Note* n = noteForCurve(view->committedNotes(), tick, y, reach, curve);
            return n ? n->id : NoteId();
        };
        return std::make_unique<EraseNoteCurves>(owner, curve, pos, noteAt);
    }
    if (tool == Tool::Draw || tool == Tool::Paint) {
        IdSet reach = strokeReach(pos, curve);
        PianoRollView* view = &owner;
        auto sampleAt = [this, view, curve, reach](double tick, double y) -> CurveSample {
            const Note* n = noteForCurve(view->committedNotes(), tick, y, reach, curve);
            return n ? CurveSample{n->id, unitAt(*n, curve, y)} : CurveSample{};
        };
        return std::make_unique<StrokeNoteCurves>(owner, *this, curve, pos, state.lineTool, sampleAt);
    }
    // Select: a point, an arch handle or the line under the press; else the box, a part, or a click that picks notes.
    BendHit hit = noteCurveHit(pos);
    if (Grip frame = h.shape.frameAt(pos); frame != Grip::None) {
        const Note* on = hit.any() && hit.point >= 0 && !hit.segment ? committedNote(hit.id) : nullptr;
        if (!on || size_t(hit.point) >= expr::points(*on, curve).size())
            return dragBox(curveBoxHost(curve), pos, frame);
        // A point on the box's side: a drag there is the box's, a click the point's.
        const ExprPoint& p = expr::points(*on, curve)[size_t(hit.point)];
        PianoRollView* view = &owner;
        expr::PointRef ref{on->id, p.pos, p.value};
        auto onClick = [view, ref, curve, shift = mods.shift] { view->pickCurvePoint(ref, curve, shift); };
        return std::make_unique<ClickOrDrag>(dragBox(curveBoxHost(curve), pos, frame), pos, onClick);
    }
    // Shift+drag always picks a part, inside the box too.
    Grip grip = mods.shift ? Grip::None : h.shape.at(pos);
    auto edge = [&]() -> std::unique_ptr<DragGesture> {
        // Over several notes the edges only move the part: their points can't leave their notes.
        if (!h.shape.box && (grip == Grip::From || grip == Grip::To))
            return dragPartEdge(curveDragHost(curve), grip == Grip::From);
        return isBoxGrip(grip) && grip != Grip::Body ? dragBox(curveBoxHost(curve), pos, grip) : nullptr;
    };
    auto across = [&]() -> std::unique_ptr<DragGesture> {
        if (grip == Grip::Body)
            return dragBox(curveBoxHost(curve), pos, grip);
        return std::make_unique<PickNotePart>(owner, curve, noteCurveY(curve), pos, hit.id);
    };
    // A click on the line adds a point there, as on a lane. Pitch's line is easy to grab over the note's whole height,
    // but a click only counts near it: beside it a click picks the note.
    std::function<void()> click = pick;
    if (hit.any() && !mods.shift && !mods.ctrl && curveNear(pos))
        click = [this, pos] { addCurvePoint(pos); };
    if (hit.any()) {
        // The line runs along the notes themselves, where a drag across the clip starts too: up or down shapes the
        // line, sideways moves the box or picks a part, and a click adds a point.
        auto either = [&](std::unique_ptr<DragGesture> upDown) -> std::unique_ptr<DragGesture> {
            return std::make_unique<DragEitherWay>(across(), std::move(upDown), pos, click);
        };
        bool onPoint = hit.point >= 0 && !hit.segment;
        std::optional<expr::PointRef> crowd =
            onPoint && !mods.shift ? pointInCrowd(hit.id, hit.point, curve) : std::nullopt;
        if (crowd) {
            // One of many points too close to aim at: sideways picks a part, as on the line, and a click picks it.
            PianoRollView* view = &owner;
            click = [view, ref = *crowd, curve] { view->pickCurvePoint(ref, curve, false); };
            onPoint = false;
        }
        if (!onPoint && !crowd) {
            if (std::unique_ptr<DragGesture> g = edge())
                return g;
            // Inside the box the line moves with the rest of the part; only its bend handles stay its own.
            if (grip == Grip::Body && !hit.segment)
                return std::make_unique<ClickOrDrag>(across(), pos, click);
        }
        if (curve == expr::Curve::Pitch)
            return onPoint ? pitchCurveGesture(hit, pos, mods) : either(pitchCurveGesture(hit, pos, mods));
        if (hit.segment || (mods.alt && hit.point < 0)) {
            if (!hit.segment)
                if (const Note* n = committedNote(hit.id)) {
                    const std::vector<ExprPoint>& points = expr::points(*n, curve);
                    hit.point = segmentAt(points, hit.pos);
                    hit.segment = hit.point >= 0;
                }
            if (hit.segment)
                return either(noteGestures::arch(owner, pos, hit, curve));
        }
        const Note* n = committedNote(hit.id);
        if (n) {
            Note note = *n;
            float rest = noteCurveActions::rest(ctx);
            float spanPx = span;
            PitchAxis* axis = &owner.pitch;
            auto valueAt = [note, rest, spanPx, axis, curve](double y) {
                double base = axis->bentPitchToY(note.pitch);
                return double(noteCurves::fromUnit(curve, std::clamp(float(rest + (base - y) / spanPx), 0.f, 1.f)));
            };
            std::unique_ptr<DragGesture> drag = noteGestures::shapeCurve(owner, pos, hit, curve, valueAt);
            return onPoint ? std::move(drag) : either(std::move(drag));
        }
    }
    if (std::unique_ptr<DragGesture> g = edge())
        return g;
    return std::make_unique<ClickOrDrag>(across(), pos, pick);
}

std::optional<expr::PointRef> NoteGrid::pointInCrowd(NoteId note, int point, expr::Curve curve) {
    const Note* n = committedNote(note);
    if (!n || point < 0 || size_t(point) >= expr::points(*n, curve).size())
        return std::nullopt;
    const std::vector<ExprPoint>& points = expr::points(*n, curve);
    const ExprPoint& p = points[size_t(point)];
    double width = double(n->length) * time().pxPerTick();
    float space =
        crowding(size_t(point), points.size(), [&](size_t i) { return float(double(points[i].pos) * width); });
    if (space >= theme::metrics::kCurveCrowdGrab || owner.pointPicked(note, curve, p))
        return std::nullopt;
    return expr::PointRef{note, p.pos, p.value};
}

BoxDragHost NoteGrid::curveBoxHost(expr::Curve curve) {
    BoxDragHost host;
    host.base = curveDragHost(curve);
    PianoRollView* view = &owner;
    EditorContext* c = &ctx;
    NoteList before = owner.committedNotes();
    IdSet reach = noteCurveActions::reached(ctx);
    curveEdits::Part was = host.base.part;
    noteCurves::Boxed boxed = noteCurves::boxed(before, reach, was);
    float rest = noteCurveActions::rest(ctx), restValue = curveRest(owner.track(), curve);
    host.stretches = boxed.count == 1;
    host.base.part = boxed.part;
    host.base.bounds = boxed.bounds;
    host.rest = rest;
    host.restText = "the note";
    for (const Note& n : before)
        if (host.stretches && noteCurves::reaches(reach, n.id))
            if (curveEdits::Part slice = noteCurves::slice(n, boxed.part); !slice.empty())
                host.extent = noteCurves::extentOn(n, curve, restValue, slice);
    if (curve == expr::Curve::Pitch)
        host.snapValue = [](float change) { return std::round(change * kSemitones) / kSemitones; };
    if (host.stretches)
        host.limit = [=](const curveEdits::Reshape& r) {
            curveEdits::Reshape out = r;
            noteCurves::editNotes(before, reach, curve, rest, r.from, [&](const auto& p, auto slice) {
                if (slice == r.from)
                    out = curveEdits::withinCurve(p, r);
                return p;
            });
            return out;
        };
    auto apply = [=](const curveEdits::Reshape& r) {
        return noteCurves::editNotes(before, reach, curve, rest, r.from, [r, rest](const auto& p, auto slice) {
            curveEdits::Reshape on = r;
            on.from = slice;
            if (r.to == r.from)
                on.to = slice;
            return curveEdits::reshape(p, on, rest);
        });
    };
    host.show = [=](const curveEdits::Reshape& r) {
        view->setPreview(apply(r));
        c->state().noteCurve.part = r.to;
    };
    host.keep = [=](const curveEdits::Reshape& r, const std::string& verb) {
        NoteList after = apply(r);
        view->clearPreview();
        noteCurveActions::commit(*c, verb + " " + noteCurveActions::what(*c), before, after);
        // Next to other points the part would take them along in the next drag: the points it had stay picked instead.
        for (size_t i = 0; host.stretches && i < std::min(before.size(), after.size()); i++) {
            if (!noteCurves::reaches(reach, before[i].id) || before[i].id != after[i].id)
                continue;
            curveEdits::Points had = noteCurves::toCurve(before[i], curve), now = noteCurves::toCurve(after[i], curve);
            autoEdits::Selection own = curveEdits::pointsIn(had, r.from);
            if (own.empty() || had.size() != now.size() || curveEdits::pointsIn(now, r.to) == own)
                continue;
            c->state().noteCurve.part = curveEdits::Part();
            view->pickCurvePoints(after[i], curve, own);
        }
    };
    host.cancel = [=] {
        view->clearPreview();
        c->state().noteCurve.part = was;
    };
    return host;
}

ShapeDragHost NoteGrid::curveDragHost(expr::Curve curve) {
    ShapeDragHost host;
    PianoRollView* view = &owner;
    EditorContext* c = &ctx;
    host.tickAt = [this, view](float x, bool free) {
        double t = std::max(0.0, time().xToTick(x)), step = free ? 0 : view->snapStep();
        return step > 0 ? snapPosition(t, step) : Tick(std::llround(t));
    };
    host.depthText = [view, curve](float depth) { return noteCurveActions::unitText(view->track(), curve, depth); };
    host.pickPart = [c](const curveEdits::Part& part) { c->state().noteCurve.part = part; };
    host.part = c->state().noteCurve.part;
    // Notes may run past the clip's length (a clip that doesn't loop), and their curves with them.
    host.bounds = curveEdits::Part{0, std::numeric_limits<Tick>::max() / 4};
    host.span = curveSpanPx(curve);
    return host;
}

bool NoteGrid::noteCurveClick(Vec pos, int button, Modifiers mods) {
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || !owner.editingNoteCurve() || button != GLFW_MOUSE_BUTTON_RIGHT)
        return false;
    BendHit hit = noteCurveHit(pos);
    NoteId under = hit.id;
    if (!under.valid())
        under = hitAt(pos).id;
    std::function<void()> deletePoint;
    if (hit.point >= 0 && !hit.segment) {
        expr::Curve on = *curve;
        deletePoint = [this, hit, on] { removeCurvePoint(hit, on); };
    }
    std::function<void()> addPoint;
    if (!deletePoint && under.valid())
        addPoint = [this, pos] { addCurvePoint(pos); };
    owner.openCurveTools(under, Tick(std::max(0.0, time().xToTick(pos.x))), deletePoint, addPoint);
    return true;
}

CursorShape NoteGrid::noteCurveCursor(Vec pos, Modifiers mods) {
    using namespace theme::metrics;
    std::optional<expr::Curve> curve = curveOnNotes();
    CurveHandles h = curveHandles();
    const EditorState& state = ctx.state();
    if (h.shape.live) {
        ShapeHandles::Grip grip = h.shape.at(pos);
        bool free = grip == ShapeHandles::Grip::Body || grip == ShapeHandles::Grip::None;
        return free && nextNoteAt(pos).valid() ? CursorShape::Hand : gripCursor(grip);
    }
    if (state.armedShape)
        return CursorShape::Crosshair;
    if (ShapeHandles::Grip chip = h.shape.chipAt(pos); chip != ShapeHandles::Grip::None)
        return gripCursor(chip);
    if (h.grip.size.x > 0 && h.grip.grow(Vec(2, kNoteCurveGripHit)).contains(pos))
        return CursorShape::ResizeV;
    switch (state.tool) {
    case Tool::Erase:
        return CursorShape::NotAllowed;
    case Tool::Draw:
    case Tool::Paint:
        return CursorShape::Crosshair;
    default:
        break;
    }
    if (curve) {
        if (ShapeHandles::Grip frame = h.shape.frameAt(pos); frame != ShapeHandles::Grip::None)
            return gripCursor(frame);
        BendHit hit = noteCurveHit(pos);
        bool onPoint = hit.any() && hit.point >= 0 && !hit.segment;
        bool inCrowd = onPoint && !mods.shift && pointInCrowd(hit.id, hit.point, *curve);
        if (onPoint && !inCrowd)
            return CursorShape::Move;
        ShapeHandles::Grip grip = mods.shift ? ShapeHandles::Grip::None : h.shape.at(pos);
        if (grip != ShapeHandles::Grip::None && (grip != ShapeHandles::Grip::Body || !hit.segment))
            return gripCursor(grip);
        if (hit.any() && !inCrowd)
            return hit.segment      ? CursorShape::ResizeV
                   : hit.point >= 0 ? CursorShape::Move
                   : curveNear(pos) ? CursorShape::AddPoint
                                    : CursorShape::Arrow;
    }
    return CursorShape::Arrow;
}

// ---- Drawing ------------------------------------------------------------------------------------------------

bool NoteGrid::curveInView() {
    // With Velocity or another note value in the lower pane, its curve would only be left over from before.
    const EditorState& state = ctx.state();
    return owner.editingNoteCurve() || state.lowerLane != 0 || curveOf(state.noteLane).has_value();
}

std::optional<Vec> NoteGrid::pointerOnCurves() {
    if (hasGesture())
        return localMouse();
    return hovering ? std::optional<Vec>(hoverPos) : std::nullopt;
}

void NoteGrid::drawNoteCurves(NVGcontext* vg) {
    std::optional<expr::Curve> curveOpt = curveOnNotes();
    // Pitch is drawn by drawBends, at the pitch it plays.
    if (!curveOpt || *curveOpt == expr::Curve::Pitch || !curveInView())
        return;
    expr::Curve curve = *curveOpt;
    const theme::Palette& c = theme::colors();
    TimeAxis& t = time();
    const Track* track = owner.track();
    bool editing = owner.editingNoteCurve();
    NVGcolor line = nvgLerpRGBA(theme::track(track ? track->color : 0x9AA1AB), c.text0, 0.55f);
    if (!editing)
        line = nvgTransRGBAf(line, 0.45f);
    CurveY yOf = noteCurveY(curve);
    float restValue = curveRest(track, curve);
    const EditorState& state = ctx.state();
    const LiveCurveShape* live = state.liveShape && state.liveShape->noteCurve ? &*state.liveShape : nullptr;
    double right = t.right();
    // Every note's line goes into one of two paths (playing and muted notes), so a clip full of curves costs a few
    // strokes a frame, not a few per note (DESIGN §18). While it is edited, drawCurveLines draws the line; the points
    // go on top.
    if (editing) {
        IdSet reached = noteCurveActions::reached(ctx);
        draw::CurvePoints marks(vg, pointerOnCurves(), c.bg0);
        for (const Note& n : owner.notes()) {
            if (double(n.start) > right)
                break;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            bool shaped = live && noteCurves::reaches(live->notes, n.id) && n.end() > live->shape.part.from &&
                          n.start < live->shape.part.to;
            if (points.empty() || shaped || double(n.end()) < t.left())
                continue;
            float x0 = float(t.tickToX(double(n.start))), width = float(t.tickToX(double(n.end()))) - x0;
            bool out = !noteCurves::reaches(reached, n.id);
            // On a note the edit doesn't reach, points would only look as if they could be moved.
            if (out || width < theme::metrics::kNoteCurvePointMinWidth)
                continue;
            for (size_t i = 0; i < points.size(); i++) {
                const ExprPoint& p = points[i];
                bool picked = owner.pointLit(n, curve, p);
                float x = x0 + p.pos * width;
                float room = draw::roomFor(x, i > 0 ? x0 + points[i - 1].pos * width : x - box.size.x,
                                           i + 1 < points.size() ? x0 + points[i + 1].pos * width : x + box.size.x);
                marks.add(Vec(x, float(yOf(n, p.value))), room, picked ? c.select : line,
                          picked ? draw::CurvePoints::Look::Picked : draw::CurvePoints::Look::Plain,
                          p.curve == CurveType::Hold);
            }
        }
        marks.draw();
        return;
    }
    for (bool muted : {false, true}) {
        nvgBeginPath(vg);
        bool any = false;
        for (const Note& n : owner.notes()) {
            if (double(n.start) > right)
                break;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            if (double(n.end()) < t.left() || n.muted != muted || points.empty())
                continue;
            float x0 = float(t.tickToX(double(n.start))), x1 = float(t.tickToX(double(n.end())));
            float width = x1 - x0;
            // Over the note's whole length, also where the curve rests on the note: it reads as one line.
            float step = noteCurveStep(2, width, points, nullptr, 0);
            sampleNoteCurve(points, x0, x1, 0, box.size.x, step, [&](float x, bool first) {
                float y = float(yOf(n, expressionAt(points, width > 0 ? (x - x0) / width : 0, restValue)));
                first ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
            });
            any = true;
        }
        if (!any)
            continue;
        nvgStrokeColor(vg, muted ? nvgTransRGBAf(line, 0.4f) : line);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
}

void NoteGrid::drawCurveLines(NVGcontext* vg) {
    std::optional<expr::Curve> curveOpt = curveOnNotes();
    if (!curveOpt || curveFocus <= 0)
        return;
    using namespace theme::metrics;
    expr::Curve curve = *curveOpt;
    const theme::Palette& c = theme::colors();
    TimeAxis& t = time();
    const Track* track = owner.track();
    NVGcolor color = theme::track(track ? track->color : 0x9AA1AB);
    NVGcolor line = nvgLerpRGBA(color, c.text0, 0.6f);
    CurveY yOf = noteCurveY(curve);
    float restValue = curveRest(track, curve);
    float restUnit = noteCurveActions::rest(ctx);
    IdSet reached = noteCurveActions::reached(ctx);
    const EditorState& state = ctx.state();
    const LiveCurveShape* live = state.liveShape && state.liveShape->noteCurve == curve ? &*state.liveShape : nullptr;
    float partWidth =
        live ? float(t.tickToX(double(live->shape.part.to)) - t.tickToX(double(live->shape.part.from))) : 0;
    double right = t.right();
    // One path per kind of note, so a clip full of curves costs a few strokes a frame (DESIGN §18). Resting: nothing
    // drawn on it yet, so a flat line shows where a curve would start from.
    enum Kind { Out, Resting, Curved };
    auto trace = [&](Kind kind, bool closed) {
        nvgBeginPath(vg);
        bool any = false;
        for (const Note& n : owner.notes()) {
            if (double(n.start) > right)
                break;
            if (double(n.end()) < t.left())
                continue;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            bool shaped = live && noteCurves::reaches(live->notes, n.id) && n.end() > live->shape.part.from &&
                          n.start < live->shape.part.to;
            bool flat = points.empty() && !shaped;
            bool out = n.muted || !noteCurves::reaches(reached, n.id);
            if (kind != (out ? Out : flat ? Resting : Curved) || (closed && flat))
                continue;
            float x0 = float(t.tickToX(double(n.start))), x1 = float(t.tickToX(double(n.end())));
            float width = x1 - x0;
            float base = float(yOf(n, restValue));
            any = true;
            if (flat) {
                nvgMoveTo(vg, std::max(x0, -2.f), base);
                nvgLineTo(vg, std::min(x1 - 1, box.size.x + 2), base); // a note's body ends 1 px early too
                continue;
            }
            float last = x0;
            float step = noteCurveStep(2, width, points, shaped ? &live->shape : nullptr, partWidth);
            sampleNoteCurve(points, x0, x1, 0, box.size.x, step, [&](float x, bool first) {
                float pos = width > 0 ? (x - x0) / width : 0;
                float value = expressionAt(points, pos, restValue);
                if (shaped) {
                    double tick = double(n.start) + double(pos) * double(n.length);
                    float unit = curveEdits::withShape(live->shape, tick, noteCurves::toUnit(curve, value), restUnit);
                    value = noteCurves::fromUnit(curve, unit);
                }
                float y = float(yOf(n, value));
                if (first && closed) {
                    nvgMoveTo(vg, x, base);
                    nvgLineTo(vg, x, y);
                } else if (first) {
                    nvgMoveTo(vg, x, y);
                } else {
                    nvgLineTo(vg, x, y);
                }
                last = x;
            });
            if (closed) {
                nvgLineTo(vg, last, base);
                nvgClosePath(vg);
            }
        }
        return any;
    };
    for (Kind kind : {Out, Resting, Curved}) {
        if (kind != Resting && trace(kind, true)) {
            nvgFillColor(vg, nvgTransRGBAf(color, (kind == Curved ? 0.3f : 0.1f) * curveFocus));
            nvgFill(vg);
        }
        if (!trace(kind, false))
            continue;
        nvgLineJoin(vg, NVG_ROUND);
        nvgLineCap(vg, NVG_ROUND);
        if (kind == Curved) {
            // A dark edge keeps the line clear over grid lines and other notes.
            nvgStrokeColor(vg, nvgTransRGBAf(c.bg0, 0.6f * curveFocus));
            nvgStrokeWidth(vg, kCurveLine + 2);
            nvgStroke(vg);
        }
        nvgStrokeColor(vg, nvgTransRGBAf(line, (kind == Curved ? 1.f : kind == Resting ? 0.75f : 0.3f) * curveFocus));
        nvgStrokeWidth(vg, kind == Curved ? kCurveLine : 1.25f);
        nvgStroke(vg);
        nvgLineJoin(vg, NVG_MITER);
        nvgLineCap(vg, NVG_BUTT);
    }
}

void NoteGrid::drawCurveHandles(NVGcontext* vg) {
    using namespace theme::metrics;
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || !owner.editingNoteCurve())
        return;
    const theme::Palette& c = theme::colors();
    const EditorState& state = ctx.state();
    CurveHandles h = curveHandles();
    // The box around the hovered note's curve, or its whole range while drawing, and the grip that sets the height.
    if (h.grip.size.x > 0) {
        RangeBox b = rangeBoxAt(hoverPos);
        draw::roundedRectStroke(vg, b.rect, 0, nvgTransRGBAf(c.text1, 0.35f), 1);
        draw::roundedRect(vg, h.grip, 1.5f, c.text1);
        if (b.whole) {
            const expr::Info& range = expr::info(*curve);
            // The strip above already names the curve, so only the value shows.
            size_t name = curveName(owner.track(), *curve).size() + 1;
            draw::TextStyle style{theme::fonts::mono(), kTextRuler, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
            draw::text(vg, style, b.rect.pos.x + 4, b.rect.pos.y + 3,
                       curveValueText(owner.track(), *curve, range.max).substr(name));
            // A range that starts at the note's line needs no value there: it would sit on the note.
            if (noteCurveActions::rest(ctx) > 0.02f) {
                style.align = NVG_ALIGN_LEFT | NVG_ALIGN_BOTTOM;
                draw::text(vg, style, b.rect.pos.x + 4, b.rect.getBottom() - 2,
                           curveValueText(owner.track(), *curve, range.min).substr(name));
            }
        }
    }
    const LiveCurveShape* live = h.shape.live ? &*state.liveShape : nullptr;
    drawPartBand(vg, h.shape);
    if (hoveredChange(ctx, CurveTarget::Notes)) {
        CurveY yOf = noteCurveY(*curve);
        float restValue = curveRest(owner.track(), *curve);
        for (const Note& n : noteCurveActions::notes(ctx)) {
            float x0 = float(time().tickToX(double(n.start))), width = float(time().tickToX(double(n.end()))) - x0;
            if (width <= 0 || x0 > box.size.x || x0 + width < 0)
                continue;
            const std::vector<ExprPoint>& points = expr::points(n, *curve);
            drawReach(
                vg, owner.hoveredReach(n, *curve), [this](double t) { return float(time().tickToX(t)); },
                [&](float x) { return float(yOf(n, expressionAt(points, (x - x0) / width, restValue))); }, 0,
                box.size.x);
        }
    }
    if (hovering && !hasGesture() && !live && *curve != expr::Curve::Pitch) // drawBends shows Pitch's
        drawHoveredPoint(vg, noteCurveHit(hoverPos), *curve, noteCurveY(*curve), c.text1);
    drawShapeHandles(vg, h.shape, live ? &live->shape : nullptr,
                     live ? noteCurveActions::unitText(owner.track(), *curve, live->shape.depth) : "");
}

} // namespace tessera
