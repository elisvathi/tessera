#include "ExpressionLane.hpp"

#include "../interaction/PointReach.hpp"

#include "../../model/Automation.hpp"
#include "../../model/NoteCurveEdits.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/NoteOperators.hpp"
#include "../Theme.hpp"
#include "../editing/CurveCanvas.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/NoteCurveDraw.hpp"
#include "../editing/NoteGestures.hpp"
#include "../interaction/Navigation.hpp"
#include "../widgets/CurveToolbox.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "AutomationEditor.hpp"
#include "PianoRoll.hpp"
#include "TimelineDraw.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

using edits::IdSet;
using edits::NoteList;
using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kCurveHit = 8; // px from a curve that still adds a point to it
// A point is grabbed as far away as a press would add one, so a point on the curve is never covered by "add a point"
// (the first point, at the note's start, was hard to grab).
constexpr float kPointHit = kCurveHit;
constexpr float kBendHit = 5;
constexpr float kPointRadius = 3;
constexpr float kBendRadius = 2.5f;
constexpr float kMinBendSpan = 14; // px: narrower segments hide their bend handle
constexpr float kSampleStep = 3;   // px between curve samples
constexpr float kTensionPerPx = 1.f / 60;
constexpr float kFocusHeader = 24; // px: the zoomed hit's header above its curve
constexpr float kFocusMargin = 16; // px left and right of the zoomed hit

/// Adds, moves or bends one point of one note's curve. One undo step on release.
class CurveGesture : public DragGesture {
  public:
    enum class Mode { Move, Bend };

    CurveGesture(PianoRollView& view, ExpressionLane& lane, NoteId note, size_t index, Mode mode, Vec press, bool added,
                 NoteList start)
        : view(view), lane(lane), note(note), index(index), mode(mode), press(press), added(added),
          before(view.committedNotes()), result(std::move(start)) {
        if (const Note* n = find(result))
            startTension =
                index < expr::points(*n, lane.curve).size() ? expr::points(*n, lane.curve)[index].tension : 0;
    }
    void update(Vec pos, Modifiers mods) override {
        NoteList next = result;
        Note* n = find(next);
        if (!n)
            return;
        std::vector<ExprPoint>& curve = expr::points(*n, lane.curve);
        if (index >= curve.size())
            return;
        if (mode == Mode::Bend) {
            if (index + 1 >= curve.size())
                return;
            // Positive tension lifts a rising segment, so dragging up bends toward the pointer either way.
            float direction = curve[index + 1].value >= curve[index].value ? 1.f : -1.f;
            curve[index].tension = std::clamp(startTension + (press.y - pos.y) * kTensionPerPx * direction, -1.f, 1.f);
            value = curve[index].tension;
        } else {
            float x0 = float(lane.axis().tickToX(double(n->start)));
            float x1 = float(lane.axis().tickToX(double(n->end())));
            float p = x1 > x0 ? (pos.x - x0) / (x1 - x0) : 0;
            float v = lane.valueAt(pos.y);
            if (lane.curve == expr::Curve::Pitch && mods.shift)
                v = std::round(v);
            expr::movePoint(curve, index, p, v);
            value = curve[index].value;
        }
        moved = true;
        result = std::move(next);
        view.setPreview(result);
    }
    void commit() override {
        view.clearPreview();
        if (!(result == before))
            view.commit(std::string(added                ? "Add "
                                    : mode == Mode::Bend ? "Bend "
                                                         : "Move ") +
                            lowerName() + (added ? " point" : " curve"),
                        before, result);
        if (mode == Mode::Move)
            if (const Note* n = find(result); n && index < expr::points(*n, lane.curve).size()) {
                const ExprPoint& p = expr::points(*n, lane.curve)[index];
                view.pickCurvePoint({note, p.pos, p.value}, lane.curve, false);
            }
        if (added)
            markPointAdded();
    }
    void cancel() override { view.clearPreview(); }
    std::string readout() const override {
        if (mode == Mode::Bend) {
            char text[32];
            snprintf(text, sizeof(text), "Bend %+.0f%%", value * 100);
            return text;
        }
        return lane.describe(value);
    }
    CursorShape cursor() const override { return mode == Mode::Bend ? CursorShape::ResizeV : CursorShape::Move; }

  private:
    Note* find(NoteList& notes) {
        for (Note& n : notes)
            if (n.id == note)
                return &n;
        return nullptr;
    }
    std::string lowerName() const { return curveName(view.track(), lane.curve, true); }

    PianoRollView& view;
    ExpressionLane& lane;
    NoteId note;
    size_t index;
    Mode mode;
    Vec press;
    bool added;
    NoteList before, result;
    float startTension = 0, value = 0;
    bool moved = false;
};

} // namespace

