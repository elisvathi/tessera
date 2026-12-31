// The curve toolbox in the piano roll's lower lane (docs/DECISIONS.md §237): the lane shows the curve the notes show,
// all notes on one scale, and takes the same tools: Select picks a part of time, Draw and Erase write every note under
// the pointer (only the picked ones when some are), and a live shape has its handles here.
#include "../../model/NoteCurveEdits.hpp"
#include "../../model/NoteCurves.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/NoteGestures.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Snap.hpp"
#include "AutomationEditor.hpp"
#include "ExpressionLane.hpp"
#include "NoteGrid.hpp"
#include "PianoRoll.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace tessera {

using edits::IdSet;
using edits::NoteList;
using rack::math::Rect;
using rack::math::Vec;

namespace {

/// The notes that sound at `tick`.
IdSet notesAt(const NoteList& notes, double tick) {
    IdSet out;
    for (const Note& n : notes)
        if (double(n.start) <= tick && tick < double(n.end()))
            out.insert(n.id);
    return out;
}

/// The notes an edit that starts at `tick` works on: the picked ones, or, where none of them sounds, the ones that do,
/// which get picked. So a press on a faded note never does nothing. Empty: every note.
IdSet reachAt(PianoRollView& view, double tick) {
    IdSet picked = noteCurveActions::reached(view.context());
    if (picked.empty())
        return picked;
    IdSet here = notesAt(view.committedNotes(), tick);
    bool any = std::any_of(here.begin(), here.end(), [&](NoteId id) { return picked.count(id) > 0; });
    if (here.empty() || any)
        return picked;
    view.context().state().noteCurve.part = curveEdits::Part();
    view.select(here);
    return here;
}

/// Picks a part of time across the lane (on the grid; Alt free). With a shape armed it goes on that part.
class LanePart : public DragGesture {
  public:
    LanePart(PianoRollView& view, Vec press, std::optional<curveEdits::ShapeKind> kind = std::nullopt)
        : view(view), kind(kind), pressTick(view.viewport.time.xToTick(press.x)),
          was(view.context().state().noteCurve.part), wasPicked(view.selectedIds()) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(pressTick, mods.alt), b = snapped(view.viewport.time.xToTick(pos.x), mods.alt);
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        // A part over none of the picked notes would change nothing: it picks the notes it is over instead.
        const NoteList& notes = view.committedNotes();
        IdSet next = wasPicked;
        if (!part.empty() && !next.empty() && !crosses(notes, next)) {
            next.clear();
            for (const Note& n : notes)
                if (!noteCurves::slice(n, part).empty())
                    next.insert(n.id);
        }
        if (next != view.selectedIds())
            view.select(next);
        NoteCurvePick& pick = view.context().state().noteCurve;
        pick.part = crosses(notes, next) ? part : curveEdits::Part{};
        pick.partNotes.clear();
        view.curvePoints.clear();
    }
    void commit() override {
        EditorState& state = view.context().state();
        if (!kind || state.noteCurve.part.empty())
            return; // over no note a shape stays armed, for another try
        state.armedShape.reset();
        noteCurveActions::placeShape(view.context(), *kind);
    }
    void cancel() override {
        view.context().state().noteCurve.part = was;
        view.select(wasPicked);
    }
    std::string readout() const override { return part.empty() ? "" : beatsText(part.to - part.from); }
    CursorShape cursor() const override { return kind ? CursorShape::Crosshair : CursorShape::IBeam; }
    bool autoScrollX() const override { return true; }

  private:
    Tick snapped(double tick, bool free) const {
        double step = free ? 0 : view.snapStep();
        return std::max<Tick>(0, step > 0 ? snapPosition(tick, step) : Tick(std::llround(tick)));
    }

    /// Whether the part crosses a note it would change: with none picked, any note.
    bool crosses(const NoteList& notes, const IdSet& picked) const {
        return !part.empty() && std::any_of(notes.begin(), notes.end(), [&](const Note& n) {
            return noteCurves::reaches(picked, n.id) && !noteCurves::slice(n, part).empty();
        });
    }

    PianoRollView& view;
    std::optional<curveEdits::ShapeKind> kind;
    double pressTick;
    curveEdits::Part was, part;
    IdSet wasPicked;
};

