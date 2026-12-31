#include "CurveCanvas.hpp"

#include "../../model/DeviceCommands.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/ShapeMemory.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/PointReach.hpp"
#include "../interaction/Snap.hpp"
#include "../views/AutomationEditor.hpp"
#include "../widgets/Draw.hpp"
#include "DeviceActions.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace tessera {

using autoEdits::Points;
using autoEdits::Selection;
using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kDrawTolerancePx = 1.5f;
constexpr float kPointHit = 6;
constexpr float kLineClick = 5; // px from the curve's line where a click adds a point even with a part picked

/// A tick on the canvas's grid (Alt: free), inside its bounds.
Tick snapped(CurveCanvas& c, double tick, bool free) {
    double step = c.snap();
    Tick t = free || step <= 0 ? Tick(std::llround(tick)) : snapPosition(tick, step);
    curveEdits::Part b = c.bounds();
    return std::clamp(t, b.from, b.to);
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
        if (samples.size() == 1)
            markPointAdded();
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
    PickPart(CurveCanvas& c, Vec press)
        : canvas(c), pressTick(c.tickAt(press.x)), was(c.part()), wasPicked(c.pickedPoints()) {}
    void update(Vec pos, Modifiers mods) override {
        Tick a = snapped(canvas, pressTick, mods.alt), b = snapped(canvas, canvas.tickAt(pos.x), mods.alt);
        canvas.part() = curveEdits::Part{std::min(a, b), std::max(a, b)};
        canvas.setPickedPoints(curveEdits::pointsIn(canvas.points(), canvas.part()));
    }
    void cancel() override {
        canvas.part() = was;
        canvas.setPickedPoints(wasPicked);
    }
    std::string readout() const override {
        const curveEdits::Part& p = canvas.part();
        return p.empty() ? std::string() : beatsText(p.to - p.from);
    }
    CursorShape cursor() const override { return CursorShape::IBeam; }

  private:
    CurveCanvas& canvas;
    double pressTick;
    curveEdits::Part was;
    Selection wasPicked;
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
        curveEdits::LiveShape shape = curveEdits::placeShape(kind, part, deviceActions::freshRoll());
        shape.depth = canvas.startDepth();
        canvas.startShape(shape);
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

} // namespace

// ---- The toolbox ----------------------------------------------------------------------------------------------

const LiveCurveShape* CurveCanvas::live() {
    const std::optional<LiveCurveShape>& l = ctx.state().liveShape;
    return l && owns(*l) ? &*l : nullptr;
}

void CurveCanvas::change(curveEdits::Change change) {
    AutomationEditor::keepShape(ctx);
    Points now = points();
    double grid = snap();
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    Selection picked;
    Points after = curveEdits::applyTo(now, {part(), pickedPoints()}, change, rest(), step, detail(), &picked);
    if (after == now)
        return;
    commit(after, std::string(curveEdits::changeName(change)) + " " + noun());
    setPickedPoints(part().empty() ? picked : curveEdits::pointsIn(after, part()));
}

curveEdits::Part CurveCanvas::pickedStretch() {
    Selection s = pickedPoints();
    return part().empty() && s.size() > 1 ? curveEdits::stretchOf(points(), s) : part();
}

std::optional<CurveType> CurveCanvas::kind() { return curveEdits::kindOf(points(), {part(), pickedPoints()}); }

CurvePicked CurveCanvas::picked() { return {!part().empty(), int(pickedPoints().size())}; }

bool CurveCanvas::crowded(size_t i) {
    if (part().empty() && pickedPoints().count(i) > 0)
        return false;
    Points now = points();
    return crowding(i, now.size(), [&](size_t k) { return xOf(double(now[k].t)); }) < theme::metrics::kCurveCrowdGrab;
}

std::unique_ptr<DragGesture> CurveCanvas::pointPress(size_t point, Vec pos, Modifiers mods,
                                                     const std::function<std::unique_ptr<DragGesture>()>& drag) {
    if (ctx.state().tool == Tool::Draw && crowded(point))
        return toolGesture(pos, mods, nullptr);
    Selection s = pickedPoints();
    bool had = s.count(point) > 0 && (mods.shift || part().empty());
    if (!had && !mods.shift)
        s.clear();
    s.insert(point);
    // Made before the press picks the point, so that it still knows the box it may start in.
    std::unique_ptr<DragGesture> sideways = ctx.state().tool == Tool::Pointer && !mods.shift && crowded(point)
                                                ? across(pos, handles().at(pos) == ShapeHandles::Grip::Body)
                                                : nullptr;
    part() = curveEdits::Part();
    setPickedPoints(s);
    CurveCanvas* self = this;
    bool shift = mods.shift;
    auto onClick = [self, s, point, had, shift] {
        Selection next = shift ? s : Selection{point};
        if (shift && had)
            next.erase(point);
        self->part() = curveEdits::Part();
        self->setPickedPoints(next);
    };
    if (sideways)
        return std::make_unique<DragEitherWay>(std::move(sideways), drag(), pos, onClick);
    return std::make_unique<ClickOrDrag>(drag(), pos, onClick);
}

