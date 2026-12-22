#include "CurveCanvas.hpp"

#include "../../model/DeviceCommands.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Snap.hpp"
#include "../views/AutomationEditor.hpp"
#include "../widgets/Draw.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace tessera {

using autoEdits::Points;
using autoEdits::Selection;
using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kFineFactor = 0.1f;
constexpr float kDrawTolerancePx = 1.5f;
constexpr float kPointHit = 6;

/// A tick on the canvas's grid (Alt: free), inside its bounds.
Tick snapped(CurveCanvas& c, double tick, bool free) {
    double step = c.snap();
    Tick t = free || step <= 0 ? Tick(std::llround(tick)) : snapPosition(tick, step);
    curveEdits::Part b = c.bounds();
    return std::clamp(t, b.from, b.to);
}

/// "1.5 beats": a length for a readout.
std::string beatsText(Tick ticks) {
    char text[32];
    double beats = double(ticks) / double(kPpq);
    snprintf(text, sizeof(text), "%g %s", std::round(beats * 100) / 100,
             std::fabs(beats - 1) < 1e-9 ? "beat" : "beats");
    return text;
}

/// Shared by the gestures below: the canvas and its points when the press began.
class CanvasGesture : public DragGesture {
  public:
    explicit CanvasGesture(CurveCanvas& c) : canvas(c), before(c.points()) {}
    void cancel() override { canvas.preview(std::nullopt); }

  protected:
    CurveCanvas& canvas;
    Points before;
};

/// Draw: a freehand stroke that becomes a few clean points (Shift, Alt or the Line tool: a straight line).
class Stroke : public CanvasGesture {
  public:
    Stroke(CurveCanvas& c, Vec press)
        : CanvasGesture(c), pressTick(c.tickAt(press.x)), pressValue(c.valueAt(press.y, false)) {
        add(press);
    }
    void update(Vec pos, Modifiers mods) override {
        line = mods.shift || mods.alt || canvas.ctx.state().lineTool;
        if (line) {
            Tick a = snapped(canvas, pressTick, false), b = snapped(canvas, canvas.tickAt(pos.x), false);
            float va = pressValue, vb = canvas.valueAt(pos.y, false);
            AutoPoint p0, p1;
            p0.t = std::min(a, b);
            p1.t = std::max(a, b);
            p0.value = a <= b ? va : vb;
            p1.value = a <= b ? vb : va;
            if (canvas.stepped())
                p0.curve = p1.curve = CurveType::Hold;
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
            float span = std::fabs(canvas.yOf(0) - canvas.yOf(1));
            drawn = autoEdits::simplify(drawn, kDrawTolerancePx / std::max(1.f, span));
            if (canvas.stepped())
                for (AutoPoint& p : drawn)
                    p.curve = CurveType::Hold;
            result = autoEdits::replaceRange(before, samples.begin()->first, samples.rbegin()->first, drawn);
        }
        last = pos;
        canvas.preview(result);
    }
    void commit() override {
        canvas.preview(std::nullopt);
        if (!(result == before))
            canvas.commit(result, (line ? "Draw " + canvas.noun() + " line" : "Draw " + canvas.noun()));
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    void add(Vec p) {
        curveEdits::Part b = canvas.bounds();
        Tick t = std::clamp<Tick>(Tick(std::llround(canvas.tickAt(p.x))), b.from, b.to);
        samples[t] = canvas.valueAt(p.y, true);
        last = p;
    }
    double pressTick;
    float pressValue;
    std::map<Tick, float> samples;
    Vec last;
    bool line = false;
    Points result;
};

/// Erase: points the pointer passes over go.
class Erase : public CanvasGesture {
  public:
    Erase(CurveCanvas& c, Vec press) : CanvasGesture(c) { update(press, Modifiers()); }
    void update(Vec pos, Modifiers mods) override {
        for (size_t i = 0; i < before.size(); i++) {
            Vec p(canvas.xOf(double(before[i].t)), canvas.yOf(before[i].value));
            if (std::fabs(p.x - pos.x) <= kPointHit && std::fabs(p.y - pos.y) <= kPointHit * 2)
                gone.insert(i);
        }
        canvas.preview(autoEdits::deletePoints(before, gone));
    }
    void commit() override {
        canvas.preview(std::nullopt);
        if (!gone.empty())
            canvas.commit(autoEdits::deletePoints(before, gone), "Erase " + canvas.noun() + " points");
    }
    CursorShape cursor() const override { return CursorShape::NotAllowed; }

