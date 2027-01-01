#include "AutomationEditor.hpp"

#include "../interaction/PointReach.hpp"

#include "../../model/LaneModulators.hpp"
#include "../../model/Render.hpp"
#include "../../model/ShapeMemory.hpp"
#include "../../model/TempoMap.hpp"

#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/CurveCanvas.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/ShapeHandles.hpp"
#include "../editing/TrackActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Snap.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/VoltageRangeMenu.hpp"
#include "AudioClipDraw.hpp"

#include <map>

namespace tessera {

using autoEdits::Points;
using autoEdits::Selection;
using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kSegmentHit = 5;
constexpr float kMinHandleSegment = 18; // px: narrower segments show no bend handle
constexpr float kTensionPerPx = 1.f / 60;
constexpr float kHintClear = 14;         // from the line to the hint of an empty lane
constexpr float kDash = 6, kDashGap = 5; // the line of a clip that doesn't move the control yet
constexpr float kFineFactor = 0.1f;
constexpr float kNudge = 0.01f;
constexpr float kDrawTolerancePx = 1.5f;

/// Points copied with Ctrl/Cmd+C, times relative to the first.
Points& clipboard() {
    static Points points;
    return points;
}

/// The value of a point list at t (for drawing previews and inserting on the curve).
float valueOf(const Points& points, double t, float rest, size_t& cursor) {
    return evaluateAt(points, t, cursor, rest);
}

Tick snapped(double tick, double step, bool free) {
    return free || step <= 0 ? Tick(std::llround(tick)) : snapPosition(tick, step);
}

/// A tick on the lane's grid: the song's, with its time signature changes, or the plain step.
Tick snapped(double tick, const LaneFrame& frame, bool free) {
    if (frame.grid && !free && frame.snap > 0)
        return frame.grid->snap(tick);
    return snapped(tick, frame.snap, free);
}

/// Shared by the gestures below: the starting points and the press in lane terms.
class LaneGesture : public DragGesture {
  public:
    LaneGesture(AutomationEditor& editor, const LaneFrame& frame)
        : editor(editor), frame(frame), before(editor.points(frame)) {}
    void cancel() override { editor.clearPreview(); }
    bool autoScrollX() const override { return true; }

  protected:
    AutomationEditor& editor;
    LaneFrame frame;
    Points before;
};

class MovePoints : public LaneGesture {
  public:
    MovePoints(AutomationEditor& e, const LaneFrame& f, Vec press, size_t grabbed)
        : LaneGesture(e, f), selected(e.selection(f)), anchor(before[grabbed]), pressTick(e.tickAt(f, press.x)),
          pressValue(e.valueAt(f, press.y)) {}

    void update(Vec pos, Modifiers mods) override {
        double dt = editor.tickAt(frame, pos.x) - pressTick;
        float dv = editor.valueAt(frame, pos.y) - pressValue;
        if (mods.shift) {
            // Shift: one axis only, and the value moves finely.
            double dx = dt * frame.time->pxPerTick(), dy = double(dv) * frame.rect.size.y;
            if (std::fabs(dx) > std::fabs(dy))
                dv = 0;
            else
                dt = 0, dv *= kFineFactor;
        }
        delta = snapped(double(anchor.t) + dt, frame, mods.alt) - anchor.t;
        value = dv;
        result = autoEdits::movePoints(before, selected, delta, value, &moved);
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (delta != 0 || value != 0)
            editor.commit(frame, result, "Move automation points", moved);
    }
    std::string readout() const override { return editor.valueText(frame, std::clamp(anchor.value + value, 0.f, 1.f)); }
    CursorShape cursor() const override { return CursorShape::Move; }

  private:
    Selection selected, moved;
    AutoPoint anchor;
    double pressTick;
    float pressValue;
    Tick delta = 0;
    float value = 0;
    Points result;
};

/// Drag the bend handle of a segment: its tension follows the mouse (up bends it up).
class BendSegment : public LaneGesture {
  public:
    BendSegment(AutomationEditor& e, const LaneFrame& f, Vec press, size_t segment)
        : LaneGesture(e, f), segment(segment), pressY(press.y), start(before[segment].tension) {
        const AutoPoint& a = before[segment];
        const AutoPoint& b = before[segment + 1];
        // Positive tension lifts a rising segment and drops a falling one, so dragging up means more for rising.
        direction = b.value < a.value ? -1.f : 1.f;
    }
    void update(Vec pos, Modifiers mods) override {
        float scale = mods.shift ? kFineFactor : 1.f;
        tension = std::clamp(start + (pressY - pos.y) * kTensionPerPx * scale * direction, -1.f, 1.f);
        result = before;
        if (result[segment].curve == CurveType::Hold)
            result[segment].curve = CurveType::Linear;
        result[segment].tension = tension;
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (!(result == before))
            editor.commit(frame, result, "Bend automation curve", editor.selection(frame));
    }
    std::string readout() const override {
        char text[32];
        snprintf(text, sizeof(text), "Bend %+.0f%%", tension * 100);
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }
    bool autoScrollX() const override { return false; }

  private:
    size_t segment;
    float pressY, start, direction = 1, tension = 0;
    Points result;
};

/// Ctrl/Cmd+drag on a segment: both its points move up and down together.
class MoveSegment : public LaneGesture {
  public:
    MoveSegment(AutomationEditor& e, const LaneFrame& f, Vec press, size_t segment)
        : LaneGesture(e, f), segment(segment), pressValue(e.valueAt(f, press.y)) {}
    void update(Vec pos, Modifiers mods) override {
        dv = (editor.valueAt(frame, pos.y) - pressValue) * (mods.shift ? kFineFactor : 1.f);
        result = autoEdits::movePoints(before, {segment, segment + 1}, 0, dv);
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (dv != 0)
            editor.commit(frame, result, "Move automation segment", {segment, segment + 1});
    }
    std::string readout() const override {
        return editor.valueText(frame, std::clamp(before[segment].value + dv, 0.f, 1.f));
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }
    bool autoScrollX() const override { return false; }

  private:
    size_t segment;
    float pressValue, dv = 0;
    Points result;
};

/// Pointer drag from empty space: selects the points inside the box (Shift adds).
class SelectBox : public LaneGesture {
  public:
    SelectBox(AutomationEditor& e, const LaneFrame& f, Vec press, bool add)
        : LaneGesture(e, f), pressTick(e.tickAt(f, press.x)), pressY(press.y),
          base(add ? e.selection(f) : Selection{}) {}
    void update(Vec pos, Modifiers mods) override {
        current = pos;
        double t0 = std::min(pressTick, editor.tickAt(frame, pos.x));
        double t1 = std::max(pressTick, editor.tickAt(frame, pos.x));
        float y0 = std::min(pressY, pos.y), y1 = std::max(pressY, pos.y);
        Selection s = base;
        for (size_t i = 0; i < before.size(); i++) {
            float y = editor.yOf(frame, before[i].value);
            if (double(before[i].t) >= t0 && double(before[i].t) <= t1 && y >= y0 - 2 && y <= y1 + 2)
                s.insert(i);
        }
        editor.select(frame, s);
    }
    void drawOverlay(NVGcontext* vg) override {
        const theme::Palette& c = theme::colors();
        float x0 = editor.xOf(frame, pressTick);
        Rect r(std::min(x0, current.x), std::min(pressY, current.y), std::fabs(current.x - x0),
               std::fabs(current.y - pressY));
        nvgBeginPath(vg);
        nvgRect(vg, r.pos.x, r.pos.y, r.size.x, r.size.y);
        nvgFillColor(vg, nvgTransRGBAf(c.select, 0.15f));
        nvgFill(vg);
        nvgStrokeColor(vg, c.select);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
    void cancel() override { editor.select(frame, base); }

  private:
    double pressTick;
    float pressY;
    Selection base;
    Vec current;
};

/// Draw tool: freehand, thinned to few points on release. With Alt, a straight line.
class DrawCurve : public LaneGesture {
  public:
    DrawCurve(AutomationEditor& e, const LaneFrame& f, Vec press)
        : LaneGesture(e, f), pressTick(e.tickAt(f, press.x)), pressValue(e.valueAt(f, press.y)) {
        add(press);
    }
    void update(Vec pos, Modifiers mods) override {
        line = mods.shift || mods.alt || editor.ctx.state().lineTool;
        if (line) {
            Tick a = snapped(pressTick, frame, false), b = snapped(editor.tickAt(frame, pos.x), frame, false);
            AutoPoint p0, p1;
            p0.t = std::min(a, b);
            p1.t = std::max(a, b);
            p0.value = a <= b ? pressValue : editor.valueAt(frame, pos.y);
            p1.value = a <= b ? editor.valueAt(frame, pos.y) : pressValue;
            result = autoEdits::replaceRange(before, p0.t, p1.t, {p0, p1});
        } else {
            // Fill the gap from the last position, so fast strokes leave no holes.
            Vec from = last;
            int steps = std::max(1, int(std::fabs(pos.x - from.x) / 2));
            for (int i = 1; i <= steps; i++)
                add(from.plus(pos.minus(from).mult(float(i) / float(steps))));
            Points drawn;
            for (const auto& [t, v] : samples) {
                AutoPoint p;
                p.t = t;
                p.value = v;
                drawn.push_back(p);
            }
            float tolerance = kDrawTolerancePx / std::max(1.f, frame.rect.size.y - 2 * AutomationEditor::kPad);
            drawn = autoEdits::simplify(drawn, tolerance);
            if (editor.stepped(frame))
                for (AutoPoint& p : drawn)
                    p.curve = CurveType::Hold;
            result = autoEdits::replaceRange(before, samples.begin()->first, samples.rbegin()->first, drawn);
        }
        last = pos;
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (!result.empty() || !before.empty())
            editor.commit(frame, result, line ? "Draw automation line" : "Draw automation", {});
        if (samples.size() == 1)
            markPointAdded();
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    void add(Vec p) {
        Tick t = std::max<Tick>(0, Tick(std::llround(editor.tickAt(frame, p.x))));
        samples[t] = editor.valueAt(frame, p.y);
        last = p;
    }
    double pressTick;
    float pressValue;
    std::map<Tick, float> samples;
    Vec last;
    bool line = false;
    Points result;
};

/// Paint tool: held steps at each grid division the pointer crosses (stepped modulation).
class PaintSteps : public LaneGesture {
  public:
    PaintSteps(AutomationEditor& e, const LaneFrame& f, Vec press) : LaneGesture(e, f) { update(press, Modifiers()); }
    void update(Vec pos, Modifiers mods) override {
        double step = frame.snap > 0 ? frame.snap : double(kPpq / 4);
        Tick cell = std::max<Tick>(0, gridLineBefore(editor.tickAt(frame, pos.x), step));
        if (lastCell < 0)
            lastCell = cell;
        for (Tick c = std::min(lastCell, cell); c <= std::max(lastCell, cell); c = nextGridLine(c, step))
            if (!cells.count(c))
                cells[c] = editor.valueAt(frame, pos.y);
        cells[cell] = editor.valueAt(frame, pos.y);
        lastCell = cell;
        Points drawn;
        for (const auto& [t, v] : cells) {
            AutoPoint p;
            p.t = t;
            p.value = v;
            p.curve = CurveType::Hold;
            drawn.push_back(p);
        }
        // The step after the last painted cell goes back to the curve that was there.
        size_t cursor = 0;
        AutoPoint end;
        end.t = nextGridLine(cells.rbegin()->first, step);
        end.value = valueOf(
            before, double(end.t),
            editor.lane(frame) ? AutomationEditor::restOf(editor.ctx, frame.owner, *editor.lane(frame)) : 0, cursor);
        drawn.push_back(end);
        result = autoEdits::replaceRange(before, cells.begin()->first, end.t, drawn);
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        editor.commit(frame, result, "Paint automation steps", {});
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    std::map<Tick, float> cells;
    Tick lastCell = -1;
    Points result;
};

/// Erase tool: points the pointer passes over are deleted.
class ErasePoints : public LaneGesture {
  public:
    ErasePoints(AutomationEditor& e, const LaneFrame& f, Vec press) : LaneGesture(e, f) { update(press, Modifiers()); }
    void update(Vec pos, Modifiers mods) override {
        for (size_t i = 0; i < before.size(); i++) {
            Vec p(editor.xOf(frame, double(before[i].t)), editor.yOf(frame, before[i].value));
            if (std::fabs(p.x - pos.x) <= AutomationEditor::kPointHit &&
                std::fabs(p.y - pos.y) <= AutomationEditor::kPointHit * 2)
                gone.insert(i);
        }
        editor.setPreview(frame, autoEdits::deletePoints(before, gone));
    }
    void commit() override {
        editor.clearPreview();
        if (!gone.empty())
            editor.commit(frame, autoEdits::deletePoints(before, gone), "Erase automation points", {});
    }
    CursorShape cursor() const override { return CursorShape::NotAllowed; }