std::unique_ptr<DragGesture> CurveCanvas::movePicked(Vec pos) {
    return dragBox(boxHost(), pos, ShapeHandles::Grip::Body);
}

void CurveCanvas::copyShape() {
    AutomationEditor::keepShape(ctx);
    Points now = points();
    Selection s = pickedPoints();
    curveEdits::Part p = !part().empty() ? part()
                         : !s.empty()    ? curveEdits::stretchOf(now, s)
                                         : curveEdits::wholeCurve(now);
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
    curveEdits::Part on = pickedStretch();
    if (on.empty()) {
        ctx.toast("Pick a part first: drag across the curve with Select");
        return;
    }
    Points now = points();
    Points after = curveEdits::pasteShape(now, on, rest(), shape);
    if (after == now)
        return;
    commit(after, "Paste shape");
    part() = on;
    setPickedPoints(curveEdits::pointsIn(after, on));
}

bool CurveCanvas::takesPoint(Vec pos) {
    using Grip = ShapeHandles::Grip;
    ShapeHandles h = handles();
    Tool tool = ctx.state().tool;
    return !h.live && !ctx.state().armedShape && h.chipAt(pos) == Grip::None && h.frameAt(pos) == Grip::None &&
           tool != Tool::Erase && tool != Tool::Paint;
}

void CurveCanvas::startShape(const curveEdits::LiveShape& shape) {
    LiveCurveShape started = tag(shape);
    shapeMemory().apply(started);
    ctx.state().liveShape = started;
}

void CurveCanvas::placeShape(curveEdits::ShapeKind kind) {
    std::optional<LiveCurveShape>& l = ctx.state().liveShape;
    if (l && owns(*l) && curveEdits::swapsShape(l->shape.kind, kind)) {
        l->shape = curveEdits::changeShape(l->shape, kind);
        shapeMemory().applyOwn(*l);
        return;
    }
    AutomationEditor::keepShape(ctx);
    if (curveEdits::Part on = pickedStretch(); !on.empty()) {
        curveEdits::LiveShape shape = curveEdits::placeShape(kind, on, deviceActions::freshRoll());
        shape.depth = startDepth();
        startShape(shape);
        ctx.state().armedShape.reset();
        return;
    }
    ctx.state().armedShape = kind;
    ctx.toast(std::string("Drag across the curve to place the ") + curveEdits::shapeName(kind) + " shape");
}

bool CurveCanvas::hasCurve() { return !part().empty() || !pickedPoints().empty() || points().size() >= 2; }

// ---- Mouse --------------------------------------------------------------------------------------------------

curveEdits::Part CurveCanvas::boxedPart(const Points& now) {
    if (!part().empty())
        return part();
    // Picked points with no part get the same box around just them.
    Selection s = pickedPoints();
    if (s.size() < 2 || *s.rbegin() >= now.size() || ctx.state().tool != Tool::Pointer)
        return {};
    return {now[*s.begin()].t, now[*s.rbegin()].t};
}

ShapeHandles CurveCanvas::handles() {
    const LiveCurveShape* l = live();
    HandleTarget target;
    Points now;
    if (l || !part().empty() || pickedPoints().size() > 1)
        now = points();
    curveEdits::Part p = l ? l->shape.part : boxedPart(now);
    if (p.empty())
        return layoutHandles(area(), nullptr, target);
    target.rest = rest();
    curveEdits::Extent e =
        l || !part().empty() ? curveEdits::extentOf(now, p, target.rest) : curveEdits::extentOf(now, pickedPoints());
    if (l) {
        target.bothWays = curveEdits::swingsBothWays(e, l->shape);
        e = curveEdits::withSwing(e, l->shape, target.rest);
        target.live = &l->shape;
    }
    target.part = &p;
    target.top = yOf(e.hi);
    target.bottom = yOf(e.lo);
    target.box = ctx.state().tool == Tool::Pointer;
    return layoutHandles(area(), [this](double t) { return xOf(t); }, target);
}