/// The curve toolbox's gestures and handles on the zoomed hit's curve. Times are the clip's ticks, values 0..1 of the
/// curve's span (noteCurves), so a live shape here is a note-curve shape on that one hit and is kept like one.
class ExpressionLane::Canvas : public CurveCanvas {
  public:
    Canvas(EditorContext& ctx, ExpressionLane& lane) : CurveCanvas(ctx), lane(lane) {}
    curveEdits::Points points() override {
        const Note* n = find(lane.owner.notes());
        return n ? noteCurves::toCurve(*n, lane.curve) : curveEdits::Points{};
    }
    void preview(std::optional<curveEdits::Points> p) override {
        if (!p) {
            lane.owner.clearPreview();
            return;
        }
        lane.owner.setPreview(with(*p));
    }
    void commit(const curveEdits::Points& p, const std::string& name) override {
        NoteList before = lane.owner.committedNotes();
        NoteList after = with(p);
        if (!(after == before))
            lane.owner.commit(name, before, after);
    }
    float xOf(double t) override { return float(lane.axis().tickToX(t)); }
    double tickAt(float x) override { return lane.axis().xToTick(x); }
    float yOf(float value) override { return lane.yFor(noteCurves::fromUnit(lane.curve, value)); }
    float valueAt(float y, bool free) override { return noteCurves::toUnit(lane.curve, lane.valueAt(y)); }
    Rect area() override { return Rect(0, lane.top(), lane.box.size.x, lane.box.size.y - lane.top() - kPad); }
    float rest() override { return noteCurves::restOf(lane.curve, curveRest(lane.owner.track(), lane.curve)); }
    double snap() override {
        // A hit is often a sixteenth long: the grid inside it is an eighth of the hit at most.
        const Note* n = find(lane.owner.committedNotes());
        double step = lane.owner.snapStep();
        return n ? std::min(step > 0 ? step : double(n->length), double(std::max<Tick>(1, n->length / 8))) : step;
    }
    curveEdits::Part bounds() override {
        const Note* n = find(lane.owner.committedNotes());
        return n ? curveEdits::Part{n->start, n->end()} : curveEdits::Part{};
    }
    std::string deltaText(float delta) override {
        return noteCurveActions::unitText(lane.owner.track(), lane.curve, delta);
    }
    std::string restText() override { return "the note"; }
    std::string noun() override {
        return lane.curve == expr::Curve::Pitch ? "bend" : curveName(lane.owner.track(), lane.curve, true);
    }
    float detail() override { return noteCurves::detailOf(lane.curve); }
    float startDepth() override {
        // A quarter of what the lane shows: Pitch shows a window of the whole ±48.
        return lane.curve == expr::Curve::Pitch
                   ? noteCurves::toUnit(lane.curve, lane.owner.pitchWindow / 2) - noteCurves::toUnit(lane.curve, 0)
                   : 0.25f;
    }
    LiveCurveShape tag(const curveEdits::LiveShape& shape) override {
        const Clip* c = lane.owner.clip();
        return LiveCurveShape{LaneOwner::ofClip(c ? c->id : ClipId()),
                              AutomationId(),
                              shape,
                              lane.curve,
                              edits::IdSet{lane.focus},
                              ModulatorId(),
                              lane.owner.track() ? lane.owner.track()->id : TrackId()};
    }
    bool owns(const LiveCurveShape& live) override {
        const Clip* c = lane.owner.clip();
        return c && live.owner.clip == c->id && live.noteCurve == lane.curve && live.notes.size() == 1 &&
               live.notes.count(lane.focus);
    }

    autoEdits::Selection pickedPoints() override {
        const Note* n = lane.owner.pointsCurve == lane.curve ? find(lane.owner.notes()) : nullptr;
        return n ? noteCurves::pickedOn(*n, lane.curve, lane.owner.curvePoints) : autoEdits::Selection{};
    }
    void setPickedPoints(autoEdits::Selection picked) override {
        lane.owner.curvePoints.clear();
        lane.owner.pointsCurve = lane.curve;
        const Note* n = find(lane.owner.notes());
        for (size_t i : picked)
            if (n && i < expr::points(*n, lane.curve).size()) {
                const ExprPoint& p = expr::points(*n, lane.curve)[i];
                lane.owner.curvePoints.push_back({n->id, p.pos, p.value});
            }
    }

  private:
    /// The zoomed hit in `notes`, or null.
    const Note* find(const NoteList& notes) {
        for (const Note& n : notes)
            if (n.id == lane.focus)
                return &n;
        return nullptr;
    }
    /// The clip's notes with the hit's curve made of `p`.
    NoteList with(const curveEdits::Points& p) {
        NoteList notes = lane.owner.committedNotes();
        for (Note& n : notes)
            if (n.id == lane.focus)
                noteCurves::fromCurve(n, lane.curve, p, rest());
        return notes;
    }
    ExpressionLane& lane;
};

