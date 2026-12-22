#include "AutomationEditor.hpp"

#include "../../model/LaneModulators.hpp"
#include "../../model/Render.hpp"
#include "../../model/TempoMap.hpp"

#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/CurveCanvas.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/TrackActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Snap.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/MenuTextField.hpp"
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
        end.value = valueOf(before, double(end.t), editor.lane(frame) ? restValue(*editor.lane(frame)) : 0, cursor);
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

/// "1.5 beats": a length for a readout.
std::string beatsText(Tick ticks) {
    char text[32];
    double beats = double(ticks) / double(kPpq);
    snprintf(text, sizeof(text), "%g %s", std::round(beats * 100) / 100,
             std::fabs(beats - 1) < 1e-9 ? "beat" : "beats");
    return text;
}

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

/// Drags a live shape's handle: a fade grip (sideways), Depth (up and down, Shift fine) or the speed (sideways). The
/// shape stays out of the song, so a drag is no undo step; Keep makes the one step.
class AdjustShape : public LaneGesture {
  public:
    enum class Handle { FadeIn, FadeOut, Depth, Rate };
    AdjustShape(AutomationEditor& e, const LaneFrame& f, Vec press, Handle handle)
        : LaneGesture(e, f), handle(handle), press(press), start(e.ctx.state().liveShape->shape) {}
    void update(Vec pos, Modifiers mods) override {
        std::optional<LiveCurveShape>& live = editor.ctx.state().liveShape;
        if (!live)
            return;
        curveEdits::LiveShape& s = live->shape;
        s = start;
        Tick length = s.part.to - s.part.from;
        switch (handle) {
        case Handle::FadeIn: {
            Tick at = snapped(editor.tickAt(frame, pos.x), frame, mods.alt);
            s.fadeIn = std::clamp<Tick>(at - s.part.from, 0, length - s.fadeOut);
            break;
        }
        case Handle::FadeOut: {
            Tick at = snapped(editor.tickAt(frame, pos.x), frame, mods.alt);
            s.fadeOut = std::clamp<Tick>(s.part.to - at, 0, length - s.fadeIn);
            break;
        }
        case Handle::Depth: {
            float span = std::max(1.f, frame.rect.size.y - 2 * AutomationEditor::kPad);
            float dy = (press.y - pos.y) / span * (mods.shift ? kFineFactor : 1.f);
            s.depth = std::clamp(start.depth + dy, -1.f, 1.f);
            break;
        }
        case Handle::Rate: {
            int least = s.kind == curveEdits::ShapeKind::Steps ? 2 : 1;
            s.rate = std::clamp(start.rate + int(std::lround((pos.x - press.x) / 16)), least, 64);
            break;
        }
        }
    }
    void commit() override {}
    void cancel() override {
        if (editor.ctx.state().liveShape)
            editor.ctx.state().liveShape->shape = start;
    }
    std::string readout() const override {
        const std::optional<LiveCurveShape>& live = editor.ctx.state().liveShape;
        if (!live)
            return "";
        const curveEdits::LiveShape& s = live->shape;
        switch (handle) {
        case Handle::FadeIn:
            return "Fade in " + beatsText(s.fadeIn);
        case Handle::FadeOut:
            return "Fade out " + beatsText(s.fadeOut);
        case Handle::Depth:
            return "Depth " + editor.depthText(frame, s.depth);
        case Handle::Rate:
            return curveEdits::rateText(s.kind, s.rate);
        }
        return "";
    }
    CursorShape cursor() const override {
        return handle == Handle::Depth ? CursorShape::ResizeV : CursorShape::ResizeH;
    }
    bool autoScrollX() const override { return false; }

  private:
    Handle handle;
    Vec press;
    curveEdits::LiveShape start;
};

/// Select tool drag from empty space: picks a part of the lane, on the grid (Alt: free), and the points in it.
class PickPart : public LaneGesture {
  public:
    PickPart(AutomationEditor& e, const LaneFrame& f, Vec press)
        : LaneGesture(e, f), pressTick(e.tickAt(f, press.x)), was(e.ctx.state().autoSelection) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = std::max<Tick>(0, snapped(pressTick, frame, mods.alt));
        Tick b = std::max<Tick>(0, snapped(editor.tickAt(frame, pos.x), frame, mods.alt));
        editor.pickPart(frame, curveEdits::Part{std::min(a, b), std::max(a, b)});
    }
    void cancel() override { editor.ctx.state().autoSelection = was; }
    CursorShape cursor() const override { return CursorShape::IBeam; }

  private:
    double pressTick;
    AutoSelection was;
};

/// Drags the picked part's Scale handle (up: taller, away from the rest) or its Offset handle (up and down).
class ShapePart : public LaneGesture {
  public:
    ShapePart(AutomationEditor& e, const LaneFrame& f, Vec press, bool scaling)
        : LaneGesture(e, f), scaling(scaling), pressY(press.y), part(e.ctx.state().autoSelection.part) {
        const AutomationEnvelope* l = e.lane(f);
        rest = l ? restValue(*l) : 0;
    }
    void update(Vec pos, Modifiers mods) override {
        float dy = (pressY - pos.y) * (mods.shift ? kFineFactor : 1.f);
        if (scaling) {
            factor = std::max(0.f, 1 + dy / 80);
            result = curveEdits::scale(before, part, rest, factor);
        } else {
            amount = dy / std::max(1.f, frame.rect.size.y - 2 * AutomationEditor::kPad);
            result = curveEdits::offset(before, part, rest, amount);
        }
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (!(result == before) && !result.empty())
            editor.commit(frame, result, scaling ? "Scale automation part" : "Offset automation part",
                          curveEdits::pointsIn(result, part));
    }
    std::string readout() const override {
        char text[48];
        if (scaling) {
            snprintf(text, sizeof(text), "Scale %.0f%% toward %s", double(factor) * 100,
                     editor.valueText(frame, rest).c_str());
            return text;
        }
        const AutomationEnvelope* l = editor.lane(frame);
        if (l && drivesOutput(*l))
            snprintf(text, sizeof(text), "Offset %+.2f V", double(amount * (l->rangeMax - l->rangeMin)));
        else
            snprintf(text, sizeof(text), "Offset %+.0f%%", double(amount) * 100);
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }
    bool autoScrollX() const override { return false; }

  private:
    bool scaling;
    float pressY;
    curveEdits::Part part;
    float rest = 0, factor = 1, amount = 0;
    Points result;
};