  private:
    Selection gone;
};

/// An armed shape: drag across the lane to pick the part it goes on (on the grid; Alt free), then its handles show.
class PlaceShape : public LaneGesture {
  public:
    PlaceShape(AutomationEditor& e, const LaneFrame& f, Vec press, curveEdits::ShapeKind kind)
        : LaneGesture(e, f), kind(kind), pressTick(e.tickAt(f, press.x)), was(e.ctx.state().autoSelection) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = std::max<Tick>(0, snapped(pressTick, frame, mods.alt));
        Tick b = std::max<Tick>(0, snapped(editor.tickAt(frame, pos.x), frame, mods.alt));
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        editor.pickPart(frame, part);
    }
    void commit() override {
        editor.ctx.state().armedShape.reset();
        if (!part.empty())
            AutomationEditor::startShape(editor.ctx, frame.owner, frame.lane, kind, part);
    }
    void cancel() override { editor.ctx.state().autoSelection = was; }
    std::string readout() const override {
        return std::string(curveEdits::shapeName(kind)) + " on " + beatsText(part.to - part.from);
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    curveEdits::ShapeKind kind;
    double pressTick;
    AutoSelection was;
    curveEdits::Part part;
};

/// Select tool drag from empty space: picks a part of the lane, on the grid (Alt: free), and the points in it.
class PickPart : public LaneGesture {
  public:
    PickPart(AutomationEditor& e, const LaneFrame& f, Vec press)
        : LaneGesture(e, f), pressTick(e.tickAt(f, press.x)), was(e.ctx.state().autoSelection) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = std::max<Tick>(0, snapped(pressTick, frame, mods.alt));
        Tick b = std::max<Tick>(0, snapped(editor.tickAt(frame, pos.x), frame, mods.alt));
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        editor.pickPart(frame, part);
    }
    void cancel() override { editor.ctx.state().autoSelection = was; }
    std::string readout() const override { return part.empty() ? std::string() : beatsText(part.to - part.from); }
    CursorShape cursor() const override { return CursorShape::IBeam; }

  private:
    double pressTick;
    AutoSelection was;
    curveEdits::Part part;
};

} // namespace

// ---- State ----------------------------------------------------------------------------------------------------

const AutomationEnvelope* AutomationEditor::laneAt(EditorContext& ctx, LaneOwner owner, AutomationId id) {
    TesseraModule* m = ctx.module();
    if (!m)
        return nullptr;
    if (const AutomationEnvelope* l = findLane(m->song(), owner, id))
        return l;
    const std::optional<PendingLane>& pending = ctx.state().pendingLane;
    return pending && pending->is(owner, id) ? &pending->lane : nullptr;
}

void AutomationEditor::storeLane(EditorContext& ctx, LaneOwner owner, const AutomationEnvelope& next,
                                 const std::string& name) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    if (findLane(m->song(), owner, next.id)) {
        m->perform(replaceLane(m->song(), owner, next, name));
        return;
    }
    if (next.points.empty())
        return;
    CommandPtr add = addLane(m->song(), owner, next);
    if (!add) {
        ctx.toast("This clip already has 8 automation lanes");
        return;
    }
    // The first curve and its lane are one undo step, named after what was drawn.
    auto step = std::make_unique<CompoundCommand>(name);
    step->add(std::move(add));
    m->perform(std::move(step));
}

float AutomationEditor::restOf(EditorContext& ctx, LaneOwner owner, const AutomationEnvelope& lane) {
    const std::optional<PendingLane>& pending = ctx.state().pendingLane;
    return lane.points.empty() && pending && pending->is(owner, lane.id) ? pending->now
                                                                         : laneRest(ctx.module()->song(), lane);
}

const AutomationEnvelope* AutomationEditor::lane(const LaneFrame& f) const {
    TesseraModule* m = ctx.module();
    return m ? laneAt(ctx, f.owner, f.lane) : nullptr;
}

const Points& AutomationEditor::points(const LaneFrame& f) const {
    static const Points none;
    if (preview && preview->first == f.lane)
        return preview->second;
    const AutomationEnvelope* l = lane(f);
    return l ? l->points : none;
}

void AutomationEditor::setPreview(const LaneFrame& f, Points p) { preview = std::make_pair(f.lane, std::move(p)); }

void AutomationEditor::commit(const LaneFrame& f, const Points& after, const std::string& name,
                              const Selection& selectAfter) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* l = lane(f);
    if (!m || !l)
        return;
    AutomationEnvelope next = *l;
    next.points = after;
    curveEdits::Part part = partOf(f) ? *partOf(f) : curveEdits::Part();
    storeLane(ctx, f.owner, next, name);
    select(f, selectAfter);
    ctx.state().autoSelection.part = part;
}

const curveEdits::Part* AutomationEditor::partOf(const LaneFrame& f) const {
    const AutoSelection& s = ctx.state().autoSelection;
    return s.on(f.owner, f.lane) && !s.part.empty() ? &s.part : nullptr;
}

void AutomationEditor::pickPart(const LaneFrame& f, curveEdits::Part part) {
    AutoSelection s{f.owner, f.lane, curveEdits::pointsIn(points(f), part), part};
    ctx.state().autoSelection = s;
}

curveEdits::Part AutomationEditor::boxedPart(const LaneFrame& f) const {
    if (const curveEdits::Part* part = partOf(f))
        return *part;
    // Points picked one by one, or with Shift+drag, get the same box around just them.
    Selection s = selection(f);
    const Points& p = points(f);
    if (s.size() < 2 || *s.rbegin() >= p.size() || ctx.state().tool != Tool::Pointer)
        return {};
    return {p[*s.begin()].t, p[*s.rbegin()].t};
}

ShapeHandles AutomationEditor::handles(const LaneFrame& f) const {
    const LiveCurveShape* live = liveOf(f);
    const AutomationEnvelope* l = lane(f);
    curveEdits::Part part = live ? live->shape.part : boxedPart(f);
    HandleTarget target;
    if (!l || part.empty())
        return layoutHandles(f.rect, nullptr, target);
    target.rest = restOf(ctx, f.owner, *l);
    curveEdits::Extent e = live || partOf(f) ? curveEdits::extentOf(points(f), part, target.rest)
                                             : curveEdits::extentOf(points(f), selection(f));
    if (live) {
        target.bothWays = curveEdits::swingsBothWays(e, live->shape);
        e = curveEdits::withSwing(e, live->shape, target.rest);
        target.live = &live->shape;
    }
    target.part = &part;
    target.top = yOf(f, e.hi);
    target.bottom = yOf(f, e.lo);
    target.box = ctx.state().tool == Tool::Pointer;
    return layoutHandles(f.rect, [&](double t) { return xOf(f, t); }, target);
}

BoxDragHost AutomationEditor::boxHost(const LaneFrame& f) {
    BoxDragHost host;
    host.base = dragHost(f);
    host.base.part = boxedPart(f);
    AutomationEditor* self = this;
    LaneFrame frame = f;
    Points before = points(f);
    AutoSelection was = ctx.state().autoSelection;
    const AutomationEnvelope* l = lane(f);
    float rest = l ? restOf(ctx, f.owner, *l) : 0;
    bool whole = partOf(f) != nullptr; // a picked part, not picked points
    Selection selected = selection(f);
    host.rest = rest;
    host.restText = valueText(f, rest);
    if (whole)
        selected = curveEdits::pointsIn(before, host.base.part);
    // With points in it the box changes only those; a bare piece of line is changed as a whole.
    host.extent =
        selected.empty() ? curveEdits::extentOf(before, host.base.part, rest) : curveEdits::extentOf(before, selected);
    host.limit = [=](const curveEdits::Reshape& r) { return curveEdits::betweenNeighbours(before, selected, r); };
    host.show = [=](const curveEdits::Reshape& r) {
        Selection moved;
        self->setPreview(frame, whole ? curveEdits::reshape(before, r, rest)
                                      : curveEdits::reshapePoints(before, selected, r, &moved));
        if (whole) {
            self->pickPart(frame, r.to);
            self->ctx.state().autoSelection.points = selected; // not the ones it passes over
        } else {
            self->select(frame, moved);
        }
    };
    host.keep = [=](const curveEdits::Reshape& r, const std::string& verb) {
        self->clearPreview();
        Points after = whole ? curveEdits::reshape(before, r, rest) : curveEdits::reshapePoints(before, selected, r);
        if (!(after == before))
            self->commit(frame, after, verb + (whole ? " automation part" : " automation points"),
                         whole && selected.empty() ? curveEdits::pointsIn(after, r.to) : selected);
        // Next to other points the part would take them along in the next drag: the points it had stay picked instead.
        if (whole && !selected.empty() && curveEdits::pointsIn(after, r.to) != selected)
            self->ctx.state().autoSelection.part = curveEdits::Part();
    };
    host.cancel = [=] {
        self->clearPreview();
        self->ctx.state().autoSelection = was;
    };
    return host;
}