/// Draw (freehand) or Line (straight) in the lane: writes every reached note under the stroke, all with the same
/// values. A click adds one point. Erase, with `erase`: removes the points it sweeps over.
class LaneStroke : public DragGesture {
  public:
    LaneStroke(PianoRollView& view, ExpressionLane& lane, Vec press, bool straight, bool erase)
        : view(view), lane(lane), straight(straight), erase(erase), before(view.committedNotes()),
          pressTick(view.viewport.time.xToTick(press.x)), reach(reachAt(view, pressTick)),
          rest(noteCurveActions::rest(view.context())), pressUnit(unitAt(press.y)), last(pressTick) {
        samples[Tick(std::llround(pressTick))] = shown = pressUnit;
    }
    void update(Vec pos, Modifiers mods) override {
        double tick = view.viewport.time.xToTick(pos.x);
        shown = unitAt(pos.y);
        Tick now = Tick(std::llround(tick));
        if (straight || mods.shift) {
            samples.clear();
            samples[Tick(std::llround(pressTick))] = pressUnit;
        } else if (!erase) {
            // Drawing back over the stroke redraws it there.
            Tick from = Tick(std::llround(std::min(last, tick))), to = Tick(std::llround(std::max(last, tick)));
            if (to > from)
                samples.erase(samples.upper_bound(from), samples.lower_bound(to));
        }
        samples[now] = shown;
        last = tick;
        view.setPreview(apply(false));
    }
    void commit() override {
        EditorContext& ctx = view.context();
        std::string what = noteCurveActions::what(ctx);
        std::string name = (erase ? "Erase " : "Draw ") + what + (erase ? " points" : "");
        NoteList after = apply(true);
        if (!erase && samples.size() == 1) {
            after = before;
            for (NoteId id : notesAt(before, pressTick))
                if (noteCurves::reaches(reach, id))
                    after = noteCurves::addPoint(after, id, lane.curve, rest, samples.begin()->first, pressUnit,
                                                 ctx.state().pointKind);
            name = "Add " + what + " point";
            markPointAdded();
        }
        view.clearPreview();
        if (!(after == before))
            noteCurveActions::commit(ctx, name, before, after);
    }
    void cancel() override { view.clearPreview(); }
    std::string readout() const override { return erase ? "" : lane.describe(noteCurves::fromUnit(lane.curve, shown)); }
    CursorShape cursor() const override { return erase ? CursorShape::NotAllowed : CursorShape::Crosshair; }
    bool autoScrollX() const override { return true; }

  private:
    float unitAt(float y) const { return noteCurves::toUnit(lane.curve, lane.valueAt(y)); }
    /// The notes with the stroke on them. `clean` turns it into a few clean points, as on a lane.
    NoteList apply(bool clean) const {
        if (samples.size() < 2)
            return before;
        if (erase)
            return noteCurves::erasePoints(before, reach, lane.curve, rest, samples.begin()->first,
                                           samples.rbegin()->first);
        curveEdits::Points run;
        for (const auto& [t, unit] : samples) {
            AutoPoint p;
            p.t = t;
            p.value = unit;
            run.push_back(p);
        }
        if (clean && run.size() > 2)
            run = autoEdits::fitCurves(run, 0.004f);
        Tick slack = Tick(theme::metrics::kEdgeHit * 1.5 / std::max(1e-9, view.viewport.time.pxPerTick()));
        NoteList out = before;
        for (const Note& n : before)
            if (noteCurves::reaches(reach, n.id) && n.start < run.back().t && n.end() > run.front().t)
                out =
                    noteCurves::strokeNotes(out, IdSet{n.id}, lane.curve, rest, noteCurves::reachEdges(run, n, slack));
        return out;
    }

    PianoRollView& view;
    ExpressionLane& lane;
    bool straight, erase;
    NoteList before;
    double pressTick;
    IdSet reach;
    float rest, pressUnit, shown = 0;
    double last;
    std::map<Tick, float> samples;
};

} // namespace

bool ExpressionLane::hasTools() { return !focus.valid() && owner.editingNoteCurve() && owner.notesCurve() == curve; }

float ExpressionLane::spanPx() const {
    float whole = noteCurves::fromUnit(curve, 1) - noteCurves::fromUnit(curve, 0);
    return std::max(1.f, (box.size.y - top() - kPad) * whole / std::max(1e-6f, high() - low()));
}