ExpressionLane::ExpressionLane(EditorContext& ctx, PianoRollView& owner)
    : InteractiveView(ctx), owner(owner), canvas(std::make_unique<Canvas>(ctx, *this)) {
    Canvas* cv = canvas.get();
    EditorContext* c = &ctx;
    PianoRollView* roll = &owner;
    CurveToolboxHost host;
    host.backLabel = "Back";
    host.backTooltip = withShortcut("Back to the hits: the curve stays as it is", Action::Close);
    host.back = [c, roll] {
        AutomationEditor::keepShape(*c);
        roll->focusCurve(NoteId());
    };
    host.change = [cv](curveEdits::Change change) { cv->change(change); };
    host.copy = [cv] { cv->copyShape(); };
    host.paste = [cv] { cv->pasteShape(); };
    host.shape = [cv](curveEdits::ShapeKind kind) { cv->placeShape(kind); };
    host.settle = [c] { AutomationEditor::keepShape(*c); };
    host.target = CurveTarget::Canvas;
    host.picked = [cv] { return cv->picked(); };
    host.kind = [cv] { return cv->kind(); };
    host.hasPoints = [cv] { return cv->hasCurve(); };
    tools = new CurveToolbox(ctx, host);
    tools->visible = false;
    addChild(tools);
}

ExpressionLane::~ExpressionLane() = default;

float ExpressionLane::low() const { return curve == expr::Curve::Pitch ? -owner.pitchWindow : expr::info(curve).min; }

float ExpressionLane::high() const { return curve == expr::Curve::Pitch ? owner.pitchWindow : expr::info(curve).max; }

void ExpressionLane::step() {
    focus = owner.curveFocus();
    // Another hit (or none): the part picked on the last one goes, and a shape still live on it is kept.
    if (focus != canvasFor) {
        const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (live && live->noteCurve && live->notes.size() == 1 && live->notes.count(canvasFor))
            AutomationEditor::keepShape(ctx);
        if (canvasFor.valid())
            ctx.state().canvasPart = curveEdits::Part();
        owner.curvePoints.clear();
        canvasFor = focus;
    }
    tools->visible = focus.valid() && visible;
    if (tools->visible) {
        tools->box.pos = Vec(6, 3);
        float room = (curve == expr::Curve::Pitch ? rangeButton().pos.x : box.size.x) - 6 - 180;
        tools->layout(std::max(kFocusHeader - 6, room), kFocusHeader - 6);
    }
    if (focus.valid())
        for (const Note& n : owner.committedNotes())
            if (n.id == focus) {
                focusAxis.setZoomLimits(1e-6, 1e6);
                focusAxis.setViewWidth(std::max(1.f, box.size.x - 2 * kFocusMargin));
                focusAxis.showRange(double(n.start), double(n.end()));
                // showRange keeps its own small margin; the lane's margin goes in front of it.
                focusAxis.scrollByPx(-kFocusMargin);
            }
    InteractiveView::step();
}

const TimeAxis& ExpressionLane::axis() const { return focus.valid() ? focusAxis : owner.viewport.time; }

float ExpressionLane::top() const { return focus.valid() ? kFocusHeader : kPad; }

float ExpressionLane::valueAt(float y) const {
    float h = std::max(1.f, box.size.y - top() - kPad);
    float x = std::clamp(1.f - (y - top()) / h, 0.f, 1.f);
    return low() + x * (high() - low());
}

float ExpressionLane::yFor(float value) const {
    float x = (std::clamp(value, low(), high()) - low()) / (high() - low());
    return top() + (1.f - x) * (box.size.y - top() - kPad);
}

IdSet ExpressionLane::editable() {
    if (focus.valid())
        return IdSet{focus};
    IdSet selected = owner.selectedIds();
    return selected.empty() ? edits::idsOf(owner.committedNotes()) : selected;
}

std::string ExpressionLane::describe(float value) const {
    char text[48];
    if (curve == expr::Curve::Pitch)
        snprintf(text, sizeof(text), "Pitch %+.2f st", double(value));
    else
        return curveValueText(owner.track(), curve, value);
    return text;
}

Rect ExpressionLane::rangeButton() const {
    return focus.valid() ? Rect(box.size.x - 44, 5, 40, 14) : Rect(box.size.x - 44, 3, 40, 14);
}