ShapeDragHost AutomationEditor::dragHost(const LaneFrame& f) {
    ShapeDragHost host;
    AutomationEditor* self = this;
    LaneFrame frame = f;
    host.tickAt = [self, frame](float x, bool free) {
        return std::max<Tick>(0, snapped(self->tickAt(frame, x), frame, free));
    };
    host.depthText = [self, frame](float depth) { return self->depthText(frame, depth); };
    host.pickPart = [self, frame](const curveEdits::Part& part) { self->pickPart(frame, part); };
    host.part = partOf(f) ? *partOf(f) : curveEdits::Part();
    host.bounds = curveEdits::Part{0, std::numeric_limits<Tick>::max() / 4};
    host.span = f.rect.size.y - 2 * kPad;
    return host;
}

void AutomationEditor::change(EditorContext& ctx, curveEdits::Change change, double grid) {
    keepShape(ctx);
    AutoSelection sel = ctx.state().autoSelection;
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    if (!l)
        return;
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    Selection picked;
    Points after =
        curveEdits::applyTo(l->points, {sel.part, sel.points}, change, restOf(ctx, sel.owner, *l), step, 1, &picked);
    if (after == l->points)
        return;
    AutomationEnvelope next = *l;
    next.points = after;
    storeLane(ctx, sel.owner, next, std::string(curveEdits::changeName(change)) + " automation");
    if (!sel.part.empty())
        picked = curveEdits::pointsIn(after, sel.part);
    ctx.state().autoSelection = AutoSelection{sel.owner, sel.lane, picked, sel.part};
}

std::optional<CurveType> AutomationEditor::pickedKind(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    const AutoSelection& sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    return l ? curveEdits::kindOf(l->points, {sel.part, sel.points}) : std::nullopt;
}

curveEdits::Part AutomationEditor::pickedStretch(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    const AutoSelection& sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    if (!l || !sel.part.empty() || sel.points.size() < 2)
        return sel.part;
    return curveEdits::stretchOf(l->points, sel.points);
}

CurvePicked AutomationEditor::picked(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    const AutoSelection& sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    if (!l)
        return {};
    if (!sel.part.empty())
        return {true, int(curveEdits::pointsIn(l->points, sel.part).size())};
    return {false,
            int(std::count_if(sel.points.begin(), sel.points.end(), [&](size_t i) { return i < l->points.size(); }))};
}

void AutomationEditor::editLane(EditorContext& ctx, const LaneOwner& owner, AutomationId lane) {
    const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    if (live && !(live->owner == owner && live->lane == lane))
        keepShape(ctx);
    if (!ctx.state().autoSelection.on(owner, lane))
        ctx.state().autoSelection = AutoSelection{owner, lane, {}, {}};
}

ModulatorId AutomationEditor::moverInstead(EditorContext& ctx, const LaneOwner& owner, AutomationId lane) {
    TesseraModule* m = ctx.module();
    return m && !ctx.state().autoSelection.on(owner, lane) ? laneSoleMover(m->song(), owner, lane) : ModulatorId();
}

void AutomationEditor::openMover(EditorContext& ctx, ModulatorId mover) {
    keepShape(ctx);
    ctx.state().autoSelection = AutoSelection{};
    deviceActions::showModulator(ctx, mover);
}

const LiveCurveShape* AutomationEditor::liveOf(const LaneFrame& f) const {
    const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    return live && live->owner == f.owner && live->lane == f.lane ? &*live : nullptr;
}

std::string AutomationEditor::depthText(const LaneFrame& f, float depth) const {
    char text[32];
    const AutomationEnvelope* l = lane(f);
    if (l && drivesOutput(*l))
        snprintf(text, sizeof(text), "%+.2f V", double(depth * (l->rangeMax - l->rangeMin)));
    else
        snprintf(text, sizeof(text), "%+.0f%%", double(depth) * 100);
    return text;
}

void AutomationEditor::startShape(EditorContext& ctx, const LaneOwner& owner, AutomationId lane,
                                  curveEdits::ShapeKind kind, curveEdits::Part part) {
    if (part.empty())
        return;
    LiveCurveShape live{owner, lane, curveEdits::placeShape(kind, part, deviceActions::freshRoll())};
    shapeMemory().apply(live);
    ctx.state().liveShape = live;
    ctx.state().armedShape.reset();
}

void AutomationEditor::placeShape(EditorContext& ctx, curveEdits::ShapeKind kind) {
    std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    const AutoSelection& sel = ctx.state().autoSelection;
    if (live && live->owner == sel.owner && live->lane == sel.lane && curveEdits::swapsShape(live->shape.kind, kind)) {
        live->shape = curveEdits::changeShape(live->shape, kind);
        shapeMemory().applyOwn(*live);
        return;
    }
    keepShape(ctx);
    TesseraModule* m = ctx.module();
    if (!m || !laneAt(ctx, sel.owner, sel.lane))
        return;
    if (curveEdits::Part part = pickedStretch(ctx); !part.empty()) {
        startShape(ctx, sel.owner, sel.lane, kind, part);
        return;
    }
    ctx.state().armedShape = kind;
    ctx.toast(std::string("Drag across the lane to place the ") + curveEdits::shapeName(kind) + " shape");
}

void AutomationEditor::keepShape(EditorContext& ctx) {
    if (ctx.state().liveShape && ctx.state().liveShape->noteCurve) {
        noteCurveActions::keepShape(ctx);
        return;
    }
    if (ctx.state().liveShape && ctx.state().liveShape->modulator.valid()) {
        keepModulatorShape(ctx);
        return;
    }
    std::optional<LiveCurveShape> live = ctx.state().liveShape;
    ctx.state().liveShape.reset();
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* l = live && m ? laneAt(ctx, live->owner, live->lane) : nullptr;
    if (!l || live->shape.depth == 0)
        return;
    AutomationEnvelope next = *l;
    next.points = curveEdits::bakeShape(l->points, live->shape, restOf(ctx, live->owner, *l));
    if (next.points == l->points)
        return;
    storeLane(ctx, live->owner, next, std::string(curveEdits::shapeName(live->shape.kind)) + " automation");
    const curveEdits::Part part = live->shape.part;
    if (ctx.state().autoSelection.on(live->owner, live->lane))
        ctx.state().autoSelection =
            AutoSelection{live->owner, live->lane, curveEdits::pointsIn(next.points, part), part};
}

bool AutomationEditor::hasCurve(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    const AutoSelection& sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    return l && (!sel.part.empty() || !sel.points.empty() || l->points.size() >= 2);
}

void AutomationEditor::copyShape(EditorContext& ctx) {
    keepShape(ctx);
    TesseraModule* m = ctx.module();
    AutoSelection sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? laneAt(ctx, sel.owner, sel.lane) : nullptr;
    if (!l)
        return;
    curveEdits::Part part = !sel.part.empty()     ? sel.part
                            : !sel.points.empty() ? curveEdits::stretchOf(l->points, sel.points)
                                                  : curveEdits::wholeCurve(l->points);
    curveEdits::CurveShape shape = curveEdits::copyShape(l->points, part, restOf(ctx, sel.owner, *l));
    if (shape.empty())
        return;
    ctx.state().copiedShape = shape;
    ctx.toast("Shape copied: pick a part of any curve and paste it there");
}

void AutomationEditor::pasteShape(EditorContext& ctx) {
    keepShape(ctx);
    if (ctx.state().copiedShape.empty())
        return;
    curveEdits::Part part = pickedStretch(ctx);
    if (part.empty()) {
        ctx.toast("Pick a part of the lane first: drag across it with Select");
        return;
    }
    AutoSelection sel = ctx.state().autoSelection;
    AutomationEnvelope next = *laneAt(ctx, sel.owner, sel.lane);
    Points after = curveEdits::pasteShape(next.points, part, restOf(ctx, sel.owner, next), ctx.state().copiedShape);
    if (after == next.points)
        return;
    next.points = after;
    storeLane(ctx, sel.owner, next, "Paste shape");
    ctx.state().autoSelection = AutoSelection{sel.owner, sel.lane, curveEdits::pointsIn(after, part), part};
}

Selection AutomationEditor::selection(const LaneFrame& f) const {
    const AutoSelection& s = ctx.state().autoSelection;
    if (!s.on(f.owner, f.lane))
        return Selection{};
    // A picked part is what is selected: its points are found afresh, since undo can change which they are.
    const AutomationEnvelope* l = s.part.empty() ? nullptr : lane(f);
    return l ? curveEdits::pointsIn(l->points, s.part) : s.points;
}

void AutomationEditor::select(const LaneFrame& f, Selection points) {
    ctx.state().autoSelection = AutoSelection{f.owner, f.lane, std::move(points)};
}

bool AutomationEditor::stepped(const LaneFrame& f) const {
    const AutomationEnvelope* l = lane(f);
    if (!l || !l->paramTarget.valid() || !ctx.module())
        return false;
    const devices::ParamInfo* info = deviceActions::infoOf(ctx.module()->song(), l->paramTarget);
    using Kind = devices::ParamInfo::Kind;
    return info && (info->kind == Kind::Choice || info->kind == Kind::Toggle || info->kind == Kind::Integer);
}

std::string AutomationEditor::valueText(const LaneFrame& f, float value) const {
    const AutomationEnvelope* l = lane(f);
    if (l && l->paramTarget.valid()) {
        const devices::ParamInfo* info =
            ctx.module() ? deviceActions::infoOf(ctx.module()->song(), l->paramTarget) : nullptr;
        return info ? devices::format(*info, value) : "Target missing";
    }
    if (l && l->drive == LaneDrive::Tempo) {
        double knob = ctx.module() ? double(ctx.module()->params[TesseraModule::BPM_PARAM].getValue()) : 120;
        char bpm[32];
        snprintf(bpm, sizeof(bpm), "%.1f BPM", std::clamp(knob + tempoShift(*l, value), kMinTempo, kMaxTempo));
        return bpm;
    }
    if (l)
        if (std::string mix = audioDraw::mixLaneText(*l, value); !mix.empty())
            return mix;
    char text[32];
    snprintf(text, sizeof(text), "%.2f V", l ? double(toVolts(*l, value)) : double(value));
    return text;
}

// ---- Hit testing ------------------------------------------------------------------------------------------------