/// Drags a transform box handle: scale values, stretch time or tilt the depth of the selected points.
class BoxEdit : public LaneGesture {
  public:
    using Handle = AutomationEditor::BoxHandle;
    BoxEdit(AutomationEditor& e, const LaneFrame& f, Handle handle)
        : LaneGesture(e, f), handle(handle), selected(e.selection(f)) {
        lo = 1, hi = 0;
        for (size_t i : selected) {
            lo = std::min(lo, before[i].value);
            hi = std::max(hi, before[i].value);
            first = std::min(first, before[i].t);
            last = std::max(last, before[i].t);
        }
    }
    void update(Vec pos, Modifiers mods) override {
        float v = editor.valueAt(frame, pos.y);
        Tick t = snapped(editor.tickAt(frame, pos.x), frame, mods.alt);
        float span = std::max(1e-4f, hi - lo);
        switch (handle) {
        case Handle::Top:
            if (mods.alt) // around the middle
                result = autoEdits::scaleSelection(before, selected, (lo + hi) / 2, (v - (lo + hi) / 2) / (span / 2),
                                                   first, 1);
            else
                result = autoEdits::scaleSelection(before, selected, lo, (v - lo) / span, first, 1);
            break;
        case Handle::Bottom:
            result = autoEdits::scaleSelection(before, selected, hi, (hi - v) / span, first, 1);
            break;
        case Handle::Left:
            result = autoEdits::scaleSelection(before, selected, 0, 1, last,
                                               last > first ? double(last - t) / double(last - first) : 1);
            break;
        case Handle::Right:
            result = autoEdits::scaleSelection(before, selected, 0, 1, first,
                                               last > first ? double(t - first) / double(last - first) : 1);
            break;
        case Handle::TopLeft:
            result = autoEdits::tilt(before, selected, lo, (v - lo) / span, 1);
            break;
        case Handle::TopRight:
            result = autoEdits::tilt(before, selected, lo, 1, (v - lo) / span);
            break;
        default:
            result = before;
        }
        editor.setPreview(frame, result);
    }
    void commit() override {
        editor.clearPreview();
        if (!(result == before))
            editor.commit(frame, result, "Transform automation points", selectedAfter());
    }
    CursorShape cursor() const override {
        return handle == Handle::Left || handle == Handle::Right ? CursorShape::ResizeH : CursorShape::ResizeV;
    }
    bool autoScrollX() const override { return false; }

  private:
    /// The transformed points, found again after sorting: each selected point moved by the same transform.
    Selection selectedAfter() const {
        Points moved;
        for (size_t i : selected)
            moved.push_back(before[i]);
        Selection out;
        for (size_t i = 0; i < result.size(); i++) {
            bool unchanged = false;
            for (const AutoPoint& q : before)
                unchanged |= q == result[i];
            // A point that wasn't in the lane before, or was selected, belongs to the transformed set.
            if (!unchanged || std::find(moved.begin(), moved.end(), result[i]) != moved.end())
                out.insert(i);
        }
        return out;
    }
    Handle handle;
    Selection selected;
    float lo, hi;
    Tick first = INT64_MAX, last = INT64_MIN;
    Points result;
};

} // namespace

// ---- Transform box ------------------------------------------------------------------------------------------

Rect AutomationEditor::selectionBox(const LaneFrame& f) const {
    Selection s = selection(f);
    const Points& p = points(f);
    if (s.size() < 2 || ctx.state().tool != Tool::Pointer || partOf(f))
        return Rect();
    float lo = 1, hi = 0;
    Tick first = INT64_MAX, last = INT64_MIN;
    for (size_t i : s) {
        if (i >= p.size())
            return Rect();
        lo = std::min(lo, p[i].value);
        hi = std::max(hi, p[i].value);
        first = std::min(first, p[i].t);
        last = std::max(last, p[i].t);
    }
    float x0 = xOf(f, double(first)), x1 = xOf(f, double(last));
    float y0 = yOf(f, hi), y1 = yOf(f, lo);
    return Rect(x0, y0, std::max(1.f, x1 - x0), std::max(1.f, y1 - y0));
}

AutomationEditor::BoxHandle AutomationEditor::boxHandleAt(const LaneFrame& f, Vec pos) const {
    Rect b = selectionBox(f);
    if (b.size.x <= 0)
        return BoxHandle::None;
    // Handles sit just outside the box, so they never cover the points at its corners.
    const float out = 7, hit = 5;
    float l = b.pos.x, r = b.getRight(), t = b.pos.y, bot = b.getBottom(), cx = b.getCenter().x, cy = b.getCenter().y;
    auto near = [&](float x, float y) { return std::fabs(pos.x - x) <= hit && std::fabs(pos.y - y) <= hit; };
    if (near(l - out, t - out))
        return BoxHandle::TopLeft;
    if (near(r + out, t - out))
        return BoxHandle::TopRight;
    if (near(cx, t - out))
        return BoxHandle::Top;
    if (near(cx, bot + out))
        return BoxHandle::Bottom;
    if (near(l - out, cy))
        return BoxHandle::Left;
    if (near(r + out, cy))
        return BoxHandle::Right;
    return BoxHandle::None;
}

// ---- State ----------------------------------------------------------------------------------------------------