ExpressionLane::Hit ExpressionLane::hitTest(Vec pos) {
    Hit best;
    float bestDistance = kPointHit + 1;
    float bestBend = kBendHit + 1;
    Hit bend;
    IdSet allowed = editable();
    const TimeAxis& t = axis();
    float rest = curveRest(owner.track(), curve);
    for (const Note& n : owner.committedNotes()) {
        if (!allowed.count(n.id))
            continue;
        float x0 = float(t.tickToX(double(n.start)));
        float x1 = float(t.tickToX(double(n.end())));
        if (pos.x < x0 - kPointHit || pos.x > x1 + kPointHit)
            continue;
        const std::vector<ExprPoint>& points = expr::points(n, curve);
        for (size_t i = 0; i < points.size(); i++) {
            Vec at(x0 + points[i].pos * (x1 - x0), yFor(points[i].value));
            float d = at.minus(pos).norm();
            double reach = kPointHit;
            if (size_t next = pos.x < at.x ? i - 1 : i + 1;
                next < points.size()) // i - 1 wraps past the end at the first
                reach = pointReach(kPointHit,
                                   Vec(x0 + points[next].pos * (x1 - x0), yFor(points[next].value)).minus(at).norm());
            if (d < bestDistance && d <= reach) {
                bestDistance = d;
                best = {Hit::Kind::Point, n.id, i};
            }
        }
        for (size_t i = 0; i + 1 < points.size(); i++) {
            float ax = x0 + points[i].pos * (x1 - x0), bx = x0 + points[i + 1].pos * (x1 - x0);
            if (bx - ax < kMinBendSpan)
                continue;
            float mid = (points[i].pos + points[i + 1].pos) / 2;
            float d = Vec((ax + bx) / 2, yFor(expressionAt(points, mid, rest))).minus(pos).norm();
            if (d < bestBend) {
                bestBend = d;
                bend = {Hit::Kind::Bend, n.id, i};
            }
        }
    }
    // A bend handle wins only when it is nearer than the nearest point.
    if (bend.kind != Hit::Kind::None && bestBend < bestDistance)
        return bend;
    if (best.kind != Hit::Kind::None)
        return best;
    // Inside a note's span and near its curve: the note whose curve passes closest. Farther away a drag picks
    // points, so pressing must be close to a curve to add one.
    float closest = kCurveHit;
    for (const Note& n : owner.committedNotes()) {
        if (!allowed.count(n.id))
            continue;
        float x0 = float(t.tickToX(double(n.start)));
        float x1 = float(t.tickToX(double(n.end())));
        if (pos.x < x0 || pos.x > x1)
            continue;
        float p = x1 > x0 ? (pos.x - x0) / (x1 - x0) : 0;
        float d = std::fabs(yFor(expressionAt(expr::points(n, curve), p, rest)) - pos.y);
        if (d < closest) {
            closest = d;
            best = {Hit::Kind::Span, n.id, 0};
        }
    }
    return best;
}