AutomationEditor::Hover AutomationEditor::hitTest(const LaneFrame& f, Vec pos) const {
    Hover h;
    h.lane = f.lane;
    const Points& p = points(f);
    float best = kPointHit;
    for (size_t i = 0; i < p.size(); i++) {
        float x = xOf(f, double(p[i].t)), y = yOf(f, p[i].value);
        float d = std::hypot(x - pos.x, y - pos.y);
        double reach = kPointHit;
        if (size_t next = pos.x < x ? i - 1 : i + 1; next < p.size()) // i - 1 wraps past the end at the first
            reach = pointReach(kPointHit, std::hypot(xOf(f, double(p[next].t)) - x, yOf(f, p[next].value) - y));
        if (d <= best && d <= reach) {
            best = d;
            h.point = int(i);
        }
    }
    if (h.point >= 0)
        return h;
    for (size_t i = 0; i + 1 < p.size(); i++) {
        float x0 = xOf(f, double(p[i].t)), x1 = xOf(f, double(p[i + 1].t));
        if (pos.x < x0 || pos.x > x1)
            continue;
        h.segment = int(i);
        if (x1 - x0 >= kMinHandleSegment && p[i].curve != CurveType::Hold) {
            double mid = (double(p[i].t) + double(p[i + 1].t)) / 2;
            size_t cursor = i;
            float y = yOf(f, valueOf(p, mid, 0, cursor));
            if (std::hypot((x0 + x1) / 2 - pos.x, y - pos.y) <= kPointHit)
                h.handle = int(i);
        }
        size_t cursor = i;
        float y = yOf(f, valueOf(p, tickAt(f, pos.x), 0, cursor));
        if (std::fabs(y - pos.y) > kSegmentHit && h.handle < 0)
            h.segment = -1;
        break;
    }
    return h;
}

bool AutomationEditor::crowded(const LaneFrame& f, size_t point) const {
    if (!partOf(f) && selection(f).count(point) > 0)
        return false;
    const Points& p = points(f);
    return crowding(point, p.size(), [&](size_t i) { return xOf(f, double(p[i].t)); }) <
           theme::metrics::kCurveCrowdGrab;
}

CursorShape AutomationEditor::hover(const LaneFrame& f, Vec pos, Modifiers mods) {
    hovered = hitTest(f, pos);
    hoverPos = pos;
    ShapeHandles handles = this->handles(f);
    if (handles.live)
        return gripCursor(handles.at(pos));
    if (ShapeHandles::Grip chip = handles.chipAt(pos); chip != ShapeHandles::Grip::None)
        return gripCursor(chip);
    if (ctx.state().armedShape)
        return CursorShape::Crosshair;
    switch (ctx.state().tool) {
    case Tool::Draw:
    case Tool::Paint:
        return CursorShape::Crosshair;
    case Tool::Erase:
        return CursorShape::NotAllowed;
    default:
        break;
    }
    if (ShapeHandles::Grip frame = handles.frameAt(pos); frame != ShapeHandles::Grip::None)
        return gripCursor(frame);
    if (hovered.point >= 0 && !crowded(f, size_t(hovered.point)))
        return CursorShape::Move;
    ShapeHandles::Grip grip = mods.shift ? ShapeHandles::Grip::None : handles.at(pos);
    if (grip != ShapeHandles::Grip::None && grip != ShapeHandles::Grip::Body)
        return gripCursor(grip);
    if (hovered.handle >= 0 || (hovered.segment >= 0 && mods.ctrl))
        return CursorShape::ResizeV;
    if (grip == ShapeHandles::Grip::Body)
        return gripCursor(grip);
    return CursorShape::Arrow;
}

// ---- Mouse --------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> AutomationEditor::startGesture(const LaneFrame& f, Vec pos, int button, Modifiers mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT || !lane(f))
        return nullptr;
    // A live shape takes presses first: its handles, its edges and its body, which moves it. A press outside it
    // keeps the shape, and only that.
    using Grip = ShapeHandles::Grip;
    ShapeHandles handles = this->handles(f);
    if (handles.live) {
        Grip grip = handles.at(pos);
        if (grip == Grip::Keep || grip == Grip::None) {
            keepShape(ctx);
            // The same press can pick the next part; a click only keeps the shape.
            if (grip == Grip::None && ctx.state().tool == Tool::Pointer)
                return std::make_unique<ClickOrDrag>(std::make_unique<PickPart>(*this, f, pos), pos, nullptr);
        } else if (grip == Grip::Cancel)
            ctx.state().liveShape.reset();
        else
            return dragLiveShape(ctx, dragHost(f), pos, grip);
        return nullptr;
    }
    if (ctx.state().liveShape)
        keepShape(ctx);
    if (std::optional<curveEdits::ShapeKind> kind = ctx.state().armedShape) {
        EditorContext* c = &ctx;
        return std::make_unique<ClickOrDrag>(std::make_unique<PlaceShape>(*this, f, pos, *kind), pos,
                                             [c] { c->state().armedShape.reset(); });
    }
    if (handles.chipAt(pos) == Grip::Scale)
        return dragBox(boxHost(f), pos, Grip::Scale);
    Hover h = hitTest(f, pos);
    switch (ctx.state().tool) {
    case Tool::Draw:
        if (h.point < 0 || crowded(f, size_t(h.point)))
            return std::make_unique<DrawCurve>(*this, f, pos);
        break;
    case Tool::Paint:
        return std::make_unique<PaintSteps>(*this, f, pos);
    case Tool::Erase:
        return std::make_unique<ErasePoints>(*this, f, pos);
    default:
        break;
    }
    if (Grip edge = handles.frameAt(pos); edge != Grip::None) {
        if (h.point < 0)
            return dragBox(boxHost(f), pos, edge);
        // The first and last picked points sit on the box's sides: a drag there is the box's, a click the point's.
        LaneFrame frame = f;
        auto onClick = [this, frame, i = size_t(h.point), shift = mods.shift] {
            Selection next = shift ? selection(frame) : Selection{};
            if (next.erase(i) == 0)
                next.insert(i);
            select(frame, next);
        };
        return std::make_unique<ClickOrDrag>(dragBox(boxHost(f), pos, edge), pos, onClick);
    }
    // The box: its edges and corners, then its inside. Shift+drag picks points, inside it too.
    Grip grip = mods.shift ? Grip::None : handles.at(pos);
    auto across = [&]() -> std::unique_ptr<DragGesture> {
        if (grip == Grip::Body)
            return dragBox(boxHost(f), pos, grip);
        return std::make_unique<PickPart>(*this, f, pos);
    };
    if (h.point >= 0) {
        size_t i = size_t(h.point);
        // A press picks the point and lets go of a picked part; a point picked already keeps the others, to drag them
        // all. A click then leaves it alone, or with Shift takes it out.
        Selection s = selection(f);
        bool had = s.count(i) > 0 && (mods.shift || !partOf(f));
        if (!had && !mods.shift)
            s.clear();
        s.insert(i);
        // Made before the press picks the point, so that it still knows the box it may start in.
        std::unique_ptr<DragGesture> sideways =
            ctx.state().tool == Tool::Pointer && !mods.shift && crowded(f, i) ? across() : nullptr;
        select(f, s);
        LaneFrame frame = f;
        bool shift = mods.shift;
        auto onClick = [this, frame, s, i, had, shift] {
            Selection next = shift ? s : Selection{i};
            if (shift && had)
                next.erase(i);
            select(frame, next);
        };
        auto move = std::make_unique<MovePoints>(*this, f, pos, i);
        if (sideways)
            return std::make_unique<DragEitherWay>(std::move(sideways), std::move(move), pos, onClick);
        return std::make_unique<ClickOrDrag>(std::move(move), pos, onClick);
    }
    if (isBoxGrip(grip) && grip != Grip::Body)
        return dragBox(boxHost(f), pos, grip);
    // Empty space: a drag moves the box when it starts inside it, else picks a part of the lane (Shift+drag picks
    // points instead); a click adds a point (on the line, or with Alt anywhere, it keeps the curve's shape). Off the
    // line, a click lets go of a picked part or several picked points.
    LaneFrame frame = f;
    bool alt = mods.alt, onLine = h.segment >= 0 || h.handle >= 0;
    auto onClick = [this, frame, pos, alt, onLine] {
        const AutomationEnvelope* l = lane(frame);
        if (!l)
            return;
        if ((partOf(frame) || selection(frame).size() > 1) && !onLine) {
            select(frame, {});
            return;
        }
        addPointAt(frame, pos, alt, onLine);
    };
    // On a segment's bend handle, up or down bends it; sideways does what it does anywhere else on the lane.
    if (h.handle >= 0)
        return std::make_unique<DragEitherWay>(across(), std::make_unique<BendSegment>(*this, f, pos, size_t(h.handle)),
                                               pos, onClick);
    if (h.segment >= 0 && mods.ctrl)
        return std::make_unique<MoveSegment>(*this, f, pos, size_t(h.segment));
    std::unique_ptr<DragGesture> drag;
    if (mods.shift)
        drag = std::make_unique<SelectBox>(*this, f, pos, true);
    else
        drag = across();
    return std::make_unique<ClickOrDrag>(std::move(drag), pos, onClick);
}

void AutomationEditor::addPointAt(const LaneFrame& f, Vec pos, bool free, bool onLine) {
    const AutomationEnvelope* l = lane(f);
    if (!l)
        return;
    Points p = l->points;
    Tick t = snapped(tickAt(f, pos.x), f, free);
    // Between two points closer than the grid the snapped place is taken: the new point goes where the click was.
    if (std::any_of(p.begin(), p.end(), [t](const AutoPoint& q) { return q.t == t; }))
        t = snapped(tickAt(f, pos.x), f, true);
    CurveType curve = curveEdits::kindAt(p, t, stepped(f) ? CurveType::Hold : ctx.state().pointKind);
    size_t i = free || onLine ? autoEdits::insertOnCurve(p, t, restOf(ctx, f.owner, *l))
                              : autoEdits::addPoint(p, t, valueAt(f, pos.y), curve);
    commit(f, p, "Add automation point", {i});
    markPointAdded();
}

void AutomationEditor::doubleClick(const LaneFrame& f, Vec pos, Modifiers mods) {
    using Grip = ShapeHandles::Grip;
    ShapeHandles box = handles(f);
    Tool tool = ctx.state().tool;
    if (pointJustAdded() || box.live || ctx.state().armedShape || box.chipAt(pos) != Grip::None ||
        box.frameAt(pos) != Grip::None || tool == Tool::Erase || tool == Tool::Paint)
        return;
    Hover h = hitTest(f, pos);
    if (h.point < 0) {
        // The first click only let go of a picked part.
        addPointAt(f, pos, mods.alt, h.segment >= 0);
        return;
    }
    commit(f, autoEdits::deletePoints(points(f), {size_t(h.point)}), "Delete automation point", {});
}