  private:
    Selection gone;
};

/// Select's drag across the curve: picks a part, on the grid (Alt: free), and the points in it.
class PickPart : public DragGesture {
  public:
    PickPart(CurveCanvas& c, Vec press) : canvas(c), pressTick(c.tickAt(press.x)), was(c.part()) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(canvas, pressTick, mods.alt), b = snapped(canvas, canvas.tickAt(pos.x), mods.alt);
        canvas.part() = curveEdits::Part{std::min(a, b), std::max(a, b)};
        canvas.setPickedPoints(curveEdits::pointsIn(canvas.points(), canvas.part()));
    }
    void cancel() override { canvas.part() = was; }
    std::string readout() const override {
        const curveEdits::Part& p = canvas.part();
        return p.empty() ? std::string() : beatsText(p.to - p.from);
    }
    CursorShape cursor() const override { return CursorShape::IBeam; }

  private:
    CurveCanvas& canvas;
    double pressTick;
    curveEdits::Part was;
};

/// An armed shape: drag across to pick the part it goes on, then its handles show.
class PlaceShape : public DragGesture {
  public:
    PlaceShape(CurveCanvas& c, Vec press, curveEdits::ShapeKind kind)
        : canvas(c), kind(kind), pressTick(c.tickAt(press.x)), was(c.part()) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(canvas, pressTick, mods.alt), b = snapped(canvas, canvas.tickAt(pos.x), mods.alt);
        canvas.part() = curveEdits::Part{std::min(a, b), std::max(a, b)};
    }
    void commit() override {
        canvas.ctx.state().armedShape.reset();
        curveEdits::Part part = canvas.part();
        if (part.empty())
            return;
        uint32_t seed = uint32_t(part.from * 31 + part.to) | 1;
        curveEdits::LiveShape shape = curveEdits::placeShape(kind, part, seed);
        shape.depth = canvas.startDepth();
        canvas.ctx.state().liveShape = canvas.tag(shape);
    }
    void cancel() override { canvas.part() = was; }
    std::string readout() const override {
        const curveEdits::Part& p = canvas.part();
        return std::string(curveEdits::shapeName(kind)) + " on " + beatsText(p.to - p.from);
    }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    CurveCanvas& canvas;
    curveEdits::ShapeKind kind;
    double pressTick;
    curveEdits::Part was;
};

