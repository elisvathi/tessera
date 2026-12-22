// Curves on the notes: the piano roll's curve toolbox (docs/design/CURVES.md step 4). The picked curve is drawn on
// every note, resting on the note's row, with one scale for every note; Select picks a part across the clip, Draw
// writes every note under the stroke, and the selected notes limit an edit to them.
#include "../../model/NoteCurveEdits.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/NoteOperators.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Snap.hpp"
#include "../widgets/Draw.hpp"
#include "AutomationEditor.hpp"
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

constexpr float kSemitones = 96;    // Pitch's span: −48..48
constexpr float kFineFactor = 0.1f; // Shift on a drag

/// "2 beats" for a readout.
std::string beatsLength(Tick ticks) {
    char text[32];
    double beats = double(ticks) / double(kPpq);
    snprintf(text, sizeof(text), "%g %s", std::round(beats * 100) / 100,
             std::fabs(beats - 1) < 1e-9 ? "beat" : "beats");
    return text;
}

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

/// Select drag across the notes: picks a part of time (on the grid; Alt free).
class PickNotePart : public CurveGesture {
  public:
    PickNotePart(PianoRollView& view, expr::Curve curve, Vec press)
        : CurveGesture(view, curve), pressTick(tickAt(press)), was(view.context().state().noteCurve.part) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(pressTick, mods.alt), b = snapped(tickAt(pos), mods.alt);
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        ctx.state().noteCurve.part = part;
    }
    void cancel() override { ctx.state().noteCurve.part = was; }
    std::string readout() const override { return part.empty() ? "" : beatsLength(part.to - part.from); }
    CursorShape cursor() const override { return CursorShape::IBeam; }
    bool autoScrollX() const override { return true; }

  private:
    double pressTick;
    curveEdits::Part was, part;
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
        if (result == before) {
            view.clearPreview();
            return;
        }
        finish(result, "Draw " + noteCurveActions::what(ctx));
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