void AutomationEditor::click(const LaneFrame& f, Vec pos, int button, Modifiers mods) {
    if (button != GLFW_MOUSE_BUTTON_RIGHT || !lane(f))
        return;
    Hover h = hitTest(f, pos);
    if (h.point >= 0) {
        Selection s = selection(f);
        if (!s.count(size_t(h.point)))
            select(f, {size_t(h.point)});
        openPointMenu(f, size_t(h.point));
        return;
    }
    rack::ui::Menu* menu = menus::open();
    appendLaneMenu(menu, ctx, f.owner, f.lane, f.snap, tickAt(f, pos.x));
}

void AutomationEditor::openPointMenu(const LaneFrame& f, size_t point) {
    rack::ui::Menu* menu = menus::open();
    Selection s = selection(f);
    std::string count = s.size() == 1 ? "point" : std::to_string(s.size()) + " points";
    const AutomationEnvelope* named = lane(f);
    menu->addChild(menus::label((named ? named->name + " \u00b7 " : "") + count));
    // The toolbox's names (Hold, Straight, Curved), plus the one kind it has no button for.
    static const char* const curves[] = {"Hold", "Straight", "Slow, then fast", "Curved"};
    static const char* const pictures[] = {icons::kHold, icons::kStraight, icons::kRamp, icons::kCurved};
    const Points& p = points(f);
    CurveType current = point < p.size() ? p[point].curve : CurveType::Linear;
    LaneFrame frame = f;
    for (int c = 0; c < 4; c++) {
        CurveType curve = CurveType(c);
        menu->addChild(menus::check(
            pictures[c], curves[c], "", [current, curve] { return current == curve; },
            [this, frame, s, curve] {
                const Points& now = points(frame);
                Selection picked = s;
                Points after = curveEdits::setKind(now, curveEdits::lineStarts(now, s), curve, &picked);
                commit(frame, after, "Set automation curve", picked);
            }));
    }
    menu->addChild(menus::separator());
    const AutomationEnvelope* l = lane(f);
    const devices::ParamInfo* knob =
        l && l->paramTarget.valid() ? deviceActions::infoOf(ctx.module()->song(), l->paramTarget) : nullptr;
    if (knob && point < p.size()) {
        // A knob lane: values in the knob's own units, choices by name.
        if (knob->kind == devices::ParamInfo::Kind::Choice) {
            menu->addChild(menus::label("Value"));
            for (size_t i = 0; i < knob->choices.size(); i++) {
                float v = devices::normalize(*knob, float(i));
                menu->addChild(menus::check(
                    knob->choices[i], "", [cur = p[point].value, v] { return std::fabs(cur - v) < 1e-4f; },
                    [this, frame, s, v] {
                        commit(frame, autoEdits::setValue(points(frame), s, v), "Set automation value", s);
                    }));
            }
        } else {
            menu->addChild(
                menus::label(std::string("Value") + (*knob->unit ? " (" : "") + knob->unit + (*knob->unit ? ")" : "")));
            char text[32];
            snprintf(text, sizeof(text), "%g", double(devices::display(*knob, p[point].value)));
            devices::ParamInfo info = *knob;
            menu->addChild(new MenuTextField(text, [this, frame, s, info](const std::string& typed) {
                char* end = nullptr;
                double v = std::strtod(typed.c_str(), &end);
                if (end == typed.c_str())
                    return;
                commit(frame, autoEdits::setValue(points(frame), s, devices::normalize(info, float(v))),
                       "Set automation value", s);
            }));
        }
    } else if (l && !l->paramTarget.valid() && point < p.size()) {
        menu->addChild(menus::label("Value (volts)"));
        char text[32];
        snprintf(text, sizeof(text), "%.3f", double(toVolts(*l, p[point].value)));
        menu->addChild(new MenuTextField(text, [this, frame, s](const std::string& typed) {
            const AutomationEnvelope* l = lane(frame);
            char* end = nullptr;
            double volts = std::strtod(typed.c_str(), &end);
            if (!l || end == typed.c_str())
                return;
            commit(frame, autoEdits::setValue(points(frame), s, fromVolts(*l, float(volts))), "Set automation value",
                   s);
        }));
    }
    menu->addChild(menus::item(icons::kDelete, s.size() == 1 ? "Delete point" : "Delete points",
                               shortcutLabel(Action::Delete), [this, frame, s] {
                                   commit(frame, autoEdits::deletePoints(points(frame), s), "Delete automation points",
                                          {});
                               }));
    CurveMenu about;
    about.forPoint = true;
    appendCurveTools(menu, ctx, toolHost(ctx, f.owner, f.lane, f.snap), about);
}

// ---- Keyboard -----------------------------------------------------------------------------------------------

bool AutomationEditor::handleAction(Action action, double grid, double pasteAt) {
    TesseraModule* m = ctx.module();
    AutoSelection sel = ctx.state().autoSelection;
    if (!m || !sel.lane.valid())
        return false;
    const AutomationEnvelope* l = laneAt(ctx, sel.owner, sel.lane);
    if (!l)
        return false;
    if (runCurveShortcut(ctx, toolHost(ctx, sel.owner, sel.lane, grid), action))
        return true;
    LaneFrame f;
    f.owner = sel.owner;
    f.lane = sel.lane;
    const Points& p = l->points;
    Selection s = sel.points;
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    auto nudge = [&](Tick dt, float dv, const char* name) {
        if (s.empty())
            return;
        Selection moved;
        Points after = autoEdits::movePoints(p, s, dt, dv, &moved);
        commit(f, after, name, moved);
    };
    // With a part picked, copy and paste carry its shape (the curve toolbox's Copy shape and Paste shape).
    bool part = !sel.part.empty();
    switch (action) {
    case Action::Quantize:
        change(ctx, curveEdits::Change::Quantize, grid);
        return true;
    case Action::Copy:
        if (!part)
            break;
        copyShape(ctx);
        return true;
    case Action::Paste:
    case Action::PasteAtMouse:
        if (!part || ctx.state().copiedShape.empty())
            break;
        pasteShape(ctx);
        return true;
    case Action::Delete:
        if (part && s.empty()) {
            change(ctx, curveEdits::Change::Clear, grid);
            return true;
        }
        break;
    default:
        break;
    }
    switch (action) {
    case Action::Delete:
        if (s.empty())
            return false;
        commit(f, autoEdits::deletePoints(p, s), "Delete automation points", {});
        return true;
    case Action::SelectAll: {
        Selection all;
        for (size_t i = 0; i < p.size(); i++)
            all.insert(i);
        select(f, all);
        return true;
    }
    case Action::SelectNone:
        select(f, {});
        return true;
    case Action::Copy:
    case Action::Cut: {
        if (s.empty())
            return false;
        Points copied;
        for (size_t i : s)
            copied.push_back(p[i]);
        Tick first = copied.front().t;
        for (AutoPoint& q : copied)
            q.t -= first;
        clipboard() = copied;
        if (action == Action::Cut)
            commit(f, autoEdits::deletePoints(p, s), "Cut automation points", {});
        return true;
    }
    case Action::Paste:
    case Action::PasteAtMouse: {
        if (clipboard().empty() || !std::isfinite(pasteAt))
            return false;
        Tick at = std::max<Tick>(0, Tick(std::llround(pasteAt)));
        Points shifted = clipboard();
        for (AutoPoint& q : shifted)
            q.t += at;
        Points after = autoEdits::replaceRange(p, at, shifted.back().t, shifted);
        Selection pasted;
        for (size_t i = 0; i < after.size(); i++)
            if (after[i].t >= at && after[i].t <= shifted.back().t)
                pasted.insert(i);
        commit(f, after, "Paste automation points", pasted);
        return true;
    }
    case Action::TransposeUp:
        nudge(0, kNudge, "Nudge automation");
        return !s.empty();
    case Action::TransposeDown:
        nudge(0, -kNudge, "Nudge automation");
        return !s.empty();
    case Action::OctaveUp:
        nudge(0, kNudge * kFineFactor, "Nudge automation");
        return !s.empty();
    case Action::OctaveDown:
        nudge(0, -kNudge * kFineFactor, "Nudge automation");
        return !s.empty();
    case Action::NudgeLeft:
        nudge(-step, 0, "Nudge automation");
        return !s.empty();
    case Action::NudgeRight:
        nudge(step, 0, "Nudge automation");
        return !s.empty();
    case Action::NudgeFineLeft:
        nudge(-std::max<Tick>(1, step / 10), 0, "Nudge automation");
        return !s.empty();
    case Action::NudgeFineRight:
        nudge(std::max<Tick>(1, step / 10), 0, "Nudge automation");
        return !s.empty();
    default:
        return false;
    }
}

// ---- Lane menu ----------------------------------------------------------------------------------------------