BoxDragHost CurveCanvas::boxHost() {
    BoxDragHost host;
    host.base = dragHost();
    Points before = points();
    host.base.part = boxedPart(before);
    CurveCanvas* self = this;
    curveEdits::Part was = part();
    Selection selected = pickedPoints();
    bool whole = !was.empty(); // a picked part, not picked points
    if (whole)
        selected = curveEdits::pointsIn(before, was);
    float at = rest();
    host.rest = at;
    host.restText = restText();
    // With points in it the box changes only those; a bare piece of line is changed as a whole.
    host.extent = selected.empty() ? curveEdits::extentOf(before, was, at) : curveEdits::extentOf(before, selected);
    host.limit = [=](const curveEdits::Reshape& r) { return curveEdits::betweenNeighbours(before, selected, r); };
    auto apply = [=](const curveEdits::Reshape& r) {
        Points after = whole ? curveEdits::reshape(before, r, at) : curveEdits::reshapePoints(before, selected, r);
        if (whole)
            self->part() = r.to;
        return std::make_pair(after, selected.empty() ? curveEdits::pointsIn(after, r.to) : selected);
    };
    host.show = [=](const curveEdits::Reshape& r) {
        auto [after, moved] = apply(r);
        self->preview(after);
        self->setPickedPoints(moved);
    };
    host.keep = [=](const curveEdits::Reshape& r, const std::string& verb) {
        auto [after, moved] = apply(r);
        self->preview(std::nullopt);
        if (!(after == before))
            self->commit(after, verb + " " + self->noun() + (whole ? " part" : " points"));
        // Next to other points the part would take them along in the next drag: the points it had stay picked instead.
        if (whole && curveEdits::pointsIn(after, r.to) != moved)
            self->part() = curveEdits::Part();
        self->setPickedPoints(moved);
    };
    host.cancel = [=] {
        self->preview(std::nullopt);
        self->part() = was;
        self->setPickedPoints(selected);
    };
    return host;
}

ShapeDragHost CurveCanvas::dragHost() {
    ShapeDragHost host;
    CurveCanvas* self = this;
    host.tickAt = [self](float x, bool free) { return snapped(*self, self->tickAt(x), free); };
    host.depthText = [self](float depth) { return self->deltaText(depth); };
    host.pickPart = [self](const curveEdits::Part& part) {
        self->part() = part;
        self->setPickedPoints(curveEdits::pointsIn(self->points(), part));
    };
    host.part = part();
    host.bounds = bounds();
    host.span = std::fabs(yOf(0) - yOf(1));
    return host;
}

CursorShape CurveCanvas::cursorAt(Vec pos, std::optional<size_t> point, CursorShape otherwise) {
    using Grip = ShapeHandles::Grip;
    ShapeHandles h = handles();
    if (h.live)
        return gripCursor(h.at(pos));
    if (ShapeHandles::Grip chip = h.chipAt(pos); chip != ShapeHandles::Grip::None)
        return gripCursor(chip);
    if (ctx.state().armedShape)
        return CursorShape::Crosshair;
    Tool tool = ctx.state().tool;
    if (tool == Tool::Erase)
        return CursorShape::NotAllowed;
    if (Grip frame = h.frameAt(pos); frame != Grip::None)
        return gripCursor(frame);
    bool inCrowd = point && crowded(*point);
    if (point && !inCrowd)
        return CursorShape::Move;
    if (tool == Tool::Draw || tool == Tool::Paint)
        return CursorShape::Crosshair;
    ShapeHandles::Grip grip = h.at(pos);
    return grip != ShapeHandles::Grip::None ? gripCursor(grip) : inCrowd ? CursorShape::Arrow : otherwise;
}