/// The part's Scale handle (up: taller, away from the rest) or Offset handle (up and down; Pitch by whole
/// semitones, Alt free).
class ScaleNoteCurves : public CurveGesture {
  public:
    ScaleNoteCurves(PianoRollView& view, expr::Curve curve, Vec press, bool scaling, float spanPx)
        : CurveGesture(view, curve), scaling(scaling), spanPx(std::max(1.f, spanPx)), pressY(press.y),
          part(view.context().state().noteCurve.part) {}
    void update(Vec pos, Modifiers mods) override {
        float dy = (pressY - pos.y) * (mods.shift ? kFineFactor : 1.f);
        float r = rest;
        if (scaling) {
            factor = std::max(0.f, 1 + dy / 80);
            float f = factor;
            result = noteCurves::editNotes(before, reach, curve, rest, part,
                                           [r, f](const auto& p, auto s) { return curveEdits::scale(p, s, r, f); });
        } else {
            amount = dy / spanPx;
            if (curve == expr::Curve::Pitch && !mods.alt)
                amount = std::round(amount * kSemitones) / kSemitones;
            float a = amount;
            result = noteCurves::editNotes(before, reach, curve, rest, part,
                                           [r, a](const auto& p, auto s) { return curveEdits::offset(p, s, r, a); });
        }
        view.setPreview(result);
    }
    void commit() override {
        if (result.empty()) {
            view.clearPreview();
            return;
        }
        finish(result, std::string(scaling ? "Scale " : "Offset ") + noteCurveActions::what(ctx));
    }
    std::string readout() const override {
        if (scaling) {
            char text[32];
            snprintf(text, sizeof(text), "Scale %.0f%% toward the note", double(factor) * 100);
            return text;
        }
        return "Offset " + noteCurveActions::unitText(noteCurveActions::track(ctx), curve, amount);
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    bool scaling;
    float spanPx, pressY;
    curveEdits::Part part;
    float factor = 1, amount = 0;
    NoteList result;
};

/// An armed shape: drag across the notes to pick the part it goes on, then its handles show.
class PlaceNoteShape : public CurveGesture {
  public:
    PlaceNoteShape(PianoRollView& view, expr::Curve curve, Vec press, curveEdits::ShapeKind kind)
        : CurveGesture(view, curve), kind(kind), pressTick(tickAt(press)), was(view.context().state().noteCurve.part) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(pressTick, mods.alt), b = snapped(tickAt(pos), mods.alt);
        part = curveEdits::Part{std::min(a, b), std::max(a, b)};
        ctx.state().noteCurve.part = part;
    }
    void commit() override {
        ctx.state().armedShape.reset();
        if (!part.empty())
            noteCurveActions::startShape(ctx, kind, part);
    }
    void cancel() override { ctx.state().noteCurve.part = was; }
    std::string readout() const override {
        return std::string(curveEdits::shapeName(kind)) + " on " + beatsLength(part.to - part.from);
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    curveEdits::ShapeKind kind;
    double pressTick;
    curveEdits::Part was, part;
};

/// Drags a live shape's handle: a fade grip, Depth or the speed. The shape stays out of the song until Keep.
class AdjustNoteShape : public CurveGesture {
  public:
    enum class Handle { FadeIn, FadeOut, Depth, Rate };
    AdjustNoteShape(PianoRollView& view, expr::Curve curve, Vec press, Handle handle, float spanPx)
        : CurveGesture(view, curve), handle(handle), press(press), spanPx(std::max(1.f, spanPx)),
          start(view.context().state().liveShape->shape) {}
    void update(Vec pos, Modifiers mods) override {
        std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (!live)
            return;
        curveEdits::LiveShape& s = live->shape;
        s = start;
        Tick length = s.part.to - s.part.from;
        switch (handle) {
        case Handle::FadeIn:
            s.fadeIn = std::clamp<Tick>(snapped(tickAt(pos), mods.alt) - s.part.from, 0, length - s.fadeOut);
            break;
        case Handle::FadeOut:
            s.fadeOut = std::clamp<Tick>(s.part.to - snapped(tickAt(pos), mods.alt), 0, length - s.fadeIn);
            break;
        case Handle::Depth: {
            float dy = (press.y - pos.y) / spanPx * (mods.shift ? kFineFactor : 1.f);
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
    void cancel() override {
        if (ctx.state().liveShape)
            ctx.state().liveShape->shape = start;
    }
    std::string readout() const override {
        const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (!live)
            return "";
        const curveEdits::LiveShape& s = live->shape;
        switch (handle) {
        case Handle::FadeIn:
            return "Fade in " + beatsLength(s.fadeIn);
        case Handle::FadeOut:
            return "Fade out " + beatsLength(s.fadeOut);
        case Handle::Depth:
            return "Depth " + noteCurveActions::unitText(noteCurveActions::track(ctx), curve, s.depth);
        case Handle::Rate:
            return curveEdits::rateText(s.kind, s.rate);
        }
        return "";
    }
    CursorShape cursor() const override {
        return handle == Handle::Depth ? CursorShape::ResizeV : CursorShape::ResizeH;
    }

  private:
    Handle handle;
    Vec press;
    float spanPx;
    curveEdits::LiveShape start;
};

/// The height grip: how tall every note's curve draws. A view setting, not an edit, so no undo step.
class CurveHeight : public DragGesture {
  public:
    CurveHeight(PianoRollView& view, Vec press, float rest)
        : view(view), pressY(press.y), start(view.curveRows), rest(rest) {}
    void update(Vec pos, Modifiers mods) override {
        float row = float(std::max(1.0, view.pitch.rowHeight()));
        // The grip sits on the range's top: moving it up by dy makes the part above the rest dy taller.
        float above = std::max(0.05f, 1 - rest);
        float rows = start + (pressY - pos.y) / row / above;
        view.curveRows = std::clamp(rows, theme::metrics::kNoteCurveMinRows, theme::metrics::kNoteCurveMaxRows);
    }
    void cancel() override { view.curveRows = start; }
    std::string readout() const override {
        char text[32];
        snprintf(text, sizeof(text), "Curve height %.1f rows", double(view.curveRows));
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    PianoRollView& view;
    float pressY, start, rest;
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
    return curve == expr::Curve::Pitch ? row * kSemitones : std::max(4.f, owner.curveRows * row);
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

const Note* NoteGrid::rangeBoxAt(Vec pos) {
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || *curve == expr::Curve::Pitch)
        return nullptr;
    float span = curveSpanPx(*curve);
    float rest = noteCurveActions::rest(ctx);
    double tick = time().xToTick(pos.x);
    const Note* best = nullptr;
    double bestDy = 0;
    for (const Note& n : owner.committedNotes()) {
        if (double(n.start) > tick)
            break;
        if (double(n.end()) < tick)
            continue;
        double base = owner.pitch.bentPitchToY(n.pitch);
        double top = base - (1 - rest) * span, bottom = base + rest * span;
        if (pos.y < top - theme::metrics::kNoteCurveGripHit || pos.y > bottom)
            continue;
        double dy = std::fabs(base - pos.y);
        if (!best || dy < bestDy) {
            best = &n;
            bestDy = dy;
        }
    }
    return best;
}

NoteGrid::CurveHandles NoteGrid::curveHandles() {
    using namespace theme::metrics;
    CurveHandles h;
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || !owner.editingNoteCurve())
        return h;
    const EditorState& state = ctx.state();
    TimeAxis& t = time();
    auto pills = [&](float x0, std::initializer_list<std::pair<Rect*, float>> list) {
        float total = 0;
        for (const auto& p : list)
            total += p.second + kCurvePillGap;
        float x = std::clamp(x0 + 3, 3.f, std::max(3.f, box.size.x - total - 3));
        for (const auto& p : list) {
            *p.first = Rect(x, 3, p.second, kCurvePillHeight);
            x += p.second + kCurvePillGap;
        }
    };
    if (state.liveShape && state.liveShape->noteCurve) {
        const curveEdits::LiveShape& s = state.liveShape->shape;
        float x0 = float(t.tickToX(double(s.part.from))), x1 = float(t.tickToX(double(s.part.to)));
        h.band = Rect(x0, 0, x1 - x0, box.size.y);
        if (curveEdits::shapeHasRate(s.kind))
            pills(x0, {{&h.depth, kDepthPill}, {&h.rate, kRatePill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
        else
            pills(x0, {{&h.depth, kDepthPill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
        h.fades = curveEdits::shapeHasFades(s.kind) && x1 - x0 >= 16 && box.size.y >= 40;
        float gy = box.size.y - kFadeRise - 2;
        h.fadeIn = Vec(float(t.tickToX(double(s.part.from + s.fadeIn))), gy);
        h.fadeOut = Vec(float(t.tickToX(double(s.part.to - s.fadeOut))), gy);
    } else if (!state.noteCurve.part.empty()) {
        const curveEdits::Part& p = state.noteCurve.part;
        float x0 = float(t.tickToX(double(p.from))), x1 = float(t.tickToX(double(p.to)));
        h.band = Rect(x0, 0, x1 - x0, box.size.y);
        pills(x0, {{&h.scale, kScalePill}, {&h.offset, kOffsetPill}});
    }
    if (hovering && !hasGesture())
        if (const Note* n = rangeBoxAt(hoverPos)) {
            float span = curveSpanPx(*curve);
            float rest = noteCurveActions::rest(ctx);
            float top = float(owner.pitch.bentPitchToY(n->pitch) - (1 - rest) * span);
            float x0 = float(t.tickToX(double(n->start))), x1 = float(t.tickToX(double(n->end())));
            float cx = std::clamp(hoverPos.x, x0 + kNoteCurveGrip / 2,
                                  std::max(x0 + kNoteCurveGrip / 2, x1 - kNoteCurveGrip / 2));
            h.grip = Rect(cx - kNoteCurveGrip / 2, top - 1.5f, kNoteCurveGrip, 3);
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
        if (curve != expr::Curve::Pitch && !hitAt(pos).any() && noteCurveHit(pos).any()) {
            owner.editNoteCurve(curve);
            handled = true;
        }
        return nullptr;
    }
    handled = true;
    float span = curveSpanPx(curve);
    CurveHandles h = curveHandles();
    if (state.liveShape && state.liveShape->noteCurve) {
        using A = AdjustNoteShape::Handle;
        if (h.keep.contains(pos)) {
            AutomationEditor::keepShape(ctx);
            return nullptr;
        }
        if (h.cancel.contains(pos)) {
            state.liveShape.reset();
            return nullptr;
        }
        if (h.depth.contains(pos))
            return std::make_unique<AdjustNoteShape>(owner, curve, pos, A::Depth, span);
        if (h.rate.size.x > 0 && h.rate.contains(pos))
            return std::make_unique<AdjustNoteShape>(owner, curve, pos, A::Rate, span);
        if (h.fades) {
            if (pos.minus(h.fadeIn).norm() <= kFadeGripHit)
                return std::make_unique<AdjustNoteShape>(owner, curve, pos, A::FadeIn, span);
            if (pos.minus(h.fadeOut).norm() <= kFadeGripHit)
                return std::make_unique<AdjustNoteShape>(owner, curve, pos, A::FadeOut, span);
        }
        // A press inside the shape's part does nothing; outside, the shape is kept, and that is all the press does.
        if (!h.band.contains(pos))
            AutomationEditor::keepShape(ctx);
        return nullptr;
    }
    if (state.armedShape) {
        curveEdits::ShapeKind kind = *state.armedShape;
        EditorContext* c = &ctx;
        return std::make_unique<ClickOrDrag>(std::make_unique<PlaceNoteShape>(owner, curve, pos, kind), pos,
                                             [c] { c->state().armedShape.reset(); });
    }
    if (h.scale.size.x > 0 && h.scale.contains(pos))
        return std::make_unique<ScaleNoteCurves>(owner, curve, pos, true, span);
    if (h.offset.size.x > 0 && h.offset.contains(pos))
        return std::make_unique<ScaleNoteCurves>(owner, curve, pos, false, span);
    if (h.grip.size.x > 0 && h.grip.grow(Vec(2, kNoteCurveGripHit)).contains(pos))
        return std::make_unique<CurveHeight>(owner, pos, noteCurveActions::rest(ctx));

    Tool tool = state.tool;
    if (tool == Tool::Erase) {
        IdSet reach = noteCurveActions::reached(ctx);
        PianoRollView* view = &owner;
        auto noteAt = [this, view, curve, reach](double tick, double y) {
            const Note* n = noteForCurve(view->committedNotes(), tick, y, reach, curve);
            return n ? n->id : NoteId();
        };
        return std::make_unique<EraseNoteCurves>(owner, curve, pos, noteAt);
    }
    if (tool == Tool::Draw || tool == Tool::Paint) {
        IdSet reach = noteCurveActions::reached(ctx);
        PianoRollView* view = &owner;
        auto sampleAt = [this, view, curve, reach](double tick, double y) -> CurveSample {
            const Note* n = noteForCurve(view->committedNotes(), tick, y, reach, curve);
            return n ? CurveSample{n->id, unitAt(*n, curve, y)} : CurveSample{};
        };
        return std::make_unique<StrokeNoteCurves>(owner, *this, curve, pos, state.lineTool, sampleAt);
    }
    // Select: a point, an arch handle or the line under the press; else a part, or a click that picks notes.
    NoteHit note = hitAt(pos);
    EditorContext* c = &ctx;
    PianoRollView* view = &owner;
    auto pick = [c, view, note, mods] {
        // A click picks notes, to limit edits to them (Shift adds or takes
        // away); a click on nothing lets go of the part, then of the notes.
        if (note.any()) {
            IdSet next = mods.shift ? view->selectedIds() : IdSet{};
            if (mods.shift && next.count(note.id))
                next.erase(note.id);
            else
                next.insert(note.id);
            view->select(next);
        } else if (!c->state().noteCurve.part.empty()) {
            c->state().noteCurve.part = curveEdits::Part();
        } else {
            view->select(IdSet{});
        }
    };
    BendHit hit = noteCurveHit(pos);
    if (hit.any()) {
        if (curve == expr::Curve::Pitch)
            return pitchCurveGesture(hit, pos, mods);
        // A curve with nothing drawn lies along its note's middle, so a click there must still pick the note:
        // only a drag shapes the line.
        auto orPick = [&](std::unique_ptr<DragGesture> drag) -> std::unique_ptr<DragGesture> {
            return note.any() ? std::make_unique<ClickOrDrag>(std::move(drag), pos, pick) : std::move(drag);
        };
        if (hit.segment || (mods.alt && hit.point < 0)) {
            if (!hit.segment)
                if (const Note* n = owner.clip()->findNote(hit.id)) {
                    const std::vector<ExprPoint>& points = expr::points(*n, curve);
                    hit.point = segmentAt(points, hit.pos);
                    hit.segment = hit.point >= 0;
                }
            if (hit.segment)
                return orPick(noteGestures::arch(owner, pos, hit, curve));
        }
        const Note* n = owner.clip()->findNote(hit.id);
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
            return hit.point < 0 ? orPick(std::move(drag)) : std::move(drag);
        }
    }
    return std::make_unique<ClickOrDrag>(std::make_unique<PickNotePart>(owner, curve, pos), pos, pick);
}

bool NoteGrid::noteCurveClick(Vec pos, int button, Modifiers mods) {
    std::optional<expr::Curve> curve = curveOnNotes();
    if (!curve || !owner.editingNoteCurve() || button != GLFW_MOUSE_BUTTON_RIGHT)
        return false;
    BendHit hit = noteCurveHit(pos);
    if (hit.point < 0 || hit.segment)
        return false;
    removeCurvePoint(hit, *curve);
    return true;
}

CursorShape NoteGrid::noteCurveCursor(Vec pos, Modifiers mods) {
    using namespace theme::metrics;
    std::optional<expr::Curve> curve = curveOnNotes();
    CurveHandles h = curveHandles();
    const EditorState& state = ctx.state();
    if (state.liveShape && state.liveShape->noteCurve) {
        if (h.depth.contains(pos))
            return CursorShape::ResizeV;
        if (h.rate.size.x > 0 && h.rate.contains(pos))
            return CursorShape::ResizeH;
        if (h.keep.contains(pos) || h.cancel.contains(pos))
            return CursorShape::Hand;
        if (h.fades && (pos.minus(h.fadeIn).norm() <= kFadeGripHit || pos.minus(h.fadeOut).norm() <= kFadeGripHit))
            return CursorShape::ResizeH;
        return CursorShape::Arrow;
    }
    if (state.armedShape)
        return CursorShape::Crosshair;
    if ((h.scale.size.x > 0 && h.scale.contains(pos)) || (h.offset.size.x > 0 && h.offset.contains(pos)))
        return CursorShape::ResizeV;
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
        BendHit hit = noteCurveHit(pos);
        if (hit.any())
            return hit.segment ? CursorShape::ResizeV : hit.point >= 0 ? CursorShape::Move : CursorShape::AddPoint;
    }
    return CursorShape::IBeam;
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void NoteGrid::drawNoteCurves(NVGcontext* vg) {
    std::optional<expr::Curve> curveOpt = curveOnNotes();
    // Pitch is drawn by drawBends, at the pitch it plays.
    if (!curveOpt || *curveOpt == expr::Curve::Pitch)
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
    float restUnit = noteCurveActions::rest(ctx);
    const EditorState& state = ctx.state();
    const LiveCurveShape* live = state.liveShape && state.liveShape->noteCurve ? &*state.liveShape : nullptr;
    float span = curveSpanPx(curve);
    double right = t.right();
    // Every note's line goes into one of two paths (playing and muted notes), and every point into one more, so a
    // clip full of curves costs a few strokes a frame, not a few per note (DESIGN §18).
    enum Pass { Lines, MutedLines, Points, Picked };
    for (Pass pass : {Lines, MutedLines, Points, Picked}) {
        if (!editing && pass >= Points)
            break;
        nvgBeginPath(vg);
        bool any = false;
        for (const Note& n : owner.notes()) {
            if (double(n.start) > right)
                break;
            if (double(n.end()) < t.left() || (pass == Lines && n.muted) || (pass == MutedLines && !n.muted))
                continue;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            bool shaped = live && noteCurves::reaches(live->notes, n.id) && n.end() > live->shape.part.from &&
                          n.start < live->shape.part.to;
            if (points.empty() && !shaped)
                continue;
            float x0 = float(t.tickToX(double(n.start))), x1 = float(t.tickToX(double(n.end())));
            float width = x1 - x0;
            if (pass >= Points) {
                if (width < theme::metrics::kNoteCurvePointMinWidth || shaped)
                    continue;
                for (const ExprPoint& p : points) {
                    bool picked = owner.pointPicked(n.id, curve, p);
                    if (picked != (pass == Picked))
                        continue;
                    nvgCircle(vg, x0 + p.pos * width, float(yOf(n, p.value)), picked ? 4 : 2.75f);
                    any = true;
                }
                continue;
            }
            float base = float(owner.pitch.bentPitchToY(n.pitch));
            auto yAt = [&](float x) {
                float pos = width > 0 ? (x - x0) / width : 0;
                float value = expressionAt(points, pos, restValue);
                if (!shaped)
                    return float(yOf(n, value));
                double tick = double(n.start) + double(pos) * double(n.length);
                float unit = std::clamp(
                    noteCurves::toUnit(curve, value) + curveEdits::shapeAt(live->shape, tick, restUnit), 0.f, 1.f);
                return base - (unit - restUnit) * span;
            };
            // Like a bend, the line is left out where the curve rests: the note body already says so.
            float px = 0, py = base;
            bool open = false;
            draw::sampleSpan(x0, x1, 0, box.size.x, 2, [&](float x, bool first) {
                float y = yAt(x);
                if (!first && (std::fabs(py - base) > 0.25f || std::fabs(y - base) > 0.25f)) {
                    if (!open)
                        nvgMoveTo(vg, px, py);
                    nvgLineTo(vg, x, y);
                    open = true;
                    any = true;
                } else {
                    open = false;
                }
                px = x;
                py = y;
            });
        }
        if (!any)
            continue;
        if (pass <= MutedLines) {
            nvgStrokeColor(vg, pass == MutedLines ? nvgTransRGBAf(line, 0.4f) : line);
            nvgStrokeWidth(vg, editing ? 1.5f : 1.f);
            nvgStroke(vg);
        } else {
            nvgFillColor(vg, pass == Picked ? c.select : line);
            nvgFill(vg);
            nvgStrokeColor(vg, c.bg0);
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
        }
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
    bool live = state.liveShape && state.liveShape->noteCurve;
    // The hovered note's range box: where the curve's bottom and top are, and the grip that sets the height.
    if (h.grip.size.x > 0)
        if (const Note* n = rangeBoxAt(hoverPos)) {
            float span = curveSpanPx(*curve);
            float rest = noteCurveActions::rest(ctx);
            float base = float(owner.pitch.bentPitchToY(n->pitch));
            float x0 = float(time().tickToX(double(n->start))), x1 = float(time().tickToX(double(n->end())));
            Rect r(x0, base - (1 - rest) * span, x1 - x0, span);
            nvgBeginPath(vg);
            nvgRect(vg, r.pos.x + 0.5f, r.pos.y + 0.5f, r.size.x - 1, r.size.y - 1);
            nvgStrokeColor(vg, nvgTransRGBAf(c.text1, 0.35f));
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
            draw::roundedRect(vg, h.grip, 1.5f, c.text1);
        }
    if (h.band.size.x > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, h.band.pos.x, h.band.pos.y, h.band.size.x, h.band.size.y);
        nvgFillColor(vg, nvgTransRGBAf(live ? c.queue : c.select, 0.08f));
        nvgFill(vg);
        for (float x : {h.band.pos.x, h.band.getRight()}) {
            nvgBeginPath(vg);
            nvgRect(vg, x - 0.5f, 0, 1, box.size.y);
            nvgFillColor(vg, nvgTransRGBAf(live ? c.queue : c.select, 0.6f));
            nvgFill(vg);
        }
    }
    draw::TextStyle ink{theme::fonts::uiStrong(), kTextRuler, c.ink, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    draw::TextStyle plain = ink;
    plain.color = c.text0;
    auto pill = [&](Rect rect, NVGcolor fill, const draw::TextStyle& style, const std::string& label) {
        if (rect.size.x <= 0)
            return;
        draw::roundedRect(vg, rect, rect.size.y / 2, fill);
        if (!label.empty())
            draw::text(vg, style, rect.getCenter().x, rect.getCenter().y, label);
    };
    if (live) {
        const curveEdits::LiveShape& s = state.liveShape->shape;
        if (h.fades) {
            float low = box.size.y - 2;
            nvgBeginPath(vg);
            nvgMoveTo(vg, h.band.pos.x, low);
            nvgLineTo(vg, h.fadeIn.x, h.fadeIn.y);
            nvgLineTo(vg, h.fadeOut.x, h.fadeOut.y);
            nvgLineTo(vg, h.band.getRight(), low);
            nvgStrokeColor(vg, nvgTransRGBAf(c.queue, 0.8f));
            nvgStrokeWidth(vg, 1.25f);
            nvgStroke(vg);
            for (Vec g : {h.fadeIn, h.fadeOut}) {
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
        pill(h.depth, c.queue, ink, "Depth " + noteCurveActions::unitText(owner.track(), *curve, s.depth));
        pill(h.rate, c.queue, ink, curveEdits::rateText(s.kind, s.rate));
        pill(h.keep, c.accent, ink, "Keep");
        pill(h.cancel, c.line1, plain, "");
        Vec m = h.cancel.getCenter();
        nvgBeginPath(vg);
        nvgMoveTo(vg, m.x - 3, m.y - 3);
        nvgLineTo(vg, m.x + 3, m.y + 3);
        nvgMoveTo(vg, m.x + 3, m.y - 3);
        nvgLineTo(vg, m.x - 3, m.y + 3);
        nvgStrokeColor(vg, c.text0);
        nvgStrokeWidth(vg, 1.25f);
        nvgStroke(vg);
    } else {
        pill(h.scale, c.line1, plain, "Scale");
        pill(h.offset, c.line1, plain, "Offset");
    }
}

} // namespace tessera