void AutomationEditor::appendRecordingItems(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner,
                                            const AutomationEnvelope& lane, const LaneEdit& edit) {
    EditorContext* c = &ctx;
    AutomationId id = lane.id;
    auto learnItem = [&](const char* text) {
        auto* item = menus::item(text, "", [c, owner, id] {
            if (TesseraModule* m = c->module())
                m->startLearn(owner, id);
        });
        menu->addChild(item);
    };
    if (lane.paramTarget.valid()) {
        menu->addChild(menus::hint("Records the device knob as you turn it"));
    } else if (owner.clip.valid()) {
        // Knobs and AUTO REC are set on the track's lane; a clip lane can be linked to a MIDI control.
        menu->addChild(menus::label(lane.midi.valid()
                                        ? "Records " + midiControlName(lane.midi)
                                        : "Records what the track's lane on " + laneOutputLabel(lane) + " records"));
        learnItem("Learn: move a MIDI control");
    } else {
        std::string from = lane.midi.valid()               ? midiControlName(lane.midi)
                           : lane.source == AutoSource::Cv ? std::string("AUTO REC input")
                           : !lane.targets.empty()         ? std::string("The mapped knob")
                                                           : std::string("Nothing (you draw it)");
        menu->addChild(
            menus::submenu(icons::kInput, "Records from", from, [edit, lane, c, owner, id](rack::ui::Menu* sub) {
                sub->addChild(menus::label("A MIDI control"));
                for (MidiControl control : trackActions::commonMidiControls())
                    sub->addChild(menus::check(
                        midiControlName(control), "", [l = lane, control] { return l.midi == control; },
                        edit("Record " + midiControlName(control),
                             [control](AutomationEnvelope& l) { l.midi = control; })));
                if (lane.midi.valid() &&
                    std::find(trackActions::commonMidiControls().begin(), trackActions::commonMidiControls().end(),
                              lane.midi) == trackActions::commonMidiControls().end())
                    sub->addChild(menus::check(midiControlName(lane.midi), "", [] { return true; }, [] {}));
                sub->addChild(menus::item("Learn from a controller…", "", [c, owner, id] {
                    if (TesseraModule* m = c->module())
                        m->startLearn(owner, id);
                }));
                sub->addChild(menus::separator());
                sub->addChild(menus::check(
                    "The mapped knob (turn it by hand)", "",
                    [l = lane] { return !l.midi.valid() && l.source == AutoSource::Knob && !l.targets.empty(); },
                    edit("Record from the knob", [](AutomationEnvelope& l) {
                        l.midi = MidiControl();
                        l.source = AutoSource::Knob;
                    })));
                sub->addChild(menus::check(
                    "AUTO REC input", "", [l = lane] { return !l.midi.valid() && l.source == AutoSource::Cv; },
                    edit("Record from AUTO REC", [](AutomationEnvelope& l) {
                        l.midi = MidiControl();
                        // A CV moves on its own: Touch would miss it while it holds still.
                        if (l.source != AutoSource::Cv)
                            l.recordMode = AutoRecordMode::Write;
                        l.source = AutoSource::Cv;
                    })));
            }));
        learnItem("Learn what to record: move a MIDI control or touch a knob");
        if (!lane.midi.valid() && lane.source == AutoSource::Cv) {
            int channel = lane.recInput >= 0 ? lane.recInput : lane.outputIndex;
            menu->addChild(menus::submenu(
                icons::kInput, "AUTO REC channel", std::to_string(channel + 1), [edit, channel](rack::ui::Menu* sub) {
                    for (int k = 0; k < kMaxAutomationLanes; k++)
                        sub->addChild(menus::check(
                            "Channel " + std::to_string(k + 1), "", [k, channel] { return k == channel; },
                            edit("Set AUTO REC channel", [k](AutomationEnvelope& l) { l.recInput = k; })));
                }));
        }
    }
    if (!lane.midi.valid() && (lane.paramTarget.valid() || owner.track.valid())) {
        static const char* const modes[] = {"Touch (while it moves)", "Latch (from the first move)",
                                            "Write (all the time)"};
        static const char* const modeNames[] = {"Touch", "Latch", "Write"};
        menu->addChild(menus::submenu(
            icons::kRecording, "Record mode", modeNames[int(lane.recordMode)], [edit, lane](rack::ui::Menu* sub) {
                for (int i = 0; i < 3; i++) {
                    AutoRecordMode mode = AutoRecordMode(i);
                    sub->addChild(menus::check(
                        modes[i], "", [cur = lane.recordMode, mode] { return cur == mode; },
                        edit("Set record mode", [mode](AutomationEnvelope& l) { l.recordMode = mode; })));
                }
            }));
    }
    menu->addChild(menus::check(
        "Don't record this lane (keep what's there)", "", [k = lane.noRecord] { return k; },
        edit("Toggle don't record", [](AutomationEnvelope& l) { l.noRecord = !l.noRecord; })));
}

CurveToolboxHost AutomationEditor::toolHost(EditorContext& ctx, LaneOwner owner, AutomationId id, double grid) {
    EditorContext* c = &ctx;
    auto on = [c, owner, id](std::function<void()> run) {
        return [c, owner, id, run] {
            editLane(*c, owner, id);
            run();
        };
    };
    CurveToolboxHost host;
    host.change = [c, owner, id, grid](curveEdits::Change change) {
        editLane(*c, owner, id);
        AutomationEditor::change(*c, change, grid);
    };
    host.copy = on([c] { copyShape(*c); });
    host.paste = on([c] { pasteShape(*c); });
    host.shape = [c, owner, id](curveEdits::ShapeKind kind) {
        editLane(*c, owner, id);
        placeShape(*c, kind);
    };
    host.settle = on([c] { keepShape(*c); });
    host.picked = [c, owner, id] {
        return c->state().autoSelection.on(owner, id) ? AutomationEditor::picked(*c) : CurvePicked();
    };
    host.kind = [c, owner, id]() -> std::optional<CurveType> {
        if (c->state().autoSelection.on(owner, id))
            return AutomationEditor::pickedKind(*c);
        const AutomationEnvelope* l = laneAt(*c, owner, id);
        return l ? curveEdits::kindOf(l->points, {}) : std::nullopt;
    };
    host.hasPoints = [c, owner, id] {
        const AutomationEnvelope* l = laneAt(*c, owner, id);
        return l && l->points.size() >= 2;
    };
    return host;
}

namespace {

using LaneEdit = std::function<std::function<void()>(const std::string&, std::function<void(AutomationEnvelope&)>)>;

/// Makes a change to a lane as one undo step: `change` gets a copy, which then replaces the lane.
LaneEdit laneEdit(EditorContext* c, LaneOwner owner, AutomationId id) {
    return [c, owner, id](const std::string& name, std::function<void(AutomationEnvelope&)> change) {
        return std::function<void()>([c, owner, id, name, change] {
            TesseraModule* m = c->module();
            const AutomationEnvelope* l = m ? findLane(m->song(), owner, id) : nullptr;
            if (!l)
                return;
            AutomationEnvelope next = *l;
            change(next);
            m->perform(replaceLane(m->song(), owner, next, name));
        });
    };
}

/// The lane's name, output, range and smoothing, and how a clip's lane joins the track's.
void appendLaneSettings(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId id) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* lane = m ? findLane(m->song(), owner, id) : nullptr;
    if (!lane)
        return;
    EditorContext* c = &ctx;
    LaneEdit edit = laneEdit(c, owner, id);
    menu->addChild(menus::label("Name"));
    menu->addChild(new MenuTextField(lane->name, [edit](const std::string& name) {
        if (!name.empty())
            edit("Rename lane", [name](AutomationEnvelope& l) { l.name = name; })();
    }));
    menu->addChild(menus::separator());
    // A knob lane turns a device knob: it has no output, voltage range or slew.
    bool knob = lane->paramTarget.valid();
    if (lane->drive == LaneDrive::Tempo) {
        // The lane adds to the knob, so its range is how far it reaches either way.
        menu->addChild(menus::hint("Adds to the TEMPO knob: turning it moves the whole lane"));
        char now[24];
        snprintf(now, sizeof(now), "±%g BPM", double(lane->rangeMax));
        menu->addChild(menus::submenu(icons::kRange, "Range", now, [edit, lane](rack::ui::Menu* sub) {
            for (float span : kTempoSpans) {
                char name[24];
                snprintf(name, sizeof(name), "±%g BPM", double(span));
                // The points keep their tempo: only the scale changes.
                sub->addChild(menus::check(
                    name, "", [span, cur = lane->rangeMax] { return cur == span; },
                    edit(std::string("Tempo range ") + name, [span](AutomationEnvelope& l) {
                        for (AutoPoint& p : l.points)
                            p.value = std::clamp(0.5f + (p.value - 0.5f) * l.rangeMax / span, 0.f, 1.f);
                        l.rangeMin = -span;
                        l.rangeMax = span;
                    })));
            }
        }));
    } else if (knob) {
        std::string turns = deviceActions::infoOf(m->song(), lane->paramTarget)
                                ? "Turns " + deviceActions::paramName(m->song(), lane->paramTarget)
                                : "Its knob was deleted (target missing)";
        menu->addChild(menus::label(turns));
    } else {
        menu->addChild(menus::submenu(icons::kOutput, "Output", "AUTO " + std::to_string(lane->outputIndex + 1),
                                      [c, owner, id, lane](rack::ui::Menu* sub) {
                                          for (int o = 0; o < kMaxAutomationLanes; o++)
                                              sub->addChild(menus::check(
                                                  "AUTO channel " + std::to_string(o + 1), "",
                                                  [o, current = lane->outputIndex] { return current == o; },
                                                  [c, owner, id, o] {
                                                      TesseraModule* m = c->module();
                                                      if (!m)
                                                          return;
                                                      if (CommandPtr command = setLaneOutput(m->song(), owner, id, o))
                                                          m->perform(std::move(command));
                                                  }));
                                      }));
        menu->addChild(menus::submenu(
            icons::kRange, "Voltage range", voltageRangeText(lane->rangeMin, lane->rangeMax),
            [edit, lane](rack::ui::Menu* sub) {
                appendVoltageRangeItems(
                    sub, lane->rangeMin, lane->rangeMax,
                    [edit](std::optional<float> bottom, std::optional<float> top, const std::string& name) {
                        edit(name, [bottom, top](AutomationEnvelope& l) {
                            float lo = bottom.value_or(l.rangeMin), hi = top.value_or(l.rangeMax);
                            if (lo < hi) {
                                for (AutoPoint& p : l.points)
                                    p.value = sameVolts(p.value, l.rangeMin, l.rangeMax, lo, hi);
                                l.rangeMin = lo;
                                l.rangeMax = hi;
                            }
                        })();
                    });
            }));
        menu->addChild(menus::submenu(icons::kSmooth, "Slew",
                                      lane->slewMs > 0 ? std::to_string(int(lane->slewMs)) + " ms" : "Off",
                                      [edit, lane](rack::ui::Menu* sub) {
                                          for (float ms : {0.f, 2.f, 5.f, 10.f, 25.f, 50.f, 100.f})
                                              sub->addChild(menus::check(
                                                  ms == 0 ? "Off" : std::to_string(int(ms)) + " ms", "",
                                                  [ms, cur = lane->slewMs] { return cur == ms; },
                                                  edit("Set slew", [ms](AutomationEnvelope& l) { l.slewMs = ms; })));
                                      }));
    }
    if (owner.clip.valid())
        menu->addChild(menus::submenu(
            icons::kTogether, "With the track's lane", lane->combine == CombineMode::Override ? "Override" : "Modulate",
            [edit, lane](rack::ui::Menu* sub) {
                sub->addChild(menus::check(
                    "Override (the clip wins)", "", [m = lane->combine] { return m == CombineMode::Override; },
                    edit("Clip lane overrides", [](AutomationEnvelope& l) { l.combine = CombineMode::Override; })));
                sub->addChild(menus::check(
                    "Modulate (added around the middle)", "",
                    [m = lane->combine] { return m == CombineMode::Modulate; },
                    edit("Clip lane modulates", [](AutomationEnvelope& l) { l.combine = CombineMode::Modulate; })));
            }));
}