/// Drags a live shape's handle: a fade grip (sideways), Depth (up and down, Shift fine) or the speed (sideways). The
/// shape stays out of the song, so a drag is no undo step; Keep makes the one step.
class AdjustShape : public DragGesture {
  public:
    enum class Handle { FadeIn, FadeOut, Depth, Rate };
    AdjustShape(CurveCanvas& c, Vec press, Handle handle)
        : canvas(c), handle(handle), press(press), start(c.ctx.state().liveShape->shape) {}
    void update(Vec pos, Modifiers mods) override {
        std::optional<LiveCurveShape>& live = canvas.ctx.state().liveShape;
        if (!live)
            return;
        curveEdits::LiveShape& s = live->shape;
        s = start;
        Tick length = s.part.to - s.part.from;
        switch (handle) {
        case Handle::FadeIn:
            s.fadeIn =
                std::clamp<Tick>(snapped(canvas, canvas.tickAt(pos.x), mods.alt) - s.part.from, 0, length - s.fadeOut);
            break;
        case Handle::FadeOut:
            s.fadeOut =
                std::clamp<Tick>(s.part.to - snapped(canvas, canvas.tickAt(pos.x), mods.alt), 0, length - s.fadeIn);
            break;
        case Handle::Depth: {
            float span = std::max(1.f, std::fabs(canvas.yOf(0) - canvas.yOf(1)));
            s.depth = std::clamp(start.depth + (press.y - pos.y) / span * (mods.shift ? kFineFactor : 1.f), -1.f, 1.f);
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
        if (canvas.ctx.state().liveShape)
            canvas.ctx.state().liveShape->shape = start;
    }
    std::string readout() const override {
        const std::optional<LiveCurveShape>& live = canvas.ctx.state().liveShape;
        if (!live)
            return "";
        const curveEdits::LiveShape& s = live->shape;
        switch (handle) {
        case Handle::FadeIn:
            return "Fade in " + beatsText(s.fadeIn);
        case Handle::FadeOut:
            return "Fade out " + beatsText(s.fadeOut);
        case Handle::Depth:
            return "Depth " + canvas.deltaText(s.depth);
        case Handle::Rate:
            return curveEdits::rateText(s.kind, s.rate);
        }
        return "";
    }
    CursorShape cursor() const override {
        return handle == Handle::Depth ? CursorShape::ResizeV : CursorShape::ResizeH;
    }

  private:
    CurveCanvas& canvas;
    Handle handle;
    Vec press;
    curveEdits::LiveShape start;
};

/// Drags the part's Scale handle (up: taller, away from the rest) or its Offset handle (up and down).
class ScalePart : public CanvasGesture {
  public:
    ScalePart(CurveCanvas& c, Vec press, bool scaling)
        : CanvasGesture(c), scaling(scaling), pressY(press.y), part(c.part()), rest(c.rest()) {}
    void update(Vec pos, Modifiers mods) override {
        float dy = (pressY - pos.y) * (mods.shift ? kFineFactor : 1.f);
        if (scaling) {
            factor = std::max(0.f, 1 + dy / 80);
            result = curveEdits::scale(before, part, rest, factor);
        } else {
            amount = dy / std::max(1.f, std::fabs(canvas.yOf(0) - canvas.yOf(1)));
            result = curveEdits::offset(before, part, rest, amount);
        }
        canvas.preview(result);
    }
    void commit() override {
        canvas.preview(std::nullopt);
        if (!(result == before) && !result.empty())
            canvas.commit(result, (scaling ? "Scale " : "Offset ") + canvas.noun() + " part");
    }
    std::string readout() const override {
        char text[64];
        if (scaling) {
            snprintf(text, sizeof(text), "Scale %.0f%% toward ", double(factor) * 100);
            return text + canvas.restText();
        }
        return "Offset " + canvas.deltaText(amount);
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    bool scaling;
    float pressY;
    curveEdits::Part part;
    float rest, factor = 1, amount = 0;
    Points result;
};

} // namespace

// ---- The toolbox ----------------------------------------------------------------------------------------------

const LiveCurveShape* CurveCanvas::live() {
    const std::optional<LiveCurveShape>& l = ctx.state().liveShape;
    return l && owns(*l) ? &*l : nullptr;
}

void CurveCanvas::change(curveEdits::Change change) {
    AutomationEditor::keepShape(ctx);
    using Ch = curveEdits::Change;
    Points now = points();
    Selection picked = pickedPoints();
    std::string name = std::string(curveEdits::changeName(change)) + " " + noun();
    // Picked points with no part: the point kinds and Clear act on just those.
    if (part().empty() && !picked.empty() &&
        (change == Ch::Hold || change == Ch::Straight || change == Ch::Curved || change == Ch::Clear)) {
        Points after = change == Ch::Clear ? autoEdits::deletePoints(now, picked)
                                           : autoEdits::setCurve(now, picked,
                                                                 change == Ch::Hold       ? CurveType::Hold
                                                                 : change == Ch::Straight ? CurveType::Linear
                                                                                          : CurveType::SCurve);
        if (change != Ch::Clear)
            for (size_t i : picked)
                if (i < after.size())
                    after[i].tension = 0;
        if (after == now)
            return;
        commit(after, name);
        setPickedPoints(change == Ch::Clear ? Selection{} : picked);
        return;
    }
    curveEdits::Part p = part().empty() ? curveEdits::wholeCurve(now) : part();
    if (p.empty())
        return;
    double grid = snap();
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    Points after = curveEdits::apply(now, p, change, rest(), step);
    if (after == now)
        return;
    commit(after, name);
    setPickedPoints(part().empty() ? Selection{} : curveEdits::pointsIn(after, part()));
}

void CurveCanvas::copyShape() {
    AutomationEditor::keepShape(ctx);
    Points now = points();
    curveEdits::Part p = part().empty() ? curveEdits::wholeCurve(now) : part();
    curveEdits::CurveShape shape = curveEdits::copyShape(now, p, rest());
    if (shape.empty())
        return;
    ctx.state().copiedShape = shape;
    ctx.toast("Shape copied: pick a part of any curve and paste it there");
}

void CurveCanvas::pasteShape() {
    AutomationEditor::keepShape(ctx);
    const curveEdits::CurveShape& shape = ctx.state().copiedShape;
    if (shape.empty())
        return;
    if (part().empty()) {
        ctx.toast("Pick a part first: drag across the curve with Select");
        return;
    }
    Points now = points();
    Points after = curveEdits::pasteShape(now, part(), rest(), shape);
    if (!(after == now))
        commit(after, "Paste shape");
}

void CurveCanvas::placeShape(curveEdits::ShapeKind kind) {
    std::optional<LiveCurveShape>& l = ctx.state().liveShape;
    if (l && owns(*l)) {
        l->shape = curveEdits::changeShape(l->shape, kind);
        return;
    }
    AutomationEditor::keepShape(ctx);
    if (!part().empty()) {
        uint32_t seed = uint32_t(part().from * 31 + part().to) | 1;
        curveEdits::LiveShape shape = curveEdits::placeShape(kind, part(), seed);
        shape.depth = startDepth();
        ctx.state().liveShape = tag(shape);
        ctx.state().armedShape.reset();
        return;
    }
    ctx.state().armedShape = kind;
    ctx.toast(std::string("Drag across the curve to place the ") + curveEdits::shapeName(kind) + " shape");
}

bool CurveCanvas::hasCurve() { return !part().empty() || points().size() >= 2; }

// ---- Mouse --------------------------------------------------------------------------------------------------

CurveCanvas::Handles CurveCanvas::handles() {
    using namespace theme::metrics;
    Handles h;
    Rect r = area();
    auto pills = [&](float x0, std::initializer_list<std::pair<Rect*, float>> list) {
        float total = 0;
        for (const auto& p : list)
            total += p.second + kCurvePillGap;
        float x = std::clamp(x0 + 3, r.pos.x + 3, std::max(r.pos.x + 3, r.getRight() - total - 3));
        for (const auto& p : list) {
            *p.first = Rect(x, r.pos.y + 2, p.second, kCurvePillHeight);
            x += p.second + kCurvePillGap;
        }
    };
    if (const LiveCurveShape* l = live()) {
        const curveEdits::LiveShape& s = l->shape;
        float x0 = xOf(double(s.part.from)), x1 = xOf(double(s.part.to));
        h.live = true;
        h.band = Rect(x0, r.pos.y, x1 - x0, r.size.y);
        if (curveEdits::shapeHasRate(s.kind))
            pills(x0, {{&h.depth, kDepthPill}, {&h.rate, kRatePill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
        else
            pills(x0, {{&h.depth, kDepthPill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
        h.fades = curveEdits::shapeHasFades(s.kind) && x1 - x0 >= 16 && r.size.y >= 30;
        float gy = r.getBottom() - kFadeRise - 2;
        h.fadeIn = Vec(xOf(double(s.part.from + s.fadeIn)), gy);
        h.fadeOut = Vec(xOf(double(s.part.to - s.fadeOut)), gy);
    } else if (!part().empty()) {
        float x0 = xOf(double(part().from)), x1 = xOf(double(part().to));
        h.band = Rect(x0, r.pos.y, x1 - x0, r.size.y);
        if (r.size.y >= 16)
            pills(x0, {{&h.scale, kScalePill}, {&h.offset, kOffsetPill}});
    }
    return h;
}

std::unique_ptr<DragGesture> CurveCanvas::handleGesture(Vec pos, Modifiers mods, bool& handled) {
    handled = false;
    if (live()) {
        handled = true;
        Handles sh = handles();
        using H = AdjustShape::Handle;
        if (sh.keep.contains(pos))
            AutomationEditor::keepShape(ctx);
        else if (sh.cancel.contains(pos))
            ctx.state().liveShape.reset();
        else if (sh.depth.contains(pos))
            return std::make_unique<AdjustShape>(*this, pos, H::Depth);
        else if (sh.rate.contains(pos))
            return std::make_unique<AdjustShape>(*this, pos, H::Rate);
        else if (sh.fades && pos.minus(sh.fadeIn).norm() <= theme::metrics::kFadeGripHit)
            return std::make_unique<AdjustShape>(*this, pos, H::FadeIn);
        else if (sh.fades && pos.minus(sh.fadeOut).norm() <= theme::metrics::kFadeGripHit)
            return std::make_unique<AdjustShape>(*this, pos, H::FadeOut);
        else if (!sh.band.contains(pos))
            AutomationEditor::keepShape(ctx); // a press outside the shape keeps it, and only that
        return nullptr;
    }
    if (ctx.state().liveShape)
        AutomationEditor::keepShape(ctx);
    if (std::optional<curveEdits::ShapeKind> kind = ctx.state().armedShape) {
        handled = true;
        EditorContext* c = &ctx;
        return std::make_unique<ClickOrDrag>(std::make_unique<PlaceShape>(*this, pos, *kind), pos,
                                             [c] { c->state().armedShape.reset(); });
    }
    Handles h = handles();
    if (h.scale.contains(pos) || h.offset.contains(pos)) {
        handled = true;
        return std::make_unique<ScalePart>(*this, pos, h.scale.contains(pos));
    }
    return nullptr;
}

std::unique_ptr<DragGesture> CurveCanvas::toolGesture(Vec pos, Modifiers mods, std::function<void()> onClick) {
    switch (ctx.state().tool) {
    case Tool::Draw:
    case Tool::Paint:
        return std::make_unique<Stroke>(*this, pos);
    case Tool::Erase:
        return std::make_unique<Erase>(*this, pos);
    default:
        break;
    }
    // Select: a drag picks a part; a click lets go of the part when one is picked, else does the host's click.
    CurveCanvas* self = this;
    auto click = [self, onClick] {
        if (!self->part().empty()) {
            self->part() = curveEdits::Part();
            self->setPickedPoints({});
            return;
        }
        if (onClick)
            onClick();
    };
    return std::make_unique<ClickOrDrag>(std::make_unique<PickPart>(*this, pos), pos, click);
}

// ---- Drawing --------------------------------------------------------------------------------------------------

Points CurveCanvas::withLive() {
    const LiveCurveShape* l = live();
    if (!l)
        return {};
    Points now = points();
    if (!(l->shape == cachedShape && now == cachedFrom) || cachedLive.empty()) {
        cachedShape = l->shape;
        cachedFrom = now;
        cachedLive = curveEdits::bakeShape(now, l->shape, rest());
    }
    return cachedLive;
}

void CurveCanvas::drawHandles(NVGcontext* vg) {
    using namespace theme::metrics;
    const theme::Palette& c = theme::colors();
    Handles h = handles();
    Rect r = area();
    if (h.band.size.x > 0) {
        nvgBeginPath(vg);
        nvgRect(vg, h.band.pos.x, r.pos.y, h.band.size.x, r.size.y);
        nvgFillColor(vg, nvgTransRGBAf(h.live ? c.queue : c.select, 0.1f));
        nvgFill(vg);
        for (float x : {h.band.pos.x, h.band.getRight()}) {
            nvgBeginPath(vg);
            nvgRect(vg, x - 0.5f, r.pos.y, 1, r.size.y);
            nvgFillColor(vg, nvgTransRGBAf(h.live ? c.queue : c.select, 0.6f));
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
    if (const LiveCurveShape* l = live()) {
        const curveEdits::LiveShape& s = l->shape;
        if (h.fades) {
            float low = r.getBottom() - 2;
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
        pill(h.depth, c.queue, ink, "Depth " + deltaText(s.depth));
        pill(h.rate, c.queue, ink, curveEdits::rateText(s.kind, s.rate));
        pill(h.keep, c.accent, ink, "Keep");
        pill(h.cancel, c.line1, plain, "");
        // ✕ drawn as two strokes: the UI font may not have the sign.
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

// ---- The Curve modulator's live shape ---------------------------------------------------------------------------

void keepModulatorShape(EditorContext& ctx) {
    std::optional<LiveCurveShape> live = ctx.state().liveShape;
    if (!live || !live->modulator.valid())
        return;
    ctx.state().liveShape.reset();
    TesseraModule* m = ctx.module();
    const Modulator* mod = m ? findModulator(m->song(), live->modulator) : nullptr;
    if (!mod || live->shape.depth == 0)
        return;
    CurveDrawing d{mod->length, mod->points, mod->segmentStart, mod->segmentEnd};
    // A Curve rests in its middle: 0.5 leaves the setting as its knob is.
    Points after = curveEdits::bakeShape(d.points, live->shape, 0.5f);
    if (after == d.points)
        return;
    d.points = after;
    m->perform(setCurve(m->song(), mod->id, d, std::string(curveEdits::shapeName(live->shape.kind)) + " curve"));
}

} // namespace tessera