std::unique_ptr<DragGesture> CurveCanvas::handleGesture(Vec pos, Modifiers mods, bool& handled) {
    handled = false;
    using Grip = ShapeHandles::Grip;
    ShapeHandles h = handles();
    if (h.live) {
        handled = true;
        Grip grip = h.at(pos);
        if (grip == Grip::Keep || grip == Grip::None) {
            AutomationEditor::keepShape(ctx);
            // The same press can pick the next part; a click only keeps the shape.
            if (grip == Grip::None && ctx.state().tool == Tool::Pointer)
                return std::make_unique<ClickOrDrag>(across(pos, false), pos, nullptr);
        } else if (grip == Grip::Cancel)
            ctx.state().liveShape.reset();
        else
            return dragLiveShape(ctx, dragHost(), pos, grip);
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
    // The box can be dragged with the Select tool only; the Scale chip with any tool.
    Grip grip = h.chipAt(pos) == Grip::Scale ? Grip::Scale : h.frameAt(pos);
    if (grip == Grip::None)
        return nullptr;
    handled = true;
    // The first and last picked points sit on the box's sides: a drag there is the box's, a click the point's.
    std::optional<size_t> on;
    Points now = points();
    for (size_t i = 0; i < now.size(); i++)
        if (std::fabs(xOf(double(now[i].t)) - pos.x) <= kPointHit && std::fabs(yOf(now[i].value) - pos.y) <= kPointHit)
            on = i;
    if (!on || grip == Grip::Scale)
        return dragBox(boxHost(), pos, grip);
    CurveCanvas* self = this;
    auto onClick = [self, i = *on, shift = mods.shift] {
        Selection next = shift ? self->pickedPoints() : Selection{};
        if (next.erase(i) == 0)
            next.insert(i);
        self->part() = curveEdits::Part();
        self->setPickedPoints(next);
    };
    return std::make_unique<ClickOrDrag>(dragBox(boxHost(), pos, grip), pos, onClick);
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
    using Grip = ShapeHandles::Grip;
    Grip grip = mods.shift ? Grip::None : handles().at(pos);
    if (isBoxGrip(grip) && grip != Grip::Body)
        return dragBox(boxHost(), pos, grip);
    // Select: a drag inside the box moves it, else picks a part; a click off the line lets go of the part when one is
    // picked, else a click does the host's own.
    CurveCanvas* self = this;
    bool onLine = nearLine(pos);
    auto click = [self, onClick, onLine] {
        if ((!self->part().empty() || self->pickedPoints().size() > 1) && !onLine) {
            self->part() = curveEdits::Part();
            self->setPickedPoints({});
            return;
        }
        if (onClick)
            onClick();
    };
    return std::make_unique<ClickOrDrag>(across(pos, grip == Grip::Body), pos, click);
}

bool CurveCanvas::nearLine(Vec pos) {
    Points now = points();
    if (now.empty())
        return false;
    size_t cursor = 0;
    float top = std::numeric_limits<float>::max(), bottom = std::numeric_limits<float>::lowest();
    for (float side : {-2.f, 0.f, 2.f}) { // on a steep stretch the pointer is beside the line, not above it
        cursor = 0;
        float y = yOf(evaluateAt(now, std::max(0.0, tickAt(pos.x + side)), cursor, rest()));
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    return pos.y >= top - kLineClick && pos.y <= bottom + kLineClick;
}

std::unique_ptr<DragGesture> CurveCanvas::orPickPart(std::unique_ptr<DragGesture> upDown, Vec pos,
                                                     std::function<void()> onClick) {
    bool inside = handles().at(pos) == ShapeHandles::Grip::Body;
    return std::make_unique<DragEitherWay>(across(pos, inside), std::move(upDown), pos, std::move(onClick));
}

std::unique_ptr<DragGesture> CurveCanvas::across(Vec pos, bool inBox) {
    if (inBox)
        return dragBox(boxHost(), pos, ShapeHandles::Grip::Body);
    return std::make_unique<PickPart>(*this, pos);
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
        cachedLive = curveEdits::bakeShape(now, l->shape, rest(), detail());
    }
    return cachedLive;
}

void CurveCanvas::drawHandles(NVGcontext* vg) {
    const LiveCurveShape* l = live();
    ShapeHandles h = handles();
    drawPartBand(vg, h);
    if (std::optional<curveEdits::Change> over = hoveredChange(ctx, CurveTarget::Canvas)) {
        Points now = points();
        size_t cursor = 0;
        Rect r = area();
        drawReach(
            vg, curveEdits::reachOf(now, {part(), pickedPoints()}, *over), [this](double t) { return xOf(t); },
            [&](float x) { return yOf(evaluateAt(now, std::max(0.0, tickAt(x)), cursor, rest())); }, r.pos.x,
            r.getRight());
    }
    drawShapeHandles(vg, h, l ? &l->shape : nullptr, l ? deltaText(l->shape.depth) : "");
}

// ---- The Curve modulator's live shape ---------------------------------------------------------------------------

void keepModulatorShape(EditorContext& ctx) {
    std::optional<LiveCurveShape> live = ctx.state().liveShape;
    if (!live || !live->modulator.valid())
        return;
    ctx.state().liveShape.reset();
    TesseraModule* m = ctx.module();
    if (CommandPtr command = m ? bakeLiveShape(m->song(), *live, nullptr) : nullptr)
        m->perform(std::move(command));
}

} // namespace tessera