/// The modulators adding onto the lane's AUTO channel (DECISIONS §211), and a new one.
void appendLaneModulators(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId id) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* lane = m ? findLane(m->song(), owner, id) : nullptr;
    if (!lane)
        return;
    EditorContext* c = &ctx;
    TrackId track = owner.track;
    int channel = lane->outputIndex;
    std::vector<ModulatorId> mods = laneModulators(m->song(), track, channel);
    for (ModulatorId modId : mods) {
        const Modulator* mod = findModulator(m->song(), modId);
        if (!mod)
            continue;
        int routes = 0, here = -1;
        for (size_t i = 0; i < mod->routes.size(); i++) {
            const Modulation& r = mod->routes[i];
            routes++;
            if (r.kind == Modulation::Kind::AutoChannel && r.track == track && r.channel == channel)
                here = int(i);
        }
        menu->addChild(menus::submenu("~ " + mod->name, "", [c, modId, routes, here](rack::ui::Menu* sub) {
            sub->addChild(menus::item(icons::kSettings, "Open its settings", "click its chip",
                                      [c, modId] { deviceActions::showModulator(*c, modId); }));
            // One that moves other things too only leaves this lane.
            if (routes > 1)
                sub->addChild(menus::item(icons::kDelete, "Take it off this lane", "", [c, modId, here] {
                    if (TesseraModule* m2 = c->module())
                        m2->perform(removeRoute(m2->song(), modId, here));
                }));
            else
                sub->addChild(menus::item(icons::kDelete, "Delete modulator", "", [c, modId] {
                    if (TesseraModule* m2 = c->module())
                        m2->perform(removeModulator(m2->song(), modId));
                }));
        }));
    }
    if (!mods.empty()) {
        menu->addChild(menus::separator());
        auto* convert = menus::item(icons::kCurved, "Convert to points", "", [c, track, id] {
            TesseraModule* m2 = c->module();
            if (!m2)
                return;
            if (CommandPtr command = convertToPoints(m2->song(), track, id, convertEnd(m2->song())))
                m2->perform(std::move(command));
        });
        convert->disabled = !convertToPoints(m->song(), track, id, convertEnd(m->song()));
        menu->addChild(convert);
    }
    menu->addChild(menus::submenu(icons::kWobble, "Add a modulator", "", [c, track, channel](rack::ui::Menu* sub) {
        for (ModulatorType type : {ModulatorType::Lfo, ModulatorType::Steps, ModulatorType::Random,
                                   ModulatorType::Curve, ModulatorType::Ramp})
            sub->addChild(menus::item(devices::modulatorInfo(type).name, "", [c, track, channel, type] {
                TesseraModule* m2 = c->module();
                if (!m2)
                    return;
                ModulatorId added;
                CommandPtr command = addLaneModulator(m2->song(), track, channel, type, m2->ids(), &added);
                if (!command) {
                    c->toast("This track has " + std::to_string(kMaxTrackModulators) +
                             " modulators, the most it can hold");
                    return;
                }
                m2->perform(std::move(command));
                deviceActions::showModulator(*c, added);
            }));
    }));
}

/// The knobs in the rack that the lane turns.
void appendLaneKnobs(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId id) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* lane = m ? findLane(m->song(), owner, id) : nullptr;
    if (!lane)
        return;
    EditorContext* c = &ctx;
    LaneEdit edit = laneEdit(c, owner, id);
    const char* mapLabel = lane->targets.empty() ? "Map a knob…" : "Map another knob…";
    auto* learn = menus::item(mapLabel, "", [c, owner, id] {
        if (TesseraModule* m = c->module())
            m->startLearn(owner.track, id);
    });
    learn->disabled = lane->targets.size() >= 4;
    menu->addChild(learn);
    for (size_t k = 0; k < lane->targets.size(); k++) {
        ParamTarget target = lane->targets[k];
        std::string name = TesseraModule::targetName(target);
        if (m->targetTakenOver(id, int(k)))
            name += " (taken over)";
        menu->addChild(menus::submenu(name, "", [edit, k, target](rack::ui::Menu* sub) {
            struct Span {
                const char* name;
                float min, max;
            };
            static const Span spans[] = {{"Full range", 0, 1},
                                         {"Lower half", 0, 0.5f},
                                         {"Upper half", 0.5f, 1},
                                         {"Middle half", 0.25f, 0.75f},
                                         {"Reversed", 1, 0}};
            sub->addChild(menus::hint("How far the lane turns it"));
            for (const Span& span : spans)
                sub->addChild(menus::check(
                    span.name, "", [target, span] { return target.min == span.min && target.max == span.max; },
                    edit("Set mapped range", [k, span](AutomationEnvelope& l) {
                        if (k < l.targets.size()) {
                            l.targets[k].min = span.min;
                            l.targets[k].max = span.max;
                        }
                    })));
            sub->addChild(menus::separator());
            sub->addChild(
                menus::item(icons::kDelete, "Remove mapping", "", edit("Remove mapping", [k](AutomationEnvelope& l) {
                                if (k < l.targets.size())
                                    l.targets.erase(l.targets.begin() + long(k));
                            })));
        }));
    }
}

} // namespace