ShapeHandles ExpressionLane::noteHandles() {
    if (!hasTools() || !owner.curveToolsInLane())
        return ShapeHandles();
    const EditorState& state = ctx.state();
    const LiveCurveShape* live = state.liveShape && state.liveShape->noteCurve == curve ? &*state.liveShape : nullptr;
    const curveEdits::Part& picked = live ? live->shape.part : state.noteCurve.part;
    if (picked.empty())
        return ShapeHandles();
    IdSet reach = live ? live->notes : noteCurveActions::reached(ctx);
    curveEdits::Part part = live ? picked : noteCurves::boxed(owner.notes(), reach, picked).part;
    HandleTarget target;
    target.rest = noteCurveActions::rest(ctx);
    target.live = live ? &live->shape : nullptr;
    target.part = &part;
    float restValue = curveRest(owner.track(), curve);
    curveEdits::Extent e;
    int count = 0;
    for (const Note& n : owner.notes()) {
        curveEdits::Part slice = noteCurves::reaches(reach, n.id) ? noteCurves::slice(n, part) : curveEdits::Part{};
        if (slice.empty())
            continue;
        curveEdits::Extent own = noteCurves::extentOn(n, curve, restValue, slice);
        e.add(own.lo);
        e.add(own.hi);
        count++;
    }
    if (count == 0)
        return ShapeHandles();
    if (live) {
        target.bothWays = curveEdits::swingsBothWays(e, live->shape);
        e = curveEdits::withSwing(e, live->shape, target.rest);
    }
    target.top = yFor(noteCurves::fromUnit(curve, e.hi));
    target.bottom = yFor(noteCurves::fromUnit(curve, e.lo));
    target.many = count > 1;
    target.box = count == 1 && state.tool == Tool::Pointer;
    const TimeAxis& t = axis();
    return layoutHandles(
        Rect(0, top(), box.size.x, box.size.y - top() - kPad), [&t](double tick) { return float(t.tickToX(tick)); },
        target);
}

std::unique_ptr<DragGesture> ExpressionLane::toolGesture(Vec pos, Modifiers mods) {
    using Grip = ShapeHandles::Grip;
    EditorState& state = ctx.state();
    EditorContext* c = &ctx;
    PianoRollView* view = &owner;
    // The first press down here brings the tools down; a shape's handles were up on the notes until now.
    if (!owner.curveToolsInLane())
        AutomationEditor::keepShape(ctx);
    owner.curveLaneFocus = true;
    if (!hasTools())
        owner.editNoteCurve(curve);

    double tick = axis().xToTick(pos.x);
    auto drag = [&] {
        ShapeDragHost host = owner.grid->curveDragHost(curve);
        host.span = spanPx();
        return host;
    };
    auto dragged = [&](Grip grip) {
        BoxDragHost host = owner.grid->curveBoxHost(curve);
        host.base.span = spanPx();
        return dragBox(host, pos, grip);
    };
    ShapeHandles h = noteHandles();
    if (h.live) {
        Grip grip = h.at(pos);
        if (grip == Grip::Cancel) {
            state.liveShape.reset();
            return nullptr;
        }
        if (grip != Grip::Keep && grip != Grip::None)
            return dragLiveShape(ctx, drag(), pos, grip);
        AutomationEditor::keepShape(ctx);
        // The same press can pick the next part; a click only keeps the shape.
        return grip == Grip::None && state.tool == Tool::Pointer
                   ? std::make_unique<ClickOrDrag>(std::make_unique<LanePart>(owner, pos), pos, nullptr)
                   : nullptr;
    }
    if (state.armedShape)
        return std::make_unique<ClickOrDrag>(std::make_unique<LanePart>(owner, pos, *state.armedShape), pos,
                                             [c] { c->state().armedShape.reset(); });
    if (h.chipAt(pos) == Grip::Scale)
        return dragged(Grip::Scale);
    if (state.tool == Tool::Erase || state.tool == Tool::Draw || state.tool == Tool::Paint)
        return std::make_unique<LaneStroke>(owner, *this, pos, state.lineTool, state.tool == Tool::Erase);

    // Select: the box, a point, a line, else a part of time.
    if (Grip frame = h.frameAt(pos); frame != Grip::None) {
        Hit on = hitTest(pos);
        NoteList notes = owner.committedNotes();
        auto n = std::find_if(notes.begin(), notes.end(), [&](const Note& x) { return x.id == on.note; });
        if (on.kind != Hit::Kind::Point || n == notes.end() || on.index >= expr::points(*n, curve).size())
            return dragged(frame);
        // A point on the box's side: a drag there is the box's, a click the point's.
        const ExprPoint& p = expr::points(*n, curve)[on.index];
        PianoRollView* view = &owner;
        expr::PointRef ref{n->id, p.pos, p.value};
        auto onClick = [view, ref, c = curve, shift = mods.shift] { view->pickCurvePoint(ref, c, shift); };
        return std::make_unique<ClickOrDrag>(dragged(frame), pos, onClick);
    }
    Grip grip = mods.shift ? Grip::None : h.at(pos); // Shift+drag always picks a part, inside the box too
    auto across = [&]() -> std::unique_ptr<DragGesture> {
        if (grip == Grip::Body)
            return dragged(grip);
        return std::make_unique<LanePart>(owner, pos);
    };
    Hit hit = hitTest(pos);
    if (hit.kind == Hit::Kind::Point && !mods.shift)
        if (std::optional<expr::PointRef> crowd = owner.grid->pointInCrowd(hit.note, int(hit.index), curve)) {
            // One of many points too close to aim at: sideways picks a part, as on the line, and a click picks it.
            auto pick = [view, ref = *crowd, on = curve] { view->pickCurvePoint(ref, on, false); };
            return std::make_unique<DragEitherWay>(across(), pointGesture(hit, pos, mods), pos, pick);
        }
    if (hit.kind == Hit::Kind::Point || hit.kind == Hit::Kind::Bend)
        return pointGesture(hit, pos, mods);
    if (!h.box && (grip == Grip::From || grip == Grip::To))
        return dragPartEdge(drag(), grip == Grip::From);
    if (isBoxGrip(grip) && grip != Grip::Body)
        return dragged(grip);
    if (hit.kind == Hit::Kind::Span) {
        ExpressionLane* lane = this;
        NoteId note = hit.note;
        auto add = [lane, note, tick] { lane->addPointOn(note, tick); };
        if (grip == Grip::Body)
            return std::make_unique<ClickOrDrag>(across(), pos, add);
        return std::make_unique<DragEitherWay>(across(), pointGesture(hit, pos, mods), pos, add);
    }
    // A click beside the curves goes on with the faded notes there, or lets go of everything.
    auto click = [c, view, tick] {
        IdSet picked = view->selectedIds(), here = notesAt(view->committedNotes(), tick);
        bool faded =
            !picked.empty() && std::none_of(here.begin(), here.end(), [&](NoteId id) { return picked.count(id) > 0; });
        c->state().noteCurve.part = curveEdits::Part();
        view->curvePoints.clear();
        view->select(faded ? here : IdSet{});
    };
    return std::make_unique<ClickOrDrag>(across(), pos, click);
}