std::unique_ptr<DragGesture> ExpressionLane::startGesture(Vec pos, int button, Modifiers mods) {
    ctx.state().clipLaneFocus = false;
    if (!owner.clip())
        return nullptr;
    if (button == GLFW_MOUSE_BUTTON_LEFT && curve == expr::Curve::Pitch && rangeButton().contains(pos)) {
        owner.openPitchWindowMenu();
        return nullptr;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (!focus.valid())
            owner.curveLaneFocus = true;
        openTools(pos, mods);
        return nullptr;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return nullptr;
    if (focus.valid()) {
        owner.curveLaneFocus = true;
        // Zoomed onto one hit: the curve toolbox's handles first, then its points, then the tools. Points move on
        // this lane's own time.
        if (pos.y < top())
            return nullptr;
        bool handled = false;
        if (std::unique_ptr<DragGesture> g = canvas->handleGesture(pos, mods, handled))
            return g;
        if (handled)
            return nullptr;
        Tool tool = ctx.state().tool;
        Hit hit = tool == Tool::Erase ? Hit() : hitTest(pos);
        if (hit.kind == Hit::Kind::Point)
            return canvas->pointPress(hit.index, pos, mods, [&]() -> std::unique_ptr<DragGesture> {
                if (canvas->pickedPoints().size() > 1)
                    return canvas->movePicked(pos);
                return std::make_unique<CurveGesture>(owner, *this, hit.note, hit.index, CurveGesture::Mode::Move, pos,
                                                      false, owner.committedNotes());
            });
        // A Select click on the hit adds a point there.
        ExpressionLane* lane = this;
        bool shift = mods.shift;
        auto add = [lane, pos, shift] { lane->addPointAt(pos, shift); };
        if (hit.kind == Hit::Kind::Bend && tool == Tool::Pointer)
            return canvas->orPickPart(std::make_unique<CurveGesture>(owner, *this, hit.note, hit.index,
                                                                     CurveGesture::Mode::Bend, pos, false,
                                                                     owner.committedNotes()),
                                      pos, add);
        return canvas->toolGesture(pos, mods, add);
    }
    return toolGesture(pos, mods);
}

std::unique_ptr<DragGesture> ExpressionLane::pointGesture(Hit hit, Vec pos, Modifiers mods) {
    if (hit.kind == Hit::Kind::Point) {
        // Moves the point, or every picked point when it is one of them; a click picks it (Shift adds).
        const Note* n = nullptr;
        for (const Note& c : owner.committedNotes())
            if (c.id == hit.note)
                n = &c;
        if (n && hit.index < expr::points(*n, curve).size()) {
            BendHit grab{hit.note, int(hit.index), expr::points(*n, curve)[hit.index].pos, false};
            ExpressionLane* lane = this;
            return noteGestures::shapeCurve(owner, pos, grab, curve,
                                            [lane](double y) { return double(lane->valueAt(float(y))); });
        }
    }
    NoteList notes = owner.committedNotes();
    if (hit.kind == Hit::Kind::Span) {
        for (Note& n : notes)
            if (n.id == hit.note) {
                float x0 = float(axis().tickToX(double(n.start)));
                float x1 = float(axis().tickToX(double(n.end())));
                float v = valueAt(pos.y);
                if (curve == expr::Curve::Pitch && mods.shift)
                    v = std::round(v);
                hit.index = expr::addPoint(expr::points(n, curve), x1 > x0 ? (pos.x - x0) / (x1 - x0) : 0, v,
                                           curveRest(owner.track(), curve), ctx.state().pointKind);
            }
        return std::make_unique<CurveGesture>(owner, *this, hit.note, hit.index, CurveGesture::Mode::Move, pos, true,
                                              std::move(notes));
    }
    return std::make_unique<CurveGesture>(owner, *this, hit.note, hit.index,
                                          hit.kind == Hit::Kind::Bend ? CurveGesture::Mode::Bend
                                                                      : CurveGesture::Mode::Move,
                                          pos, false, std::move(notes));
}

void ExpressionLane::openTools(Vec pos, Modifiers mods) {
    Hit hit = hitTest(pos);
    std::function<void()> deletePoint;
    if (hit.kind == Hit::Kind::Point)
        deletePoint = [this, pos, mods] { doubleClick(pos, mods); };
    if (!focus.valid()) {
        // The lane and the notes show one curve, so the tools are the ones the notes' curve has.
        if (owner.notesCurve() != curve || !owner.editingNoteCurve())
            owner.editNoteCurve(curve);
        owner.openCurveTools(hit.note, Tick(std::max(0.0, axis().xToTick(pos.x))), deletePoint);
        return;
    }
    Canvas* cv = canvas.get();
    rack::ui::Menu* menu = menus::open();
    CurveMenu about;
    about.name = curveName(owner.track(), curve);
    about.color = owner.track() ? owner.track()->color : 0;
    about.spot = {"whole curve", [cv] { cv->part() = cv->bounds(); }};
    appendCurveTitle(menu, tools->actions(), about);
    appendCurveTools(menu, ctx, tools->actions(), about);
    if (deletePoint)
        menu->addChild(menus::item(icons::kDelete, "Delete point", "double-click", deletePoint));
}

void ExpressionLane::addPointAt(Vec pos, bool wholeSemitones) {
    NoteList before = owner.committedNotes();
    NoteList after = before;
    for (Note& n : after)
        if (n.id == focus) {
            float x0 = float(axis().tickToX(double(n.start)));
            float x1 = float(axis().tickToX(double(n.end())));
            if (pos.x < x0 || pos.x > x1)
                return;
            float v = valueAt(pos.y);
            if (curve == expr::Curve::Pitch && wholeSemitones)
                v = std::round(v);
            expr::addPoint(expr::points(n, curve), x1 > x0 ? (pos.x - x0) / (x1 - x0) : 0, v,
                           curveRest(owner.track(), curve), ctx.state().pointKind);
        }
    owner.commit("Add " + curveName(owner.track(), curve, true) + " point", before, after);
    if (ctx.state().canvasPart.empty())
        owner.pickAddedPoint(before, after, curve);
    markPointAdded();
}

void ExpressionLane::doubleClick(Vec pos, Modifiers mods) {
    if (pointJustAdded())
        return;
    if (focus.valid() && (pos.y < top() || !canvas->takesPoint(pos)))
        return;
    Hit hit = hitTest(pos);
    if (hit.kind != Hit::Kind::Point) {
        if (focus.valid())
            addPointAt(pos, mods.shift);
        else if (hasTools() && ctx.state().tool == Tool::Pointer && !ctx.state().liveShape &&
                 noteHandles().at(pos) == ShapeHandles::Grip::None)
            addPointsAt(pos);
        return;
    }
    NoteList before = owner.committedNotes();
    NoteList after = before;
    for (Note& n : after)
        if (n.id == hit.note)
            expr::removePoint(expr::points(n, curve), hit.index);
    owner.commit("Delete " + curveName(owner.track(), curve, true) + " point", before, after);
}

void ExpressionLane::wheel(Vec pos, Vec delta, Modifiers mods) {
    if (focus.valid())
        return; // the zoomed hit always fills the lane
    ctx.touchNavigation();
    if (mods.ctrl)
        owner.viewport.time.animateZoomAt(pos.x, wheelZoomFactor(delta.y), kZoomAnimationSeconds);
    else
        owner.viewport.time.scrollByPx(-(delta.y + delta.x));
}

bool ExpressionLane::handleAction(Action action) {
    if (!focus.valid())
        return false;
    if (runCurveShortcut(ctx, tools->actions(), action))
        return true;
    switch (action) {
    case Action::Delete:
        if (!ctx.state().canvasPart.empty() || !canvas->pickedPoints().empty())
            canvas->change(curveEdits::Change::Clear);
        return true;
    case Action::Quantize:
        canvas->change(curveEdits::Change::Quantize);
        return true;
    case Action::Copy:
        canvas->copyShape();
        return true;
    case Action::Paste:
    case Action::PasteAtMouse:
        canvas->pasteShape();
        return true;
    case Action::Cut:
    case Action::Duplicate:
        return true; // never the hit itself while its curve is zoomed
    default:
        return false;
    }
}

void ExpressionLane::onLeave(const LeaveEvent& e) {
    hovering = false;
    InteractiveView::onLeave(e);
}

CursorShape ExpressionLane::hoverCursor(Vec pos, Modifiers mods) {
    hoverPos = pos;
    hovering = true;
    if (focus.valid() && pos.y >= top()) {
        Hit hit = hitTest(pos);
        Hit::Kind kind = hit.kind;
        return canvas->cursorAt(pos, kind == Hit::Kind::Point ? std::optional<size_t>(hit.index) : std::nullopt,
                                kind == Hit::Kind::Bend   ? CursorShape::ResizeV
                                : kind == Hit::Kind::Span ? CursorShape::AddPoint
                                                          : CursorShape::Arrow);
    }
    if (curve == expr::Curve::Pitch && rangeButton().contains(pos))
        return CursorShape::Hand;
    return toolCursor(pos, mods);
}

void ExpressionLane::drawHovered(NVGcontext* vg, NVGcolor color) {
    Hit hit = hitTest(hoverPos);
    if (hit.kind == Hit::Kind::None)
        return;
    const theme::Palette& c = theme::colors();
    for (const Note& n : owner.committedNotes()) {
        const std::vector<ExprPoint>& points = expr::points(n, curve);
        if (n.id != hit.note || points.empty())
            continue;
        float x0 = float(axis().tickToX(double(n.start))), width = float(axis().tickToX(double(n.end()))) - x0;
        if (hit.kind == Hit::Kind::Span && width > 0)
            hit.index = size_t(std::max(0, segmentAt(points, (hoverPos.x - x0) / width)));
        if (hit.index >= points.size())
            return;
        const ExprPoint& p = points[hit.index];
        if (hit.kind == Hit::Kind::Point) {
            draw::hotCurvePoint(vg, Vec(x0 + p.pos * width, yFor(p.value)),
                                owner.pointPicked(n.id, curve, p) ? c.select : c.text0, c.bg0,
                                p.curve == CurveType::Hold);
        } else if (hit.index + 1 < points.size() && (points[hit.index + 1].pos - p.pos) * width >= kMinBendSpan) {
            float mid = (p.pos + points[hit.index + 1].pos) / 2;
            float value = expressionAt(points, mid, curveRest(owner.track(), curve));
            draw::bendHandle(vg, Vec(x0 + mid * width, yFor(value)), nvgLerpRGBA(color, c.text0, 0.6f), c.bg0);
        }
    }
}

void ExpressionLane::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg0);
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, 1);
    nvgFillColor(vg, c.line1);
    nvgFill(vg);

    const Clip* clip = owner.clip();
    if (!clip)
        return;
    nvgSave(vg);
    nvgScissor(vg, 0, 0, box.size.x, box.size.y);
    if (!focus.valid())
        timeline::drawGrid(vg, owner.viewport.time, owner.timeSig(), box.size.y, owner.snapStep());
    float rest = curveRest(owner.track(), curve);
    if (curve == expr::Curve::Pitch) {
        // The no-bend line, and a faint line at each octave inside the window.
        nvgBeginPath(vg);
        nvgRect(vg, 0, yFor(0), box.size.x, 1);
        nvgFillColor(vg, c.line2);
        nvgFill(vg);
        nvgBeginPath(vg);
        for (float st = 12; st < owner.pitchWindow; st += 12) {
            nvgRect(vg, 0, yFor(st), box.size.x, 1);
            nvgRect(vg, 0, yFor(-st), box.size.x, 1);
        }
        nvgFillColor(vg, c.line0);
        nvgFill(vg);
    } else if (rest > low() && rest < high()) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, yFor(rest), box.size.x, 1);
        nvgFillColor(vg, c.line2);
        nvgFill(vg);
    }

    const Track* track = owner.track();
    NVGcolor base = theme::track(track ? track->color : 0x9AA1AB);
    IdSet selected = owner.selectedIds();
    const TimeAxis& t = axis();
    std::optional<Vec> mouse;
    if (hasGesture())
        mouse = localMouse();
    else if (hovering)
        mouse = hoverPos;
    draw::CurvePoints marks(vg, mouse, theme::colors().bg0);
    // A shape still live, placed here or up on the notes, shows on each curve as it would be kept.
    const std::optional<LiveCurveShape>& placed = ctx.state().liveShape;
    const LiveCurveShape* live = !focus.valid() && placed && placed->noteCurve == curve ? &*placed : nullptr;
    float restUnit = noteCurves::restOf(curve, rest);
    ShapeHandles handles = noteHandles();
    drawPartBand(vg, handles);
    for (const Note& n : owner.notes()) {
        if (focus.valid() && n.id != focus)
            continue;
        float x0 = float(t.tickToX(double(n.start)));
        float x1 = float(t.tickToX(double(n.end())));
        if (x1 < 0)
            continue;
        if (x0 > box.size.x)
            break;
        if (focus.valid())
            drawFocusHeader(vg, n);
        bool editableNote = focus.valid() || selected.empty() || selected.count(n.id);
        NVGcolor color = editableNote ? base : nvgTransRGBAf(base, 0.3f);
        // The note's span, so it is clear where a click adds a point.
        nvgBeginPath(vg);
        nvgRect(vg, x0, top(), std::max(1.f, x1 - x0 - 1), box.size.y - top() - kPad);
        nvgFillColor(vg, nvgTransRGBAf(base, selected.count(n.id) ? 0.12f : 0.05f));
        nvgFill(vg);

        const std::vector<ExprPoint>& points = expr::points(n, curve);
        bool shaped = live && noteCurves::reaches(live->notes, n.id) && n.end() > live->shape.part.from &&
                      n.start < live->shape.part.to;
        auto yAt = [&](float x) {
            float value = expressionAt(points, x1 > x0 ? (x - x0) / (x1 - x0) : 0, rest);
            if (shaped)
                value = noteCurves::fromUnit(curve, curveEdits::withShape(live->shape, t.xToTick(x),
                                                                          noteCurves::toUnit(curve, value), restUnit));
            return yFor(value);
        };
        float partWidth =
            shaped ? float(t.tickToX(double(live->shape.part.to)) - t.tickToX(double(live->shape.part.from))) : 0;
        float step = noteCurveStep(kSampleStep, x1 - x0, points, shaped ? &live->shape : nullptr, partWidth);
        if (!points.empty() || shaped) {
            // Filled from the rest line, as in an automation lane: it shows which side of 0 V the curve is on.
            float zero = yFor(rest), last = x0;
            nvgBeginPath(vg);
            sampleNoteCurve(points, x0, x1, 0, box.size.x, step, [&](float x, bool first) {
                if (first)
                    nvgMoveTo(vg, x, zero);
                nvgLineTo(vg, x, yAt(x));
                last = x;
            });
            nvgLineTo(vg, last, zero);
            nvgClosePath(vg);
            nvgFillColor(vg, nvgTransRGBAf(color, color.a * 0.15f));
            nvgFill(vg);
        }
        nvgBeginPath(vg);
        sampleNoteCurve(points, x0, x1, 0, box.size.x, step, [&](float x, bool first) {
            float y = yAt(x);
            if (first)
                nvgMoveTo(vg, x, y);
            else
                nvgLineTo(vg, x, y);
        });
        nvgStrokeColor(vg, color);
        nvgStrokeWidth(vg, points.empty() && !shaped ? 1.f : 1.5f);
        nvgStroke(vg);
        if (!editableNote || shaped)
            continue;
        for (size_t i = 0; i < points.size(); i++) {
            bool picked =
                focus.valid() ? owner.pointPicked(n.id, curve, points[i]) : owner.pointLit(n, curve, points[i]);
            float x = x0 + points[i].pos * (x1 - x0);
            float room = draw::roomFor(x, i > 0 ? x0 + points[i - 1].pos * (x1 - x0) : x - box.size.x,
                                       i + 1 < points.size() ? x0 + points[i + 1].pos * (x1 - x0) : x + box.size.x);
            marks.add(Vec(x, yFor(points[i].value)), room, picked ? theme::colors().select : color,
                      picked ? draw::CurvePoints::Look::Picked : draw::CurvePoints::Look::Plain,
                      points[i].curve == CurveType::Hold);
        }
    }
    if (!focus.valid() && hoveredChange(ctx, CurveTarget::Notes))
        for (const Note& n : noteCurveActions::notes(ctx)) {
            float x0 = float(t.tickToX(double(n.start))), width = float(t.tickToX(double(n.end()))) - x0;
            if (width <= 0 || x0 > box.size.x || x0 + width < 0)
                continue;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            drawReach(
                vg, owner.hoveredReach(n, curve), [&t](double tick) { return float(t.tickToX(tick)); },
                [&](float x) { return yFor(expressionAt(points, (x - x0) / width, rest)); }, 0, box.size.x);
        }
    marks.draw();
    if (hovering && !hasGesture() && !ctx.state().liveShape)
        drawHovered(vg, base);

    // Zoomed onto a hit: a live shape shows on the line as it would be kept, then the part's band and the handles.
    if (focus.valid()) {
        curveEdits::Points live = canvas->withLive();
        if (!live.empty()) {
            float r = canvas->rest();
            size_t cursor = 0;
            curveEdits::Part b = canvas->bounds();
            float x0 = canvas->xOf(double(b.from)), x1 = canvas->xOf(double(b.to));
            nvgBeginPath(vg);
            draw::sampleSpan(x0, x1, 0, box.size.x, kSampleStep, [&](float x, bool first) {
                float y = canvas->yOf(evaluateAt(live, canvas->tickAt(x), cursor, r));
                if (first)
                    nvgMoveTo(vg, x, y);
                else
                    nvgLineTo(vg, x, y);
            });
            nvgStrokeColor(vg, c.queue);
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        }
        canvas->drawHandles(vg);
    }

    drawShapeHandles(vg, handles, handles.live && live ? &live->shape : nullptr,
                     handles.live && live ? noteCurveActions::unitText(track, curve, live->shape.depth) : "");

    drawVoltScale(vg, rest);

    // A curve no note has drawn yet is a flat line at the edge; say how to start, as an empty automation lane does.
    bool drawnAny = std::any_of(owner.notes().begin(), owner.notes().end(),
                                [&](const Note& n) { return !expr::points(n, curve).empty(); });
    if (!focus.valid() && !drawnAny && box.size.y >= 40) {
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2,
                             NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        // Above the middle, clear of Pitch's no-bend line.
        draw::text(vg, hint, box.size.x / 2, top() + (box.size.y - top()) * 0.35f,
                   "Click a line to add a point, draw, or drag across to pick a part");
    }

    if (curve == expr::Curve::Pitch) {
        Rect b = rangeButton();
        draw::roundedRect(vg, b, 3, c.bg2);
        draw::TextStyle style{theme::fonts::mono(), theme::metrics::kTextRuler, c.text1,
                              NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        char text[16];
        snprintf(text, sizeof(text), "±%.0f", double(owner.pitchWindow));
        draw::text(vg, style, b.getCenter().x, b.getCenter().y, text);
    }
    nvgRestore(vg);
}