const AutomationEnvelope* AutomationEditor::lane(const LaneFrame& f) const {
    TesseraModule* m = ctx.module();
    return m ? findLane(m->song(), f.owner, f.lane) : nullptr;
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
    m->perform(replaceLane(m->song(), f.owner, next, name));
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

AutomationEditor::PartHandles AutomationEditor::partHandles(const LaneFrame& f) const {
    PartHandles h;
    const curveEdits::Part* part = partOf(f);
    if (!part || f.rect.size.y < 16 || liveOf(f))
        return h;
    float x = std::max(f.rect.pos.x, xOf(f, double(part->from))) + 3;
    using namespace theme::metrics;
    h.scale = Rect(x, f.rect.pos.y + 2, kScalePill, kCurvePillHeight);
    h.offset = Rect(h.scale.getRight() + kCurvePillGap, f.rect.pos.y + 2, kOffsetPill, kCurvePillHeight);
    return h;
}

void AutomationEditor::edit(EditorContext& ctx, std::function<Points(const Points&, curveEdits::Part, float)> change,
                            const std::string& name, bool needsPart) {
    TesseraModule* m = ctx.module();
    AutoSelection sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? findLane(m->song(), sel.owner, sel.lane) : nullptr;
    if (!l)
        return;
    curveEdits::Part part = !sel.part.empty() ? sel.part
                            : needsPart       ? curveEdits::Part()
                                              : curveEdits::wholeCurve(l->points);
    if (part.empty())
        return;
    Points after = change(l->points, part, restValue(*l));
    if (after == l->points)
        return;
    AutomationEnvelope next = *l;
    next.points = after;
    m->perform(replaceLane(m->song(), sel.owner, next, name));
    ctx.state().autoSelection = AutoSelection{sel.owner, sel.lane, curveEdits::pointsIn(after, sel.part), sel.part};
}

void AutomationEditor::change(EditorContext& ctx, curveEdits::Change change, double grid) {
    keepShape(ctx);
    using Ch = curveEdits::Change;
    AutoSelection sel = ctx.state().autoSelection;
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* l = m ? findLane(m->song(), sel.owner, sel.lane) : nullptr;
    // Picked points with no part: the point kinds and Clear act on just those.
    if (l && sel.part.empty() && !sel.points.empty() &&
        (change == Ch::Hold || change == Ch::Straight || change == Ch::Curved || change == Ch::Clear)) {
        Points after = change == Ch::Clear ? autoEdits::deletePoints(l->points, sel.points)
                                           : autoEdits::setCurve(l->points, sel.points,
                                                                 change == Ch::Hold       ? CurveType::Hold
                                                                 : change == Ch::Straight ? CurveType::Linear
                                                                                          : CurveType::SCurve);
        if (change != Ch::Clear)
            for (size_t i : sel.points)
                if (i < after.size())
                    after[i].tension = 0;
        if (after == l->points)
            return;
        AutomationEnvelope next = *l;
        next.points = after;
        m->perform(
            replaceLane(m->song(), sel.owner, next, std::string(curveEdits::changeName(change)) + " automation"));
        ctx.state().autoSelection.points = change == Ch::Clear ? Selection{} : sel.points;
        return;
    }
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    edit(
        ctx,
        [change, step](const Points& p, curveEdits::Part part, float rest) {
            return curveEdits::apply(p, part, change, rest, step);
        },
        std::string(curveEdits::changeName(change)) + " automation", false);
}

void AutomationEditor::editLane(EditorContext& ctx, const LaneOwner& owner, AutomationId lane) {
    const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    if (live && !(live->owner == owner && live->lane == lane))
        keepShape(ctx);
    if (!ctx.state().autoSelection.on(owner, lane))
        ctx.state().autoSelection = AutoSelection{owner, lane, {}, {}};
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

AutomationEditor::ShapeHandles AutomationEditor::shapeHandles(const LaneFrame& f) const {
    ShapeHandles h;
    const LiveCurveShape* live = liveOf(f);
    if (!live)
        return h;
    const curveEdits::LiveShape& s = live->shape;
    const Rect& r = f.rect;
    float x0 = xOf(f, double(s.part.from)), x1 = xOf(f, double(s.part.to));
    h.band = Rect(x0, r.pos.y, x1 - x0, r.size.y);
    // The pills in a row from the part's left, kept inside the lane so a part near its edge still shows them.
    float total = theme::metrics::kDepthPill + theme::metrics::kKeepPill + theme::metrics::kCancelPill +
                  2 * theme::metrics::kCurvePillGap;
    if (curveEdits::shapeHasRate(s.kind))
        total += theme::metrics::kRatePill + theme::metrics::kCurvePillGap;
    float x = std::clamp(x0 + 3, r.pos.x + 3, std::max(r.pos.x + 3, r.pos.x + r.size.x - total - 3));
    float y = r.pos.y + 2;
    auto next = [&](float w) {
        Rect pill(x, y, w, theme::metrics::kCurvePillHeight);
        x += w + theme::metrics::kCurvePillGap;
        return pill;
    };
    h.depth = next(theme::metrics::kDepthPill);
    if (curveEdits::shapeHasRate(s.kind))
        h.rate = next(theme::metrics::kRatePill);
    h.keep = next(theme::metrics::kKeepPill);
    h.cancel = next(theme::metrics::kCancelPill);
    // The fade grips sit low on the part, on the line that shows how the shape grows, clear of the pills.
    h.fades = curveEdits::shapeHasFades(s.kind) && x1 - x0 >= 16 && r.size.y >= 30;
    float gy = r.pos.y + r.size.y - theme::metrics::kFadeRise - 2;
    h.fadeIn = Vec(xOf(f, double(s.part.from + s.fadeIn)), gy);
    h.fadeOut = Vec(xOf(f, double(s.part.to - s.fadeOut)), gy);
    return h;
}

void AutomationEditor::startShape(EditorContext& ctx, const LaneOwner& owner, AutomationId lane,
                                  curveEdits::ShapeKind kind, curveEdits::Part part) {
    if (part.empty())
        return;
    uint32_t seed = uint32_t(part.from * 31 + part.to) | 1;
    ctx.state().liveShape = LiveCurveShape{owner, lane, curveEdits::placeShape(kind, part, seed)};
    ctx.state().armedShape.reset();
}

void AutomationEditor::placeShape(EditorContext& ctx, curveEdits::ShapeKind kind) {
    std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    const AutoSelection& sel = ctx.state().autoSelection;
    if (live && live->owner == sel.owner && live->lane == sel.lane) {
        live->shape = curveEdits::changeShape(live->shape, kind);
        return;
    }
    keepShape(ctx);
    TesseraModule* m = ctx.module();
    if (!m || !findLane(m->song(), sel.owner, sel.lane))
        return;
    if (!sel.part.empty()) {
        startShape(ctx, sel.owner, sel.lane, kind, sel.part);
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
    const AutomationEnvelope* l = live && m ? findLane(m->song(), live->owner, live->lane) : nullptr;
    if (!l || live->shape.depth == 0)
        return;
    AutomationEnvelope next = *l;
    next.points = curveEdits::bakeShape(l->points, live->shape, restValue(*l));
    if (next.points == l->points)
        return;
    m->perform(replaceLane(m->song(), live->owner, next,
                           std::string(curveEdits::shapeName(live->shape.kind)) + " automation"));
    const curveEdits::Part part = live->shape.part;
    if (ctx.state().autoSelection.on(live->owner, live->lane))
        ctx.state().autoSelection =
            AutoSelection{live->owner, live->lane, curveEdits::pointsIn(next.points, part), part};
}

bool AutomationEditor::hasCurve(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    const AutoSelection& sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? findLane(m->song(), sel.owner, sel.lane) : nullptr;
    return l && (!sel.part.empty() || l->points.size() >= 2);
}

void AutomationEditor::copyShape(EditorContext& ctx) {
    keepShape(ctx);
    TesseraModule* m = ctx.module();
    AutoSelection sel = ctx.state().autoSelection;
    const AutomationEnvelope* l = m ? findLane(m->song(), sel.owner, sel.lane) : nullptr;
    if (!l)
        return;
    curveEdits::Part part = !sel.part.empty() ? sel.part : curveEdits::wholeCurve(l->points);
    curveEdits::CurveShape shape = curveEdits::copyShape(l->points, part, restValue(*l));
    if (shape.empty())
        return;
    ctx.state().copiedShape = shape;
    ctx.toast("Shape copied: pick a part of any curve and paste it there");
}

void AutomationEditor::pasteShape(EditorContext& ctx) {
    keepShape(ctx);
    if (ctx.state().copiedShape.empty())
        return;
    if (ctx.state().autoSelection.part.empty()) {
        ctx.toast("Pick a part of the lane first: drag across it with Select");
        return;
    }
    curveEdits::CurveShape shape = ctx.state().copiedShape;
    edit(
        ctx,
        [shape](const Points& p, curveEdits::Part part, float rest) {
            return curveEdits::pasteShape(p, part, rest, shape);
        },
        "Paste shape", true);
}

Selection AutomationEditor::selection(const LaneFrame& f) const {
    const AutoSelection& s = ctx.state().autoSelection;
    return s.on(f.owner, f.lane) ? s.points : Selection{};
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
        float d = std::hypot(xOf(f, double(p[i].t)) - pos.x, yOf(f, p[i].value) - pos.y);
        if (d <= best) {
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

CursorShape AutomationEditor::hover(const LaneFrame& f, Vec pos, Modifiers mods) {
    hovered = hitTest(f, pos);
    PartHandles handles = partHandles(f);
    if (handles.scale.contains(pos) || handles.offset.contains(pos))
        return CursorShape::ResizeV;
    hovered.box = hovered.point < 0 ? boxHandleAt(f, pos) : BoxHandle::None;
    if (hovered.box == BoxHandle::Left || hovered.box == BoxHandle::Right)
        return CursorShape::ResizeH;
    if (hovered.box != BoxHandle::None)
        return CursorShape::ResizeV;
    if (liveOf(f)) {
        ShapeHandles sh = shapeHandles(f);
        if (sh.depth.contains(pos))
            return CursorShape::ResizeV;
        if (sh.rate.contains(pos) || (sh.fades && (pos.minus(sh.fadeIn).norm() <= theme::metrics::kFadeGripHit ||
                                                   pos.minus(sh.fadeOut).norm() <= theme::metrics::kFadeGripHit)))
            return CursorShape::ResizeH;
        return sh.keep.contains(pos) || sh.cancel.contains(pos) ? CursorShape::Hand : CursorShape::Arrow;
    }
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
    if (hovered.point >= 0)
        return CursorShape::Move;
    if (hovered.handle >= 0 || (hovered.segment >= 0 && mods.ctrl))
        return CursorShape::ResizeV;
    return CursorShape::Arrow;
}

// ---- Mouse --------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> AutomationEditor::startGesture(const LaneFrame& f, Vec pos, int button, Modifiers mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT || !lane(f))
        return nullptr;
    // A live shape takes presses first: its handles, Keep and ✕. A press elsewhere in its part does nothing; one
    // outside it keeps the shape, and only that.
    if (liveOf(f)) {
        ShapeHandles sh = shapeHandles(f);
        using H = AdjustShape::Handle;
        if (sh.keep.contains(pos))
            keepShape(ctx);
        else if (sh.cancel.contains(pos))
            ctx.state().liveShape.reset();
        else if (sh.depth.contains(pos))
            return std::make_unique<AdjustShape>(*this, f, pos, H::Depth);
        else if (sh.rate.contains(pos))
            return std::make_unique<AdjustShape>(*this, f, pos, H::Rate);
        else if (sh.fades && pos.minus(sh.fadeIn).norm() <= theme::metrics::kFadeGripHit)
            return std::make_unique<AdjustShape>(*this, f, pos, H::FadeIn);
        else if (sh.fades && pos.minus(sh.fadeOut).norm() <= theme::metrics::kFadeGripHit)
            return std::make_unique<AdjustShape>(*this, f, pos, H::FadeOut);
        else if (!sh.band.contains(pos))
            keepShape(ctx);
        return nullptr;
    }
    if (ctx.state().liveShape)
        keepShape(ctx);
    if (std::optional<curveEdits::ShapeKind> kind = ctx.state().armedShape) {
        EditorContext* c = &ctx;
        return std::make_unique<ClickOrDrag>(std::make_unique<PlaceShape>(*this, f, pos, *kind), pos,
                                             [c] { c->state().armedShape.reset(); });
    }
    PartHandles handles = partHandles(f);
    if (handles.scale.contains(pos) || handles.offset.contains(pos))
        return std::make_unique<ShapePart>(*this, f, pos, handles.scale.contains(pos));
    Hover h = hitTest(f, pos);
    switch (ctx.state().tool) {
    case Tool::Draw:
        if (h.point < 0)
            return std::make_unique<DrawCurve>(*this, f, pos);
        break;
    case Tool::Paint:
        return std::make_unique<PaintSteps>(*this, f, pos);
    case Tool::Erase:
        return std::make_unique<ErasePoints>(*this, f, pos);
    default:
        break;
    }
    if (h.point < 0) {
        BoxHandle handle = boxHandleAt(f, pos);
        if (handle != BoxHandle::None)
            return std::make_unique<BoxEdit>(*this, f, handle);
    }
    if (h.point >= 0) {
        size_t i = size_t(h.point);
        Selection s = selection(f);
        if (!s.count(i)) {
            if (!mods.shift)
                s.clear();
            s.insert(i);
            select(f, s);
        }
        return std::make_unique<MovePoints>(*this, f, pos, i);
    }
    if (h.handle >= 0)
        return std::make_unique<BendSegment>(*this, f, pos, size_t(h.handle));
    if (h.segment >= 0 && mods.ctrl)
        return std::make_unique<MoveSegment>(*this, f, pos, size_t(h.segment));
    // Empty space: a drag picks a part of the lane (Shift+drag boxes points instead); a click adds a point (Alt: on
    // the curve, keeping its shape), or lets go of the part when one is picked.
    LaneFrame frame = f;
    bool alt = mods.alt;
    auto onClick = [this, frame, pos, alt] {
        const AutomationEnvelope* l = lane(frame);
        if (!l)
            return;
        if (partOf(frame)) {
            select(frame, {});
            return;
        }
        Points p = l->points;
        Tick t = snapped(tickAt(frame, pos.x), frame, alt);
        CurveType curve = stepped(frame) ? CurveType::Hold : CurveType::Linear;
        size_t i = alt ? autoEdits::insertOnCurve(p, t, restValue(*l))
                       : autoEdits::addPoint(p, t, valueAt(frame, pos.y), curve);
        commit(frame, p, "Add automation point", {i});
    };
    std::unique_ptr<DragGesture> drag;
    if (mods.shift)
        drag = std::make_unique<SelectBox>(*this, f, pos, true);
    else
        drag = std::make_unique<PickPart>(*this, f, pos);
    return std::make_unique<ClickOrDrag>(std::move(drag), pos, onClick);
}

void AutomationEditor::doubleClick(const LaneFrame& f, Vec pos, Modifiers mods) {
    Hover h = hitTest(f, pos);
    if (h.point < 0)
        return;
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
    rack::ui::Menu* menu = rack::createMenu();
    appendLaneMenu(menu, ctx, f.owner, f.lane, f.snap);
}

void AutomationEditor::openPointMenu(const LaneFrame& f, size_t point) {
    rack::ui::Menu* menu = rack::createMenu();
    Selection s = selection(f);
    menu->addChild(rack::createMenuLabel(s.size() == 1 ? "Point" : std::to_string(s.size()) + " points"));
    menu->addChild(rack::createMenuLabel("Curve to the next point"));
    // The toolbox's names (Hold, Straight, Curved), plus the one kind it has no button for.
    static const char* const curves[] = {"Hold", "Straight", "Slow, then fast", "Curved"};
    const Points& p = points(f);
    CurveType current = point < p.size() ? p[point].curve : CurveType::Linear;
    LaneFrame frame = f;
    for (int c = 0; c < 4; c++) {
        CurveType curve = CurveType(c);
        menu->addChild(rack::createCheckMenuItem(
            curves[c], "", [current, curve] { return current == curve; },
            [this, frame, s, curve] {
                commit(frame, autoEdits::setCurve(points(frame), s, curve), "Set automation curve", s);
            }));
    }
    menu->addChild(new rack::ui::MenuSeparator);
    const AutomationEnvelope* l = lane(f);
    const devices::ParamInfo* knob =
        l && l->paramTarget.valid() ? deviceActions::infoOf(ctx.module()->song(), l->paramTarget) : nullptr;
    if (knob && point < p.size()) {
        // A knob lane: values in the knob's own units, choices by name.
        if (knob->kind == devices::ParamInfo::Kind::Choice) {
            menu->addChild(rack::createMenuLabel("Value"));
            for (size_t i = 0; i < knob->choices.size(); i++) {
                float v = devices::normalize(*knob, float(i));
                menu->addChild(rack::createCheckMenuItem(
                    knob->choices[i], "", [cur = p[point].value, v] { return std::fabs(cur - v) < 1e-4f; },
                    [this, frame, s, v] {
                        commit(frame, autoEdits::setValue(points(frame), s, v), "Set automation value", s);
                    }));
            }
        } else {
            menu->addChild(rack::createMenuLabel(std::string("Value") + (*knob->unit ? " (" : "") + knob->unit +
                                                 (*knob->unit ? ")" : "")));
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
        menu->addChild(rack::createMenuLabel("Value (volts)"));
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
    menu->addChild(rack::createMenuItem("Delete", shortcutLabel(Action::Delete), [this, frame, s] {
        commit(frame, autoEdits::deletePoints(points(frame), s), "Delete automation points", {});
    }));
}

// ---- Keyboard -----------------------------------------------------------------------------------------------

bool AutomationEditor::handleAction(Action action, double grid, double pasteAt) {
    TesseraModule* m = ctx.module();
    AutoSelection sel = ctx.state().autoSelection;
    if (!m || !sel.lane.valid())
        return false;
    const AutomationEnvelope* l = findLane(m->song(), sel.owner, sel.lane);
    if (!l)
        return false;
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
        auto* item = rack::createMenuItem(text, "", [c, owner, id] {
            if (TesseraModule* m = c->module())
                m->startLearn(owner, id);
        });
        menu->addChild(item);
    };
    if (lane.paramTarget.valid()) {
        menu->addChild(rack::createMenuLabel("Records the device knob as you turn it"));
    } else if (owner.clip.valid()) {
        // Knobs and AUTO REC are set on the track's lane; a clip lane can be linked to a MIDI control.
        menu->addChild(rack::createMenuLabel(lane.midi.valid() ? "Records " + midiControlName(lane.midi)
                                                               : "Records what the track's lane on " +
                                                                     laneOutputLabel(lane) + " records"));
        learnItem("Learn: move a MIDI control");
    } else {
        std::string from = lane.midi.valid()               ? midiControlName(lane.midi)
                           : lane.source == AutoSource::Cv ? std::string("AUTO REC input")
                           : !lane.targets.empty()         ? std::string("The mapped knob")
                                                           : std::string("Nothing (you draw it)");
        menu->addChild(rack::createSubmenuItem("Records from", from, [edit, lane, c, owner, id](rack::ui::Menu* sub) {
            sub->addChild(rack::createMenuLabel("A MIDI control"));
            for (MidiControl control : trackActions::commonMidiControls())
                sub->addChild(rack::createCheckMenuItem(
                    midiControlName(control), "", [l = lane, control] { return l.midi == control; },
                    edit("Record " + midiControlName(control),
                         [control](AutomationEnvelope& l) { l.midi = control; })));
            if (lane.midi.valid() &&
                std::find(trackActions::commonMidiControls().begin(), trackActions::commonMidiControls().end(),
                          lane.midi) == trackActions::commonMidiControls().end())
                sub->addChild(rack::createCheckMenuItem(midiControlName(lane.midi), "", [] { return true; }, [] {}));
            sub->addChild(rack::createMenuItem("Another: move it on your controller", "", [c, owner, id] {
                if (TesseraModule* m = c->module())
                    m->startLearn(owner, id);
            }));
            sub->addChild(new rack::ui::MenuSeparator);
            sub->addChild(rack::createCheckMenuItem(
                "The mapped knob (turn it by hand)", "",
                [l = lane] { return !l.midi.valid() && l.source == AutoSource::Knob && !l.targets.empty(); },
                edit("Record from the knob", [](AutomationEnvelope& l) {
                    l.midi = MidiControl();
                    l.source = AutoSource::Knob;
                })));
            sub->addChild(rack::createCheckMenuItem(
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
            menu->addChild(rack::createSubmenuItem(
                "AUTO REC channel", std::to_string(channel + 1), [edit, channel](rack::ui::Menu* sub) {
                    for (int k = 0; k < kMaxAutomationLanes; k++)
                        sub->addChild(rack::createCheckMenuItem(
                            "Channel " + std::to_string(k + 1), "", [k, channel] { return k == channel; },
                            edit("Set AUTO REC channel", [k](AutomationEnvelope& l) { l.recInput = k; })));
                }));
        }
    }
    if (!lane.midi.valid() && (lane.paramTarget.valid() || owner.track.valid())) {
        static const char* const modes[] = {"Touch (while it moves)", "Latch (from the first move)",
                                            "Write (all the time)"};
        static const char* const modeNames[] = {"Touch", "Latch", "Write"};
        menu->addChild(
            rack::createSubmenuItem("Record mode", modeNames[int(lane.recordMode)], [edit, lane](rack::ui::Menu* sub) {
                for (int i = 0; i < 3; i++) {
                    AutoRecordMode mode = AutoRecordMode(i);
                    sub->addChild(rack::createCheckMenuItem(
                        modes[i], "", [cur = lane.recordMode, mode] { return cur == mode; },
                        edit("Set record mode", [mode](AutomationEnvelope& l) { l.recordMode = mode; })));
                }
            }));
    }
    menu->addChild(rack::createCheckMenuItem(
        "Don't record this lane (keep what's there)", "", [k = lane.noRecord] { return k; },
        edit("Toggle don't record", [](AutomationEnvelope& l) { l.noRecord = !l.noRecord; })));
}

void AutomationEditor::appendLaneMenu(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId id,
                                      double grid) {
    TesseraModule* m = ctx.module();
    const AutomationEnvelope* lane = m ? findLane(m->song(), owner, id) : nullptr;
    if (!lane)
        return;
    EditorContext* c = &ctx;
    // Changes a copy of the lane and records it.
    LaneEdit edit = [c, owner, id](const std::string& name, std::function<void(AutomationEnvelope&)> change) {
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
    menu->addChild(rack::createMenuLabel(lane->name));
    menu->addChild(new MenuTextField(lane->name, [edit](const std::string& name) {
        if (!name.empty())
            edit("Rename lane", [name](AutomationEnvelope& l) { l.name = name; })();
    }));
    // A knob lane turns a device knob: it has no output, voltage range or slew.
    bool knob = lane->paramTarget.valid();
    if (lane->drive == LaneDrive::Tempo) {
        // The lane adds to the knob, so its range is how far it reaches either way.
        menu->addChild(rack::createMenuLabel("Adds to the TEMPO knob: turning it moves the whole lane"));
        char now[24];
        snprintf(now, sizeof(now), "±%g BPM", double(lane->rangeMax));
        menu->addChild(rack::createSubmenuItem("Range", now, [edit, lane](rack::ui::Menu* sub) {
            for (float span : kTempoSpans) {
                char name[24];
                snprintf(name, sizeof(name), "±%g BPM", double(span));
                // The points keep their tempo: only the scale changes.
                sub->addChild(rack::createCheckMenuItem(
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
        menu->addChild(rack::createMenuLabel(turns));
    } else {
        menu->addChild(rack::createSubmenuItem(
            "Output", "AUTO " + std::to_string(lane->outputIndex + 1), [c, owner, id, lane](rack::ui::Menu* sub) {
                for (int o = 0; o < kMaxAutomationLanes; o++)
                    sub->addChild(rack::createCheckMenuItem(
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
        menu->addChild(rack::createSubmenuItem(
            "Voltage range", voltageRangeText(lane->rangeMin, lane->rangeMax), [edit, lane](rack::ui::Menu* sub) {
                appendVoltageRangeItems(
                    sub, lane->rangeMin, lane->rangeMax,
                    [edit](std::optional<float> bottom, std::optional<float> top, const std::string& name) {
                        edit(name, [bottom, top](AutomationEnvelope& l) {
                            float lo = bottom.value_or(l.rangeMin), hi = top.value_or(l.rangeMax);
                            if (lo < hi) {
                                l.rangeMin = lo;
                                l.rangeMax = hi;
                            }
                        })();
                    });
            }));
        menu->addChild(
            rack::createSubmenuItem("Slew", lane->slewMs > 0 ? std::to_string(int(lane->slewMs)) + " ms" : "Off",
                                    [edit, lane](rack::ui::Menu* sub) {
                                        for (float ms : {0.f, 2.f, 5.f, 10.f, 25.f, 50.f, 100.f})
                                            sub->addChild(rack::createCheckMenuItem(
                                                ms == 0 ? "Off" : std::to_string(int(ms)) + " ms", "",
                                                [ms, cur = lane->slewMs] { return cur == ms; },
                                                edit("Set slew", [ms](AutomationEnvelope& l) { l.slewMs = ms; })));
                                    }));
    }
    if (owner.clip.valid())
        menu->addChild(rack::createSubmenuItem(
            "With the track's lane", lane->combine == CombineMode::Override ? "Override" : "Modulate",
            [edit, lane](rack::ui::Menu* sub) {
                sub->addChild(rack::createCheckMenuItem(
                    "Override (the clip wins)", "", [m = lane->combine] { return m == CombineMode::Override; },
                    edit("Clip lane overrides", [](AutomationEnvelope& l) { l.combine = CombineMode::Override; })));
                sub->addChild(rack::createCheckMenuItem(
                    "Modulate (added around the middle)", "",
                    [m = lane->combine] { return m == CombineMode::Modulate; },
                    edit("Clip lane modulates", [](AutomationEnvelope& l) { l.combine = CombineMode::Modulate; })));
            }));
    menu->addChild(rack::createCheckMenuItem(
        "Mute", "", [mute = lane->mute] { return mute; },
        edit("Toggle lane mute", [](AutomationEnvelope& l) { l.mute = !l.mute; })));
    // The master has no arm, so its lane never records.
    bool masterLane = owner.track.valid() && owner.track == m->song().master.id;
    if (!masterLane) {
        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel("Recording (when the track records)"));
        appendRecordingItems(menu, ctx, owner, *lane, edit);
    }

    // The curve toolbox's actions, the same names and the same edits (docs/design/CURVES.md): on the picked part, or
    // the whole lane.
    menu->addChild(new rack::ui::MenuSeparator);
    bool picked = ctx.state().autoSelection.on(owner, id) && !ctx.state().autoSelection.part.empty();
    menu->addChild(rack::createMenuLabel(picked ? "Curve: the picked part" : "Curve: the whole lane"));
    // A lane with only modulators has no points for these to change.
    bool noPoints = lane->points.size() < 2 && !picked;
    using Ch = curveEdits::Change;
    auto change = [&](Ch kind, const char* right) {
        auto* item = rack::createMenuItem(curveEdits::changeName(kind), right, [c, owner, id, kind, grid] {
            editLane(*c, owner, id);
            AutomationEditor::change(*c, kind, grid);
        });
        item->disabled = noPoints;
        menu->addChild(item);
    };
    change(Ch::Smooth, "");
    change(Ch::Simplify, "");
    change(Ch::Quantize, "Q");
    change(Ch::Reverse, "");
    change(Ch::Invert, "");
    change(Ch::Hold, "");
    change(Ch::Straight, "");
    change(Ch::Curved, "");
    auto* copy = rack::createMenuItem("Copy shape", picked ? "Ctrl+C" : "", [c, owner, id] {
        editLane(*c, owner, id);
        copyShape(*c);
    });
    copy->disabled = noPoints;
    menu->addChild(copy);
    auto* paste = rack::createMenuItem("Paste shape", "Ctrl+V", [c] { pasteShape(*c); });
    paste->disabled = !picked || ctx.state().copiedShape.empty();
    menu->addChild(paste);
    change(Ch::Clear, "");
    menu->addChild(rack::createSubmenuItem(
        "Shape", picked ? "on the part" : "drag across the lane", [c, owner, id](rack::ui::Menu* sub) {
            for (int k = 0; k <= int(curveEdits::ShapeKind::Jitter); k++) {
                auto kind = curveEdits::ShapeKind(k);
                sub->addChild(rack::createMenuItem(curveEdits::shapeName(kind), "", [c, owner, id, kind] {
                    editLane(*c, owner, id);
                    placeShape(*c, kind);
                }));
            }
        }));

    // The modulators adding onto the lane's AUTO channel (DECISIONS §211).
    if (owner.track.valid() && drivesOutput(*lane) && !masterLane) {
        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel("Modulators on this lane"));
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
            menu->addChild(rack::createSubmenuItem("~ " + mod->name, "", [c, modId, routes, here](rack::ui::Menu* sub) {
                sub->addChild(rack::createMenuItem("Open its settings", "click its chip",
                                                   [c, modId] { deviceActions::showModulator(*c, modId); }));
                // One that moves other things too only leaves this lane.
                if (routes > 1)
                    sub->addChild(rack::createMenuItem("Take it off this lane", "", [c, modId, here] {
                        if (TesseraModule* m2 = c->module())
                            m2->perform(removeRoute(m2->song(), modId, here));
                    }));
                else
                    sub->addChild(rack::createMenuItem("Delete modulator", "", [c, modId] {
                        if (TesseraModule* m2 = c->module())
                            m2->perform(removeModulator(m2->song(), modId));
                    }));
            }));
        }
        if (!mods.empty()) {
            auto* convert = rack::createMenuItem("Convert to points", "", [c, track, id] {
                TesseraModule* m2 = c->module();
                if (!m2)
                    return;
                if (CommandPtr command = convertToPoints(m2->song(), track, id, convertEnd(m2->song())))
                    m2->perform(std::move(command));
            });
            convert->disabled = !convertToPoints(m->song(), track, id, convertEnd(m->song()));
            menu->addChild(convert);
        }
        menu->addChild(rack::createSubmenuItem("Add a modulator", "", [c, track, channel](rack::ui::Menu* sub) {
            for (ModulatorType type : {ModulatorType::Lfo, ModulatorType::Steps, ModulatorType::Random,
                                       ModulatorType::Curve, ModulatorType::Ramp})
                sub->addChild(rack::createMenuItem(devices::modulatorInfo(type).name, "", [c, track, channel, type] {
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

    menu->addChild(new rack::ui::MenuSeparator);
    // The engine plays track lanes only; the master's lane moves its fader and nothing else.
    if (owner.track.valid() && !knob && !masterLane) {
        menu->addChild(rack::createMenuLabel("Knobs this lane turns (no cable needed)"));
        const char* mapLabel =
            lane->targets.empty() ? "Map a knob: touch it in the rack" : "Map another knob: touch it in the rack";
        auto* learn = rack::createMenuItem(mapLabel, "", [c, owner, id] {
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
            menu->addChild(rack::createSubmenuItem(name, "", [edit, k, target](rack::ui::Menu* sub) {
                struct Span {
                    const char* name;
                    float min, max;
                };
                static const Span spans[] = {{"Full range", 0, 1},
                                             {"Lower half", 0, 0.5f},
                                             {"Upper half", 0.5f, 1},
                                             {"Middle half", 0.25f, 0.75f},
                                             {"Reversed", 1, 0}};
                sub->addChild(rack::createMenuLabel("How far the lane turns it"));
                for (const Span& span : spans)
                    sub->addChild(rack::createCheckMenuItem(
                        span.name, "", [target, span] { return target.min == span.min && target.max == span.max; },
                        edit("Set mapped range", [k, span](AutomationEnvelope& l) {
                            if (k < l.targets.size()) {
                                l.targets[k].min = span.min;
                                l.targets[k].max = span.max;
                            }
                        })));
                sub->addChild(new rack::ui::MenuSeparator);
                sub->addChild(
                    rack::createMenuItem("Remove mapping", "", edit("Remove mapping", [k](AutomationEnvelope& l) {
                                             if (k < l.targets.size())
                                                 l.targets.erase(l.targets.begin() + long(k));
                                         })));
            }));
        }
    } else {
        menu->addChild(rack::createMenuLabel("Knobs are mapped on the track's lane for this AUTO channel"));
    }

    menu->addChild(new rack::ui::MenuSeparator);
    menu->addChild(rack::createMenuItem("Delete lane", "", [c, owner, id] {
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
    float rest = restValue(*l);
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

    // The picked part: a band across the lane. A live shape's part is in the handles' colour.
    const LiveCurveShape* live = liveOf(f);
    const curveEdits::Part* part = live ? &live->shape.part : partOf(f);
    if (part) {
        NVGcolor band = live ? c.queue : c.select;
        float x0 = xOf(f, double(part->from)), x1 = xOf(f, double(part->to));
        nvgBeginPath(vg);
        nvgRect(vg, x0, r.pos.y, x1 - x0, r.size.y);
        nvgFillColor(vg, nvgTransRGBAf(band, 0.12f));
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRect(vg, x0, r.pos.y, 1, r.size.y);
        nvgRect(vg, x1 - 1, r.pos.y, 1, r.size.y);
        nvgFillColor(vg, nvgTransRGBAf(band, 0.7f));
        nvgFill(vg);
    }
    // The curve as it would play: with the live shape added.
    auto shown = [&](double t, size_t& cur) {
        float v = valueOf(p, t, rest, cur);
        return live ? std::clamp(v + curveEdits::shapeAt(live->shape, t, rest), 0.f, 1.f) : v;
    };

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

    // The curve, sampled every 2 px; the area under it (from the rest line) faintly filled.
    float zero = yOf(f, rest);
    size_t cursor = 0;
    nvgBeginPath(vg);
    bool first = true;
    for (float x = r.pos.x; x <= r.pos.x + r.size.x + 2; x += 2) {
        float y = yOf(f, shown(tickAt(f, x), cursor));
        if (first) {
            nvgMoveTo(vg, x, zero);
            first = false;
        }
        nvgLineTo(vg, x, y);
    }
    nvgLineTo(vg, r.pos.x + r.size.x + 2, zero);
    nvgClosePath(vg);
    nvgFillColor(vg, nvgTransRGBAf(own, 0.12f));
    nvgFill(vg);

    cursor = 0;
    nvgBeginPath(vg);
    first = true;
    for (float x = r.pos.x; x <= r.pos.x + r.size.x + 2; x += 2) {
        float y = yOf(f, shown(tickAt(f, x), cursor));
        first ? nvgMoveTo(vg, x, y) : nvgLineTo(vg, x, y);
        first = false;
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
    for (size_t i = 0; i < p.size(); i++) {
        float x = xOf(f, double(p[i].t));
        if (x < r.pos.x - 8 || x > r.pos.x + r.size.x + 8)
            continue;
        float y = yOf(f, p[i].value);
        bool hot = hovered.lane == f.lane && hovered.point == int(i);
        nvgBeginPath(vg);
        nvgCircle(vg, x, y, kPointRadius + (hot ? 1 : 0));
        if (selected.count(i)) {
            nvgFillColor(vg, c.select);
            nvgFill(vg);
        } else {
            nvgFillColor(vg, c.bg0);
            nvgFill(vg);
            nvgStrokeColor(vg, color);
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        }
    }
    // What is being recorded into this lane right now, in red, over the old curve.
    if (TesseraModule* m = ctx.module())
        if (const AutomationEnvelope* recorded = findLane(m->song(), f.owner, f.lane)) {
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
    // The transform box and its handles.
    Rect box = selectionBox(f);
    if (box.size.x > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, box.pos.x - 0.5f, box.pos.y - 0.5f, box.size.x + 1, box.size.y + 1);
        nvgStrokeColor(vg, nvgTransRGBAf(c.select, 0.6f));
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
        const float out = 7;
        float l = box.pos.x, r = box.getRight(), t = box.pos.y, b = box.getBottom();
        Vec handles[] = {Vec(l - out, t - out),           Vec(r + out, t - out),
                         Vec(box.getCenter().x, t - out), Vec(box.getCenter().x, b + out),
                         Vec(l - out, box.getCenter().y), Vec(r + out, box.getCenter().y)};
        for (Vec hp : handles) {
            nvgBeginPath(vg);
            nvgRect(vg, hp.x - 3, hp.y - 3, 6, 6);
            nvgFillColor(vg, c.bg0);
            nvgFill(vg);
            nvgStrokeColor(vg, c.select);
            nvgStroke(vg);
        }
    }
    // A live shape's handles: the fade line with its grips, then the pills.
    if (live) {
        using namespace theme::metrics;
        ShapeHandles sh = shapeHandles(f);
        if (sh.fades) {
            float low = r.pos.y + r.size.y - 2;
            nvgBeginPath(vg);
            nvgMoveTo(vg, sh.band.pos.x, low);
            nvgLineTo(vg, sh.fadeIn.x, sh.fadeIn.y);
            nvgLineTo(vg, sh.fadeOut.x, sh.fadeOut.y);
            nvgLineTo(vg, sh.band.getRight(), low);
            nvgStrokeColor(vg, nvgTransRGBAf(c.queue, 0.8f));
            nvgStrokeWidth(vg, 1.25f);
            nvgStroke(vg);
            for (Vec g : {sh.fadeIn, sh.fadeOut}) {
                nvgBeginPath(vg);
                nvgMoveTo(vg, g.x, g.y - kFadeGrip);
                nvgLineTo(vg, g.x + kFadeGrip, g.y);
                nvgLineTo(vg, g.x, g.y + kFadeGrip);
                nvgLineTo(vg, g.x - kFadeGrip, g.y);
                nvgClosePath(vg);
                nvgFillColor(vg, c.queue);
                nvgFill(vg);
            }
        }
        draw::TextStyle ink{theme::fonts::uiStrong(), kTextRuler, c.ink, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::TextStyle plain = ink;
        plain.color = c.text0;
        const curveEdits::LiveShape& s = live->shape;
        auto pill = [&](Rect rect, NVGcolor fill, const draw::TextStyle& style, const std::string& label) {
            draw::roundedRect(vg, rect, rect.size.y / 2, fill);
            if (!label.empty())
                draw::text(vg, style, rect.getCenter().x, rect.getCenter().y, label);
        };
        pill(sh.depth, c.queue, ink, "Depth " + depthText(f, s.depth));
        if (sh.rate.size.x > 0)
            pill(sh.rate, c.queue, ink, curveEdits::rateText(s.kind, s.rate));
        pill(sh.keep, c.accent, ink, "Keep");
        pill(sh.cancel, c.line1, plain, "");
        // ✕ drawn as two strokes: the UI font may not have the sign.
        Vec m = sh.cancel.getCenter();
        nvgBeginPath(vg);
        nvgMoveTo(vg, m.x - 3, m.y - 3);
        nvgLineTo(vg, m.x + 3, m.y + 3);
        nvgMoveTo(vg, m.x + 3, m.y - 3);
        nvgLineTo(vg, m.x - 3, m.y + 3);
        nvgStrokeColor(vg, c.text0);
        nvgStrokeWidth(vg, 1.25f);
        nvgStroke(vg);
    }
    // The part's Scale and Offset handles.
    PartHandles handles = partHandles(f);
    if (handles.scale.size.x > 0) {
        draw::TextStyle pill{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.text0,
                             NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        for (auto [rect, label] : {std::pair<Rect, const char*>{handles.scale, "Scale"},
                                   std::pair<Rect, const char*>{handles.offset, "Offset"}}) {
            draw::roundedRect(vg, rect, rect.size.y / 2, c.line1);
            draw::text(vg, pill, rect.getCenter().x, rect.getCenter().y, label);
        }
    }
    // The bend handle of the hovered segment.
    if (hovered.lane == f.lane && hovered.segment >= 0 && size_t(hovered.segment) + 1 < p.size() &&
        p[size_t(hovered.segment)].curve != CurveType::Hold) {
        size_t i = size_t(hovered.segment);
        double mid = (double(p[i].t) + double(p[i + 1].t)) / 2;
        size_t cur = i;
        nvgBeginPath(vg);
        nvgCircle(vg, xOf(f, mid), yOf(f, valueOf(p, mid, rest, cur)), 2.5f);
        nvgFillColor(vg, hovered.handle >= 0 ? c.text0 : c.text1);
        nvgFill(vg);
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
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2,
                             NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, hint, r.pos.x + r.size.x / 2, r.pos.y + r.size.y / 2,
                   ctx.state().armedShape ? "Drag across the lane to place the shape"
                                          : "Click to add a point, or draw with D");
    }
    nvgRestore(vg);
}

} // namespace tessera