void ExpressionLane::addPointOn(NoteId note, double tick) {
    NoteList before = owner.committedNotes();
    NoteList after = noteCurves::addPoint(before, note, curve, noteCurveActions::rest(ctx), Tick(std::llround(tick)),
                                          std::nullopt, ctx.state().pointKind);
    if (!(after == before))
        noteCurveActions::commit(ctx, "Add " + noteCurveActions::what(ctx) + " point", before, after);
    owner.pickAddedPoint(before, after, curve);
    markPointAdded();
}

void ExpressionLane::addPointsAt(Vec pos) {
    double tick = axis().xToTick(pos.x);
    float unit = noteCurves::toUnit(curve, valueAt(pos.y));
    IdSet reach = noteCurveActions::reached(ctx);
    NoteList before = owner.committedNotes(), after = before;
    for (NoteId id : notesAt(before, tick))
        if (noteCurves::reaches(reach, id))
            after = noteCurves::addPoint(after, id, curve, noteCurveActions::rest(ctx), Tick(std::llround(tick)), unit,
                                         ctx.state().pointKind);
    if (after == before)
        return;
    noteCurveActions::commit(ctx, "Add " + noteCurveActions::what(ctx) + " point", before, after);
    owner.pickAddedPoint(before, after, curve);
    markPointAdded();
}

CursorShape ExpressionLane::toolCursor(Vec pos, Modifiers mods) {
    using Grip = ShapeHandles::Grip;
    const EditorState& state = ctx.state();
    ShapeHandles h = noteHandles();
    if (h.live)
        return gripCursor(h.at(pos));
    bool tools = hasTools();
    if (tools && state.armedShape)
        return CursorShape::Crosshair;
    if (Grip chip = h.chipAt(pos); chip != Grip::None)
        return gripCursor(chip);
    if (tools && state.tool == Tool::Erase)
        return CursorShape::NotAllowed;
    if (tools && (state.tool == Tool::Draw || state.tool == Tool::Paint))
        return CursorShape::Crosshair;
    if (Grip frame = h.frameAt(pos); frame != Grip::None)
        return gripCursor(frame);
    Hit hit = hitTest(pos);
    switch (hit.kind) {
    case Hit::Kind::Point:
        if (!mods.shift && owner.grid->pointInCrowd(hit.note, int(hit.index), curve))
            break;
        return CursorShape::Move;
    case Hit::Kind::Bend:
        return CursorShape::ResizeV;
    case Hit::Kind::Span:
        return CursorShape::AddPoint;
    default:
        break;
    }
    Grip grip = mods.shift ? Grip::None : h.at(pos);
    return grip == Grip::None ? CursorShape::Arrow : gripCursor(grip);
}

} // namespace tessera