void ExpressionLane::drawVoltScale(NVGcontext* vg, float rest) {
    int slot = expr::slotOf(curve);
    const Track* track = owner.track();
    const NoteCurveDef* def = slot >= 0 && track ? findNoteCurve(*track, slot) : nullptr;
    float textH = theme::metrics::kTextRuler + 2;
    float first = top(), last = box.size.y - kPad;
    if (!def || last - first < 2 * textH)
        return;
    const theme::Palette& c = theme::colors();
    draw::TextStyle style{theme::fonts::mono(), theme::metrics::kTextRuler, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    auto label = [&](float y, float volts) {
        char text[16];
        snprintf(text, sizeof(text), "%g V", double(volts));
        draw::roundedRect(vg, Rect(1, y - textH / 2, draw::textWidth(vg, style, text) + 4, textH), 2,
                          nvgTransRGBAf(c.bg0, 0.85f));
        draw::text(vg, style, 3, y, text);
    };
    label(first + textH / 2, def->rangeMax);
    label(last - textH / 2, def->rangeMin);
    float zero = yFor(rest);
    if (def->rangeMin < 0 && def->rangeMax > 0 && zero - first > 1.5f * textH && last - zero > 1.5f * textH)
        label(zero, 0);
}

void ExpressionLane::drawFocusHeader(NVGcontext* vg, const Note& note) {
    const theme::Palette& c = theme::colors();
    // The toolbox (a child widget) sits at the left of the header; the title follows it.
    Rect back(tools->box.pos.x, tools->box.pos.y, tools->usedWidth(), tools->box.size.y);

    std::string what = curveName(owner.track(), curve, true);
    const DrumLane* lane = owner.laneOf(note.pitch);
    std::string title = (lane ? lane->name : std::string("Hit")) + "  ·  hit at " +
                        fields::format(fields::Field::Start, double(note.start) / kPpq, owner.timeSig()) + "  ·  " +
                        what;
    draw::TextStyle titleStyle{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0,
                               NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float x = back.getRight() + 10;
    draw::text(vg, titleStyle, x, back.getCenter().y, title);
    // A trigger is over in 1 ms, but the curve still plays across the written hit: say how long that is.
    std::string hint = fields::format(fields::Field::Length, double(note.length) / kPpq, owner.timeSig()) +
                       ", then holds until the next hit";
    draw::TextStyle hintStyle{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2,
                              NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    float right = (curve == expr::Curve::Pitch ? rangeButton().pos.x : box.size.x) - 8;
    float titleRight = x + draw::textWidth(vg, titleStyle, title) + 16;
    if (right - titleRight > 60)
        draw::text(vg, hintStyle, right, back.getCenter().y, draw::ellipsize(vg, hintStyle, hint, right - titleRight));
}

} // namespace tessera