void AutomationEditor::appendLaneMenu(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId id,
                                      double grid, std::optional<double> at) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* lane = m ? laneAt(ctx, owner, id) : nullptr;
    if (!lane)
        return;
    EditorContext* c = &ctx;
    CurveMenu about;
    about.name = lane->name;
    const Track* track = m->song().findTrack(owner.track.valid() ? owner.track : ctx.state().selectedTrack);
    const Clip* clip = owner.clip.valid() ? m->song().findClip(owner.clip) : nullptr;
    about.color = !track ? 0 : clip ? clip->shownColor(track->color) : track->color;
    if (at) {
        // The bar under the pointer: a shape chosen here lands here, with handles, and no drag changes its meaning.
        Tick bar = ticksPerBar(m->song().timeSig);
        Tick from = Tick(std::max(0.0, std::floor(*at / double(bar)))) * bar;
        about.spot.name = "this bar";
        about.spot.pick = [c, owner, id, from, bar] {
            editLane(*c, owner, id);
            c->state().autoSelection.part = curveEdits::Part{from, from + bar};
        };
    }
    if (moverInstead(ctx, owner, id).valid()) {
        // Nothing is drawn here to shape: what plays the lane comes first.
        menu->addChild(about.color ? menus::title(about.name, about.color) : menus::label(about.name));
        for (ModulatorId modId : laneModulators(m->song(), owner.track, lane->outputIndex))
            if (const Modulator* mod = findModulator(m->song(), modId))
                menu->addChild(
                    menus::item(icons::kWobble, mod->name + " settings", "", [c, modId] { openMover(*c, modId); }));
        menu->addChild(menus::item(icons::kDraw, "Draw points", "", [c, owner, id] {
            c->state().songTarget = SongTarget::Automation;
            editLane(*c, owner, id);
        }));
        menu->addChild(menus::separator());
    } else {
        CurveToolboxHost host = toolHost(ctx, owner, id, grid);
        appendCurveTitle(menu, host, about);
        appendCurveTools(menu, ctx, host, about);
    }
    if (!findLane(m->song(), owner, id))
        return; // nothing drawn yet: the lane has no settings of its own

    // What belongs to the lane rather than its curve, folded so the curve commands stay on top.
    LaneEdit edit = laneEdit(c, owner, id);
    bool knob = lane->paramTarget.valid();
    // The master has no arm, so its lane never records.
    bool masterLane = owner.track.valid() && owner.track == m->song().master.id;
    std::string output = knob || !drivesOutput(*lane) ? "" : "AUTO " + std::to_string(lane->outputIndex + 1);
    menu->addChild(menus::submenu(icons::kSettings, "Lane settings", output,
                                  [c, owner, id](rack::ui::Menu* sub) { appendLaneSettings(sub, *c, owner, id); }));
    if (!masterLane)
        menu->addChild(menus::submenu(icons::kRecording, "Recording", "", [c, owner, id](rack::ui::Menu* sub) {
            const AutomationEnvelope* l = c->module() ? findLane(c->module()->song(), owner, id) : nullptr;
            if (!l)
                return;
            sub->addChild(menus::hint("Used while the track records"));
            appendRecordingItems(sub, *c, owner, *l, laneEdit(c, owner, id));
        }));
    if (owner.track.valid() && drivesOutput(*lane) && !masterLane) {
        size_t count = laneModulators(m->song(), owner.track, lane->outputIndex).size();
        menu->addChild(
            menus::submenu(icons::kDevices, "Modulators", count ? std::to_string(count) : "",
                           [c, owner, id](rack::ui::Menu* sub) { appendLaneModulators(sub, *c, owner, id); }));
    }
    // The engine plays track lanes only; the master's lane moves its fader and nothing else.
    if (owner.track.valid() && !knob && !masterLane)
        menu->addChild(menus::submenu(icons::kTurnKnob, "Mapped knobs",
                                      lane->targets.empty() ? "" : std::to_string(lane->targets.size()),
                                      [c, owner, id](rack::ui::Menu* sub) { appendLaneKnobs(sub, *c, owner, id); }));
    menu->addChild(menus::check(
        icons::kMute, "Mute", "", [mute = lane->mute] { return mute; },
        edit("Toggle lane mute", [](AutomationEnvelope& l) { l.mute = !l.mute; })));
    menu->addChild(menus::item(icons::kDelete, "Delete lane", "", [c, owner, id] {
        if (TesseraModule* m = c->module())
            m->perform(deleteLane(m->song(), owner, id));
    }));
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void AutomationEditor::draw(NVGcontext* vg, const LaneFrame& f) {
    const AutomationEnvelope* l = lane(f);
    if (!l)
        return;
    const theme::Palette& c = theme::colors();
    const Points& p = points(f);
    Rect r = f.rect;
    float rest = laneRest(ctx.module()->song(), *l);
    NVGcolor color = l->mute ? c.text2 : f.color;

    nvgSave(vg);
    nvgIntersectScissor(vg, r.pos.x, r.pos.y, r.size.x, r.size.y);
    // The 0 V line, where the lane rests, when it falls inside the range.
    if (rest > 0 && rest < 1) {
        nvgBeginPath(vg);
        nvgRect(vg, r.pos.x, yOf(f, rest), r.size.x, 1);
        nvgFillColor(vg, c.line0);
        nvgFill(vg);
    }

    const LiveCurveShape* live = liveOf(f);
    ShapeHandles handles = this->handles(f);
    drawPartBand(vg, handles);
    float base = restOf(ctx, f.owner, *l);
    // The curve as it would play: with the live shape added.
    auto shown = [&](double t, size_t& cur) {
        float v = valueOf(p, t, base, cur);
        return live ? curveEdits::withShape(live->shape, t, v, base) : v;
    };

    // A clip that doesn't move this yet: a dashed line where the control is now, to draw from.
    bool waiting = p.empty() && !live && ctx.state().pendingLane && ctx.state().pendingLane->is(f.owner, f.lane);

    // What the channel plays with the modulators sent to it added onto the points, every 3 px (DECISIONS §211). An
    // empty lane adds nothing: the channel is the modulators alone.
    std::vector<float> moved;
    TesseraModule* m = ctx.module();
    if (m && f.owner.track.valid() && drivesOutput(*l) &&
        !laneModulators(m->song(), f.owner.track, l->outputIndex).empty()) {
        std::vector<Tick> ticks;
        for (float x = r.pos.x; x <= r.pos.x + r.size.x + 3; x += 3)
            ticks.push_back(Tick(std::max(0.0, tickAt(f, x))));
        moved = render::modulationAt(m->song(), f.owner.track, l->outputIndex, ticks);
        size_t at = 0;
        for (size_t i = 0; i < moved.size(); i++) {
            float base = p.empty() ? 0.f : valueOf(p, double(ticks[i]), rest, at);
            moved[i] = std::clamp(base + moved[i], 0.f, 1.f);
        }
    }
    NVGcolor own = !moved.empty() && p.empty() ? nvgTransRGBAf(color, 0.35f) : color;

    // The curve, sampled every 2 px, with a jump at its own place so it stands upright.
    auto trace = [&](const std::function<void(float x, float y)>& to) {
        size_t cursor = 0;
        double left = tickAt(f, r.pos.x);
        size_t next = size_t(
            std::upper_bound(p.begin(), p.end(), left, [](double t, const AutoPoint& q) { return t < double(q.t); }) -
            p.begin());
        float lastJump = r.pos.x;
        for (float x = r.pos.x; x <= r.pos.x + r.size.x + 2; x += 2) {
            double t = tickAt(f, x);
            for (; next < p.size() && double(p[next].t) <= t; next++) {
                bool jump = next > 0 && (p[next - 1].curve == CurveType::Hold || p[next - 1].t == p[next].t);
                float at = xOf(f, double(p[next].t));
                if (!jump || at < lastJump + 1)
                    continue;
                lastJump = at;
                to(at, yOf(f, shown(double(p[next].t) - 0.01, cursor)));
                to(at, yOf(f, shown(double(p[next].t), cursor)));
            }
            // Where the curve turns faster than that, its lowest and highest value in the 2 px: single samples would
            // draw a slower wave that isn't there.
            constexpr int kInside = 16;
            double wide = tickAt(f, x + 2) - t;
            size_t ahead = next;
            while (ahead < p.size() && double(p[ahead].t) <= t + wide)
                ahead++;
            bool inLive = live && t + wide > double(live->shape.part.from) && t < double(live->shape.part.to);
            double turns = inLive && curveEdits::shapeHasRate(live->shape.kind)
                               ? live->shape.rate * wide / double(live->shape.part.to - live->shape.part.from)
                               : 0;
            if (ahead - next < 2 && turns < 0.2) {
                to(x, yOf(f, shown(t, cursor)));
                continue;
            }
            float low = 2, high = -1; // outside 0..1
            int lowAt = 0, highAt = 0;
            for (int k = 0; k < kInside; k++) {
                float v = shown(t + wide * k / kInside, cursor);
                if (v < low)
                    low = v, lowAt = k;
                if (v > high)
                    high = v, highAt = k;
            }
            to(x, yOf(f, lowAt < highAt ? low : high));
            to(x + 1, yOf(f, lowAt < highAt ? high : low));
        }
    };
    // The area under it (from the rest line) faintly filled.
    float zero = yOf(f, waiting ? base : rest);
    nvgBeginPath(vg);
    nvgMoveTo(vg, r.pos.x, zero);
    trace([vg](float x, float y) { nvgLineTo(vg, x, y); });
    nvgLineTo(vg, r.pos.x + r.size.x + 2, zero);
    nvgClosePath(vg);
    nvgFillColor(vg, nvgTransRGBAf(own, 0.12f));
    nvgFill(vg);

    nvgBeginPath(vg);
    if (waiting) {
        float y = yOf(f, restOf(ctx, f.owner, *l));
        for (float x = r.pos.x; x < r.pos.x + r.size.x; x += kDash + kDashGap) {
            nvgMoveTo(vg, x, y);
            nvgLineTo(vg, x + kDash, y);
        }
    } else {
        bool first = true;
        trace([vg, &first](float x, float y) {
            first ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
            first = false;
        });
    }
    nvgStrokeColor(vg, own);
    nvgStrokeWidth(vg, 1.5f);
    nvgStroke(vg);

    if (!moved.empty()) {
        nvgBeginPath(vg);
        for (size_t i = 0; i < moved.size(); i++) {
            float x = r.pos.x + float(i) * 3, y = yOf(f, moved[i]);
            i == 0 ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
        }
        nvgStrokeColor(vg, nvgLerpRGBA(color, c.text0, 0.35f));
        nvgStrokeWidth(vg, 1.5f);
        nvgLineJoin(vg, NVG_ROUND);
        nvgStroke(vg);
    }

    Selection selected = selection(f);
    NVGcolor pointColor = nvgLerpRGBA(color, c.text0, 0.4f);
    draw::CurvePoints marks(vg, hovered.lane == f.lane ? std::optional<Vec>(hoverPos) : std::nullopt, c.bg0);
    for (size_t i = 0; i < p.size(); i++) {
        float x = xOf(f, double(p[i].t));
        if (x < r.pos.x - 8 || x > r.pos.x + r.size.x + 8)
            continue;
        // Under a live shape the line has moved off its points; Keep makes new ones.
        if (live && p[i].t >= live->shape.part.from && p[i].t <= live->shape.part.to)
            continue;
        float y = yOf(f, p[i].value);
        bool hot = hovered.lane == f.lane && hovered.point == int(i);
        using Look = draw::CurvePoints::Look;
        bool picked = selected.count(i) > 0;
        float before = i > 0 ? xOf(f, double(p[i - 1].t)) : x - r.size.x;
        float after = i + 1 < p.size() ? xOf(f, double(p[i + 1].t)) : x + r.size.x;
        marks.add(Vec(x, y), draw::roomFor(x, before, after),
                  picked ? c.select
                  : hot  ? c.text0
                         : pointColor,
                  hot      ? Look::Hot
                  : picked ? Look::Picked
                           : Look::Plain,
                  p[i].curve == CurveType::Hold);
    }
    marks.draw();
    // What is being recorded into this lane right now, in red, over the old curve.
    if (TesseraModule* m = ctx.module())
        if (const AutomationEnvelope* recorded = laneAt(ctx, f.owner, f.lane)) {
            for (const Points& run : m->takes().liveRuns(f.owner, *recorded)) {
                nvgBeginPath(vg);
                for (size_t i = 0; i < run.size(); i++) {
                    float x = xOf(f, double(run[i].t)), y = yOf(f, run[i].value);
                    i == 0 ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
                }
                nvgStrokeColor(vg, c.record);
                nvgStrokeWidth(vg, 2);
                nvgStroke(vg);
            }
        }
    const AutoSelection& sel = ctx.state().autoSelection;
    if (std::optional<curveEdits::Change> over = hoveredChange(ctx, CurveTarget::Lane);
        over && sel.on(f.owner, f.lane)) {
        size_t cur = 0;
        drawReach(
            vg, curveEdits::reachOf(p, {sel.part, sel.points}, *over), [&](double t) { return xOf(f, t); },
            [&](float x) { return yOf(f, valueOf(p, tickAt(f, x), base, cur)); }, r.pos.x, r.pos.x + r.size.x);
    }
    drawShapeHandles(vg, handles, live ? &live->shape : nullptr, live ? depthText(f, live->shape.depth) : "");
    // The bend handle of the hovered segment.
    if (hovered.lane == f.lane && hovered.segment >= 0 && size_t(hovered.segment) + 1 < p.size() &&
        p[size_t(hovered.segment)].curve != CurveType::Hold) {
        size_t i = size_t(hovered.segment);
        double mid = (double(p[i].t) + double(p[i + 1].t)) / 2;
        size_t cur = i;
        draw::bendHandle(vg, Vec(xOf(f, mid), yOf(f, valueOf(p, mid, rest, cur))),
                         hovered.handle >= 0 ? c.text0 : c.text1, c.bg0);
    }
    // A dot rides the curve at the playhead.
    if (std::isfinite(f.playhead)) {
        size_t cur = 0;
        float x = xOf(f, f.playhead);
        if (x >= r.pos.x && x <= r.pos.x + r.size.x) {
            nvgBeginPath(vg);
            nvgCircle(vg, x, yOf(f, shown(f.playhead, cur)), 3);
            nvgFillColor(vg, c.accent);
            nvgFill(vg);
        }
    }

    // Value scale at the left edge (volts, or the knob's own units), and a hint on empty lanes.
    draw::TextStyle scale{theme::fonts::mono(), theme::metrics::kTextRuler, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
    std::string hi = valueText(f, 1), lo = valueText(f, 0);
    if (drivesOutput(*l)) {
        char volts[16];
        snprintf(volts, sizeof(volts), "%g V", double(l->rangeMax));
        hi = volts;
        snprintf(volts, sizeof(volts), "%g V", double(l->rangeMin));
        lo = volts;
    }
    if (r.size.y >= 30) {
        // A backing keeps the scale readable where the line or a modulator's wave runs through it.
        float textH = theme::metrics::kTextRuler + 2;
        auto backing = [&](float y, const std::string& s) {
            draw::roundedRect(vg, Rect(r.pos.x + 1, y, draw::textWidth(vg, scale, s) + 4, textH), 2,
                              nvgTransRGBAf(c.bg0, 0.85f));
        };
        backing(r.pos.y + 1, hi);
        draw::text(vg, scale, r.pos.x + 3, r.pos.y + 2, hi);
        backing(r.pos.y + r.size.y - 1 - textH, lo);
        scale.align = NVG_ALIGN_LEFT | NVG_ALIGN_BOTTOM;
        draw::text(vg, scale, r.pos.x + 3, r.pos.y + r.size.y - 2, lo);
    }
    if (p.empty() && moved.empty() && !live && r.size.y >= 24) {
        // Clear of the line, wherever it lies.
        float middle = r.pos.y + r.size.y / 2, line = yOf(f, base);
        float hintY = std::fabs(middle - line) >= kHintClear ? middle : line + (line > middle ? -1 : 1) * kHintClear;
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2,
                             NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, hint, r.pos.x + r.size.x / 2, hintY,
                   ctx.state().armedShape ? "Drag across the lane to place the shape"
                   : waiting              ? "Draw to automate (dashed line: current value)"
                                          : "Click to add a point, or draw with D");
    }
    nvgRestore(vg);
}

} // namespace tessera
