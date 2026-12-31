#include "CurveView.hpp"

#include "../interaction/PointReach.hpp"

#include "../../model/Arrangement.hpp"
#include "../../model/Automation.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/Modulators.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/CurveCanvas.hpp"
#include "../editing/DeviceActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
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

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kPad = 6;
constexpr float kHit = 6;
constexpr float kGripHit = 8;
constexpr int kRowsEachWay = 7;    // rows shown either side of the knob as set, when a curve opens
constexpr float kRulerLabels = 12; // the ruler's top row, with the positions; the segment is under it

bool discrete(const devices::ParamInfo& info) {
    using K = devices::ParamInfo::Kind;
    return info.kind == K::Integer || info.kind == K::Choice || info.kind == K::Toggle;
}

/// The display values a stepped setting can take, lowest first.
std::vector<float> stepsOf(const devices::ParamInfo& info) {
    std::vector<float> out;
    if (info.kind == devices::ParamInfo::Kind::Choice) {
        for (size_t i = 0; i < info.choices.size(); i++)
            out.push_back(float(i));
    } else if (info.kind == devices::ParamInfo::Kind::Toggle) {
        out = {0, 1};
    } else {
        for (float d = info.min; d <= info.max + 0.5f; d += 1)
            out.push_back(d);
    }
    return out;
}

/// How far a Curve moves one of its further settings, -100% to +100%.
struct RouteAmountQuantity : rack::Quantity {
    float amount = 0;

    float getValue() override { return amount; }
    void setValue(float value) override { amount = std::clamp(value, -1.f, 1.f); }
    float getMinValue() override { return -1; }
    float getMaxValue() override { return 1; }
    float getDefaultValue() override { return 0.5f; } // what mapping gives a setting
    std::string getLabel() override { return "Amount"; }
    std::string getDisplayValueString() override { return rack::string::f("%+.0f%%", double(amount) * 100); }
};

/// That amount in the Moves menu: one undo step on release; a double-click puts it back to +50%.
struct RouteAmountSlider : rack::ui::Slider {
    EditorContext& ctx;
    ModulatorId id;
    int index;
    RouteAmountQuantity value;

    RouteAmountSlider(EditorContext& ctx, ModulatorId id, int index) : ctx(ctx), id(id), index(index) {
        TesseraModule* m = ctx.module();
        const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
        if (mod && size_t(index) < mod->routes.size())
            value.amount = mod->routes[size_t(index)].amount;
        quantity = &value;
        box.size.x = 200;
    }
    /// Stores the amount shown, if it changed.
    void commit() {
        TesseraModule* m = ctx.module();
        const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
        if (mod && size_t(index) < mod->routes.size() && mod->routes[size_t(index)].amount != value.amount)
            m->perform(setRouteAmount(m->song(), id, index, value.amount));
    }
    void onDragEnd(const DragEndEvent& e) override {
        Slider::onDragEnd(e);
        commit();
    }
    void onDoubleClick(const DoubleClickEvent& e) override {
        Slider::onDoubleClick(e);
        commit();
    }
};

/// Whether a point holds until the next one (drawn as a square) rather than going straight or curved to it.
bool isStep(const AutoPoint& p) { return p.curve == CurveType::Hold; }

/// Dragging a point, or an end of the segment, or the whole segment. One undo step on release.
class CurveDrag : public DragGesture {
  public:
    enum class Mode { Point, SegmentStart, SegmentEnd, Segment };
    CurveDrag(CurveView& view, CurveDrawing drawing, Mode mode, int index, double grabbed)
        : view(view), drawing(std::move(drawing)), start(this->drawing), mode(mode), index(index), grabbed(grabbed) {
        view.preview = this->drawing;
    }
    void update(Vec pos, Modifiers mods) override {
        double snap = mods.alt ? 1 : view.snap();
        double t = view.tAt(pos.x);
        auto snapped = [&](double v) { return snapPosition(v, snap); };
        Tick shortest = std::max<Tick>(Tick(std::llround(snap)), kPpq / 4);
        switch (mode) {
        case Mode::Point: {
            // The grabbed point follows the mouse; the other picked points move by as much. Each stays between the
            // points that aren't moving, so dragging never reorders the curve.
            const std::vector<AutoPoint>& from = start.points;
            const AutoPoint& grab = from[size_t(index)];
            Tick dt = snapped(t) - grab.t;
            for (size_t i : view.picked) {
                if (i >= from.size())
                    continue;
                Tick lo = 0, hi = kMaxCurveLength;
                for (size_t j = i; j-- > 0;)
                    if (!view.isPicked(j)) {
                        lo = from[j].t;
                        break;
                    }
                for (size_t j = i + 1; j < from.size(); j++)
                    if (!view.isPicked(j)) {
                        hi = from[j].t;
                        break;
                    }
                dt = std::clamp(dt, lo - from[i].t, hi - from[i].t);
            }
            float dv = view.valueAt(pos.y, true) - grab.value;
            auto [low, high] = view.reachable();
            for (size_t i : view.picked) {
                if (i >= from.size())
                    continue;
                drawing.points[i].t = from[i].t + dt;
                float v = std::clamp(from[i].value + dv, low, high);
                drawing.points[i].value = mods.alt ? v : view.heard(v);
            }
            break;
        }
        case Mode::SegmentStart:
            drawing.segmentStart = std::clamp(snapped(t), Tick(0), start.segmentEnd - shortest);
            break;
        case Mode::SegmentEnd:
            // Past the drawing's end the drawing grows with it, so the segment is never stuck at the length.
            drawing.segmentEnd = std::clamp(snapped(t), start.segmentStart + shortest, kMaxCurveLength);
            drawing.length = std::max(start.length, drawing.segmentEnd);
            break;
        case Mode::Segment: {
            Tick span = start.segmentEnd - start.segmentStart;
            Tick from = std::clamp(start.segmentStart + snapped(t - grabbed), Tick(0), kMaxCurveLength - span);
            drawing.segmentStart = from;
            drawing.segmentEnd = from + span;
            drawing.length = std::max(start.length, drawing.segmentEnd);
            break;
        }
        }
        view.preview = drawing;
        moved = true;
    }
    void commit() override {
        view.preview.reset();
        if (moved || fresh)
            view.commit(drawing);
    }
    void cancel() override { view.preview.reset(); }
    std::string readout() const override {
        if (mode == Mode::Point)
            return view.format(drawing.points[size_t(index)].value);
        return "Plays " + view.lengthLabel(drawing.segmentEnd - drawing.segmentStart) + ", from " +
               timeline::positionText(double(drawing.segmentStart),
                                      view.module() ? view.module()->song().timeSig : TimeSig());
    }
    CursorShape cursor() const override { return mode == Mode::Point ? CursorShape::Move : CursorShape::ResizeH; }
    bool autoScrollX() const override { return true; }
    bool fresh = false;

  private:
    CurveView& view;
    CurveDrawing drawing;
    CurveDrawing start;
    Mode mode;
    int index;
    double grabbed; // Segment: where in the drawing the press was
    bool moved = false;
};

/// A drag from empty space: picks the points inside the box (Shift adds to the picked ones).
class CurvePick : public DragGesture {
  public:
    CurvePick(CurveView& view, Vec press, bool add)
        : view(view), press(press), current(press), before(add ? view.picked : std::vector<size_t>{}),
          points(view.shown().points) {}
    void update(Vec pos, Modifiers mods) override {
        current = pos;
        float x0 = std::min(press.x, pos.x), x1 = std::max(press.x, pos.x);
        float y0 = std::min(press.y, pos.y), y1 = std::max(press.y, pos.y);
        std::vector<size_t> picked = before;
        for (size_t i = 0; i < points.size(); i++) {
            float x = view.xOf(double(points[i].t)), y = view.yOf(points[i].value);
            if (x >= x0 - 2 && x <= x1 + 2 && y >= y0 - 2 && y <= y1 + 2)
                picked.push_back(i);
        }
        std::sort(picked.begin(), picked.end());
        picked.erase(std::unique(picked.begin(), picked.end()), picked.end());
        view.picked = picked;
    }
    void cancel() override { view.picked = before; }
    void drawOverlay(NVGcontext* vg) override {
        const theme::Palette& c = theme::colors();
        nvgBeginPath(vg);
        nvgRect(vg, std::min(press.x, current.x), std::min(press.y, current.y), std::fabs(current.x - press.x),
                std::fabs(current.y - press.y));
        nvgFillColor(vg, nvgTransRGBAf(c.select, 0.15f));
        nvgFill(vg);
        nvgStrokeColor(vg, c.select);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }

  private:
    CurveView& view;
    Vec press, current;
    std::vector<size_t> before;
    std::vector<AutoPoint> points;
};

} // namespace

/// The curve toolbox's gestures and handles on the modulator's drawing. Values are the drawing's own (0.5: the knob
/// as set), times are ticks into the drawing.
class CurveView::Canvas : public CurveCanvas {
  public:
    Canvas(EditorContext& ctx, CurveView& view) : CurveCanvas(ctx), view(view) {}
    curveEdits::Points points() override { return view.shown().points; }
    void preview(std::optional<curveEdits::Points> p) override {
        if (!p) {
            view.preview.reset();
            return;
        }
        CurveDrawing d = view.shown();
        d.points = *p;
        view.preview = d;
    }
    void commit(const curveEdits::Points& p, const std::string& name) override {
        CurveDrawing d = view.shown();
        d.points = p;
        view.commit(d, name);
    }
    float xOf(double t) override { return view.xOf(t); }
    double tickAt(float x) override { return view.tAt(x); }
    float yOf(float value) override { return view.yOf(value); }
    float valueAt(float y, bool free) override { return view.valueAt(y, free); }
    Rect area() override {
        return Rect(view.left, kHead + kBar, view.box.size.x - view.left, view.box.size.y - kHead - kBar);
    }
    float rest() override { return 0.5f; }
    double snap() override { return view.snap(); }
    curveEdits::Part bounds() override { return {0, kMaxCurveLength}; }
    std::string deltaText(float delta) override { return view.deltaText(delta); }
    std::string noun() override { return "curve"; }
    std::string restText() override { return "the knob as set"; }
    bool stepped() override { return view.stepped(); }
    float startDepth() override { return std::max(0.02f, (view.high - view.low) / 4); }
    LiveCurveShape tag(const curveEdits::LiveShape& shape) override {
        LiveCurveShape live;
        live.shape = shape;
        if (const Modulator* mod = view.modulator())
            live.modulator = mod->id;
        return live;
    }
    bool owns(const LiveCurveShape& live) override {
        const Modulator* mod = view.modulator();
        return mod && live.modulator == mod->id;
    }
    autoEdits::Selection pickedPoints() override { return {view.picked.begin(), view.picked.end()}; }
    void setPickedPoints(autoEdits::Selection points) override { view.picked.assign(points.begin(), points.end()); }

  private:
    CurveView& view;
};

CurveView::CurveView(EditorContext& ctx, PianoRollView& owner)
    : InteractiveView(ctx), owner(owner), canvas(std::make_unique<Canvas>(ctx, *this)) {
    Canvas* cv = canvas.get();
    EditorContext* c = &ctx;
    CurveToolboxHost host; // no back button: this pane is always a curve editor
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
    addChild(tools);
}

CurveView::~CurveView() = default;

const Modulator* CurveView::modulator(ModulatorPlace* place) {
    TesseraModule* m = ctx.module();
    if (!m || !ctx.state().curveModulator)
        return nullptr;
    const Modulator* mod = findModulator(m->song(), ModulatorId(ctx.state().curveModulator), place);
    return mod && mod->type == ModulatorType::Curve ? mod : nullptr;
}

ParamRef CurveView::target() {
    if (const Modulator* mod = modulator()) {
        int r = mods::drawnRoute(*mod);
        return r >= 0 ? mod->routes[size_t(r)].target : ParamRef();
    }
    return ParamRef();
}

const devices::ParamInfo* CurveView::targetInfo(float* base, float* amount) {
    TesseraModule* m = ctx.module();
    ParamRef ref = target();
    if (!m || !ref.valid())
        return nullptr;
    const float* value = findParam(m->song(), ref);
    const devices::ParamInfo* info = deviceActions::infoOf(m->song(), ref);
    if (!value || !info)
        return nullptr;
    if (base)
        *base = *value;
    if (amount) {
        *amount = 1;
        if (const Modulator* mod = modulator())
            if (int r = mods::drawnRoute(*mod); r >= 0)
                *amount = mod->routes[size_t(r)].amount;
    }
    return info;
}

bool CurveView::stepped() {
    float amount = 1;
    const devices::ParamInfo* info = targetInfo(nullptr, &amount);
    return info && discrete(*info) && std::fabs(amount) > 1e-4f;
}

bool CurveView::hasCurve() { return modulator() != nullptr; }

std::string CurveView::title() {
    const Modulator* mod = modulator();
    return mod ? mod->name : "Curve";
}

double CurveView::spanStart() {
    const Clip* c = owner.clip();
    const Track* t = owner.track();
    if (!c || !t)
        return 0;
    return double(clipSpan(*c, t->type == TrackType::Drum ? &t->drumLanes : nullptr).start);
}

CurveDrawing CurveView::shown() {
    if (preview)
        return *preview;
    if (const Modulator* mod = modulator())
        return {mod->length, mod->points, mod->segmentStart, mod->segmentEnd};
    return {};
}

void CurveView::commit(CurveDrawing drawing, const std::string& name) {
    TesseraModule* m = ctx.module();
    if (const Modulator* mod = m ? modulator() : nullptr)
        m->perform(setCurve(m->song(), mod->id, std::move(drawing), name));
}

float CurveView::xOf(double t) { return left + float(time.tickToX(t)); }

double CurveView::tAt(float x) { return time.xToTick(x - left); }

float CurveView::yOf(float value) const {
    float top = kHead + kBar + kPad, bottom = std::max(top + 1, box.size.y - kPad);
    return bottom - (value - low) / std::max(1e-6f, high - low) * (bottom - top);
}

std::pair<float, float> CurveView::reachable() {
    float base = 0, amount = 1;
    if (!targetInfo(&base, &amount) || std::fabs(amount) < 1e-4f)
        return {0, 1};
    // The setting reads base + amount * (2v - 1), kept in 0..1.
    float a = 0.5f - base / (2 * amount), b = 0.5f + (1 - base) / (2 * amount);
    if (a > b)
        std::swap(a, b);
    return {std::clamp(a, 0.f, 1.f), std::clamp(b, 0.f, 1.f)};
}

std::vector<float> CurveView::rowValues() {
    float base = 0, amount = 1;
    const devices::ParamInfo* info = targetInfo(&base, &amount);
    std::vector<float> rows;
    if (!info || !discrete(*info) || std::fabs(amount) < 1e-4f)
        return rows;
    for (float d : stepsOf(*info)) {
        float v = ((devices::normalize(*info, d) - base) / amount + 1) / 2;
        if (v >= -1e-4f && v <= 1 + 1e-4f)
            rows.push_back(std::clamp(v, 0.f, 1.f));
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

float CurveView::heard(float v) {
    float base = 0, amount = 1;
    const devices::ParamInfo* info = targetInfo(&base, &amount);
    if (!info || !discrete(*info) || std::fabs(amount) < 1e-4f)
        return v;
    float n = std::clamp(base + amount * (2 * v - 1), 0.f, 1.f);
    float snapped = devices::normalize(*info, std::round(devices::display(*info, n)));
    return std::clamp(((snapped - base) / amount + 1) / 2, 0.f, 1.f);
}

float CurveView::valueAt(float y, bool free) {
    float top = kHead + kBar + kPad, bottom = std::max(top + 1, box.size.y - kPad);
    float v = low + (bottom - y) / std::max(1.f, bottom - top) * (high - low);
    auto [a, b] = reachable();
    v = std::clamp(v, a, b);
    return free ? v : heard(v);
}

std::string CurveView::format(float v) {
    float base = 0, amount = 1;
    const devices::ParamInfo* info = targetInfo(&base, &amount);
    if (!info)
        return std::to_string(int(std::lround(v * 100))) + "%";
    return devices::format(*info, std::clamp(base + amount * (2 * v - 1), 0.f, 1.f));
}

double CurveView::snap() { return std::clamp<double>(owner.snapStep(), 1, kPpq); }

CurveType CurveView::kindAt(const std::vector<AutoPoint>& points, Tick t) {
    return curveEdits::kindAt(points, t, stepped() ? CurveType::Hold : ctx.state().pointKind);
}

std::string CurveView::deltaText(float delta) {
    float base = 0, amount = 1;
    const devices::ParamInfo* info = targetInfo(&base, &amount);
    char text[48];
    using K = devices::ParamInfo::Kind;
    // The setting reads base + amount * (2v - 1): a change of `delta` moves it by 2 * amount * delta of its range.
    if (info && (info->kind == K::Number || info->kind == K::Integer)) {
        float change = 2 * amount * delta * (info->max - info->min);
        const char* unit = info->unit ? info->unit : "";
        snprintf(text, sizeof(text), info->kind == K::Integer ? "%+.0f%s%s" : "%+.2f%s%s", double(change),
                 *unit ? " " : "", unit);
        return text;
    }
    snprintf(text, sizeof(text), "%+.0f%%", double(2 * amount * delta) * 100);
    return text;
}

int CurveView::pointAt(Vec pos) {
    CurveDrawing d = shown();
    auto at = [&](size_t i) { return Vec(xOf(double(d.points[i].t)), yOf(d.points[i].value)); };
    for (size_t i = 0; i < d.points.size(); i++) {
        Vec p = at(i);
        double reach = kHit;
        if (size_t next = pos.x < p.x ? i - 1 : i + 1; next < d.points.size()) // i - 1 wraps past the end at the first
            reach = pointReach(kHit, at(next).minus(p).norm());
        if (std::fabs(p.x - pos.x) <= reach && std::fabs(p.y - pos.y) <= reach)
            return int(i);
    }
    return -1;
}

void CurveView::fit() {
    CurveDrawing d = shown();
    // Across: the piano roll's zoom, with the segment's start under the clip's start, as it plays.
    time.setZoom(owner.viewport.time.pxPerTick(), 0);
    time.scrollTo(double(d.segmentStart) + owner.viewport.time.left() - spanStart());
    // Up and down: about seven rows either side of the knob as set, or the whole range it can reach.
    auto [a, b] = reachable();
    low = a;
    high = b;
    std::vector<float> rows = rowValues();
    if (rows.size() > size_t(2 * kRowsEachWay + 1)) {
        int middle = int(std::min_element(rows.begin(), rows.end(),
                                          [](float x, float y) { return std::fabs(x - 0.5f) < std::fabs(y - 0.5f); }) -
                         rows.begin());
        int first = std::clamp(middle - kRowsEachWay, 0, int(rows.size()) - (2 * kRowsEachWay + 1));
        float half = (rows[1] - rows[0]) / 2;
        low = rows[size_t(first)] - half;
        high = rows[size_t(first + 2 * kRowsEachWay)] + half;
    } else if (rows.size() > 1) {
        float half = (rows[1] - rows[0]) / 2;
        low = rows.front() - half;
        high = rows.back() + half;
    }
}

void CurveView::fitAll() {
    CurveDrawing d = shown();
    time.showRange(0, double(d.length));
}

void CurveView::zoomValues(float y, float factor) {
    auto [a, b] = reachable();
    std::vector<float> rows = rowValues();
    float half = rows.size() > 1 ? (rows[1] - rows[0]) / 2 : 0;
    float lo = a - half, hi = b + half;
    float smallest = rows.size() > 1 ? 6 * half : 0.02f; // three rows, or 2% of the range
    float at = valueAt(y, true);
    float span = std::clamp((high - low) / factor, smallest, hi - lo);
    float k = (at - low) / std::max(1e-6f, high - low);
    low = at - k * span;
    high = low + span;
    if (low < lo) {
        high += lo - low;
        low = lo;
    }
    if (high > hi) {
        low -= high - hi;
        high = hi;
    }
}

void CurveView::scrollValues(float dy) {
    auto [a, b] = reachable();
    std::vector<float> rows = rowValues();
    float half = rows.size() > 1 ? (rows[1] - rows[0]) / 2 : 0;
    float lo = a - half, hi = b + half;
    float body = std::max(1.f, box.size.y - kHead - kBar - 2 * kPad);
    float shift = dy / body * (high - low);
    shift = std::clamp(shift, lo - low, hi - high);
    low += shift;
    high += shift;
}

void CurveView::step() {
    CurveDrawing d = shown();
    double width = std::max(1.f, box.size.x - left);
    time.setViewWidth(width);
    time.setZoomLimits(width / (double(kMaxCurveLength) * 1.1), width / double(kPpq / 4));
    time.setContentEnd(double(std::max(d.length, d.segmentEnd)) * 1.1 + double(ticksPerBar(owner.timeSig())));
    // A different curve opens lined up under the notes.
    uint64_t id = modulator() ? modulator()->id.value : 0;
    size_t count = d.points.size();
    picked.erase(std::remove_if(picked.begin(), picked.end(), [count](size_t i) { return i >= count; }), picked.end());
    tools->visible = hasCurve();
    if (tools->visible)
        layoutTools();
    if (hasCurve() && visible && (!fitted || id != fittedModulator)) {
        if (fitted && id != fittedModulator && fittedModulator != 0) {
            picked.clear();
            ctx.state().canvasPart = curveEdits::Part();
        }
        // A curve already open in the other editor stays where it was; a new one lines up under the notes.
        if (ctx.module() && id != 0 && ctx.state().curveTimeFor == id && ctx.state().curveTime.pxPerTick > 0)
            time.restore(ctx.state().curveTime);
        else
            fit();
        fitted = true;
        fittedModulator = id;
    }
    if (ctx.module() && visible && id != 0) {
        EditorState& state = ctx.state();
        if (ctx.drivesView()) {
            state.curveTime = time.state();
            state.curveTimeFor = id;
        } else if (state.curveTimeFor == id && state.curveTime.pxPerTick > 0) {
            time.restore(state.curveTime);
        }
    }
    InteractiveView::step();
}

double CurveView::sinceClipStart() {
    TesseraModule* m = ctx.module();
    ModulatorPlace place;
    const Modulator* mod = modulator(&place);
    if (!m || !m->playing())
        return NAN;
    double song = m->playheadTicks();
    if (mod && place.level == ModLevel::Song)
        return song;
    const Track* track = m->song().findTrack(mod ? place.track : owner.track() ? owner.track()->id : TrackId());
    if (!track)
        return NAN;
    LauncherStatus status = m->launcherStatus(track->id);
    if (status.playing >= 0 && std::isfinite(status.elapsed))
        return status.elapsed;
    if (status.onTimeline)
        if (const ArrangerClip* a = instanceAt(*track, Tick(song)); a && !a->muted)
            return song - double(a->position);
    return NAN;
}

std::unique_ptr<DragGesture> CurveView::startGesture(Vec pos, int button, Modifiers mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT || !hasCurve())
        return nullptr;
    CurveDrawing d = shown();
    if (pos.y < kHead) // the header's buttons act on click
        return nullptr;
    if (pos.y < kHead + kBar) {
        float x0 = xOf(double(d.segmentStart)), x1 = xOf(double(d.segmentEnd));
        if (pos.y < kHead + kRulerLabels)
            return nullptr;
        if (std::fabs(pos.x - x0) <= kGripHit)
            return std::make_unique<CurveDrag>(*this, d, CurveDrag::Mode::SegmentStart, -1, 0);
        if (std::fabs(pos.x - x1) <= kGripHit)
            return std::make_unique<CurveDrag>(*this, d, CurveDrag::Mode::SegmentEnd, -1, 0);
        if (pos.x > x0 && pos.x < x1)
            return std::make_unique<CurveDrag>(*this, d, CurveDrag::Mode::Segment, -1, tAt(pos.x));
        return nullptr;
    }
    if (pos.x < left) // the row labels
        return nullptr;
    // A live shape, an armed one and the part's Scale chip take presses first, as on every curve.
    bool handled = false;
    if (std::unique_ptr<DragGesture> g = canvas->handleGesture(pos, mods, handled))
        return g;
    if (handled)
        return nullptr;
    Tool tool = ctx.state().tool;
    int index = tool == Tool::Erase ? -1 : pointAt(pos);
    if (index >= 0) {
        CurveView* view = this;
        return canvas->pointPress(size_t(index), pos, mods, [&] {
            return std::make_unique<CurveDrag>(*view, d, CurveDrag::Mode::Point, index, 0);
        });
    }
    // Select on empty space: Shift+drag picks the points in a box, as on lanes.
    if (tool != Tool::Draw && tool != Tool::Paint && tool != Tool::Erase && mods.shift)
        return std::make_unique<CurvePick>(*this, pos, true);
    // Otherwise the toolbox's tools: Draw strokes, Line, Erase, and Select's drag across to pick a part. A Select
    // click adds a point (and picks it).
    CurveView* view = this;
    bool alt = mods.alt;
    std::function<void()> add = [view, pos, alt] { view->addPointAt(pos, alt); };
    return canvas->toolGesture(pos, mods, add);
}

bool CurveView::handleAction(Action action) {
    if (!hasCurve())
        return false;
    if (runCurveShortcut(ctx, tools->actions(), action))
        return true;
    bool part = !ctx.state().canvasPart.empty();
    switch (action) {
    case Action::Delete:
        if (part)
            canvas->change(curveEdits::Change::Clear);
        else
            deletePicked();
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
    default:
        return false;
    }
}

void CurveView::deletePicked() {
    if (picked.empty() || !modulator())
        return;
    CurveDrawing d = shown();
    // From the last back, so the indices still to go stay right.
    for (auto it = picked.rbegin(); it != picked.rend(); ++it)
        if (*it < d.points.size())
            d.points.erase(d.points.begin() + std::ptrdiff_t(*it));
    picked.clear();
    commit(d);
}

void CurveView::addPointAt(Vec pos, bool free) {
    CurveDrawing now = shown();
    double t = tAt(pos.x);
    if (t < 0 || t > double(kMaxCurveLength))
        return;
    Tick at = std::clamp<Tick>(free ? Tick(std::llround(t)) : snapPosition(t, snap()), 0, kMaxCurveLength);
    // Between two points closer than the grid the snapped place is taken: the new point goes where the click was.
    if (std::any_of(now.points.begin(), now.points.end(), [at](const AutoPoint& p) { return p.t == at; }))
        at = std::clamp<Tick>(Tick(std::llround(t)), 0, kMaxCurveLength);
    // The first point keeps the setting where it is: the curve starts from no change.
    if (now.points.empty() && at > 0)
        now.points.push_back({0, 0.5f, kindAt(now.points, 0), 0});
    AutoPoint pt{at, valueAt(pos.y, free), kindAt(now.points, at), 0};
    auto it = std::upper_bound(now.points.begin(), now.points.end(), pt.t,
                               [](Tick v, const AutoPoint& q) { return v < q.t; });
    size_t index = size_t(it - now.points.begin());
    now.points.insert(it, pt);
    picked = {index};
    commit(now);
    markPointAdded();
}

void CurveView::doubleClick(Vec pos, Modifiers mods) {
    if (pos.y >= kHead && pos.y < kHead + kBar) {
        fitAll();
        return;
    }
    if (!modulator() || pos.y < kHead + kBar || pos.x < left || pointJustAdded() || !canvas->takesPoint(pos))
        return;
    int index = pointAt(pos);
    if (index < 0) {
        addPointAt(pos, mods.alt);
        return;
    }
    CurveDrawing d = shown();
    d.points.erase(d.points.begin() + index);
    picked.clear();
    commit(d);
}

void CurveView::click(Vec pos, int button, Modifiers mods) {
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        int index = pos.y >= kHead + kBar ? pointAt(pos) : -1;
        if (index >= 0 && modulator())
            openPointMenu(index);
        else
            openMenu();
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    for (const HeaderPart& part : headerParts()) {
        if (!part.rect.contains(pos))
            continue;
        switch (part.kind) {
        case HeaderPart::Kind::Length:
            openLengthMenu();
            break;
        case HeaderPart::Kind::Close:
            // Back to the note lane shown before the curve.
            ctx.state().lowerLane = 0;
            break;
        case HeaderPart::Kind::Remove:
            if (const Modulator* mod = modulator())
                if (TesseraModule* m = ctx.module())
                    m->perform(removeModulator(m->song(), mod->id));
            break;
        case HeaderPart::Kind::Moves:
            openMovesMenu();
            break;
        }
        return;
    }
}

void CurveView::autoScroll(double dx, double dy) { time.scrollByPx(dx); }

void CurveView::wheel(Vec pos, Vec delta, Modifiers mods) {
    ctx.touchNavigation();
    if (mods.ctrl)
        time.zoomAt(pos.x - left, wheelZoomFactor(delta.y));
    else if (mods.alt)
        zoomValues(pos.y, float(wheelZoomFactor(delta.y)));
    else if (mods.shift || std::fabs(delta.x) > std::fabs(delta.y))
        time.scrollByPx(-(delta.y + delta.x));
    else
        scrollValues(delta.y);
}

std::vector<CurveView::HeaderPart> CurveView::headerParts() {
    std::vector<HeaderPart> parts;
    float y = 3, h = kHead - 6;
    float x = left + kPad + 44; // "Length"
    parts.push_back({HeaderPart::Kind::Length, Rect(x, y, 70, h)});
    parts.push_back({HeaderPart::Kind::Close, Rect(box.size.x - kPad - 20, y, 20, h)});
    float right = box.size.x - kPad - 20 - 6;
    if (modulator()) {
        parts.push_back({HeaderPart::Kind::Remove, Rect(right - 112, y, 112, h)});
        right -= 112 + 6;
    }
    // What it moves, where there is room after the toolbox.
    float toolsEnd = tools->box.pos.x + tools->usedWidth();
    float moves = std::min(220.f, right - toolsEnd - 12);
    if (moves >= 90)
        parts.push_back({HeaderPart::Kind::Moves, Rect(right - moves, y, moves, h)});
    return parts;
}

void CurveView::layoutTools() {
    float x = left + kPad + 44 + 70 + 14;
    float right = box.size.x - kPad - 20 - 6 - (modulator() ? 118 : 0);
    // Moves keeps at least its smallest width; the toolbox folds groups into its "more" button before that.
    float width = std::max(kHead - 6, right - x - 102);
    tools->box.pos = Vec(x, 3);
    tools->layout(width, kHead - 6);
}

void CurveView::setLength(Tick length) {
    CurveDrawing d = shown();
    // A segment playing the whole drawing keeps doing so; any other stays where it is (cut to fit).
    bool whole = d.segmentStart == 0 && d.segmentEnd == d.length;
    d.length = length;
    if (whole)
        d.segmentEnd = length;
    commit(d);
}

std::string CurveView::lengthLabel(Tick length) {
    auto plural = [](Tick n, const char* one, const char* many) {
        return std::to_string(n) + " " + (n == 1 ? one : many);
    };
    Tick bar = ticksPerBar(owner.timeSig());
    if (bar > 0 && length % bar == 0)
        return plural(length / bar, "bar", "bars");
    if (length % kPpq == 0)
        return plural(length / kPpq, "beat", "beats");
    return plural(std::max<Tick>(1, length / (kPpq / 4)), "sixteenth", "sixteenths");
}

void CurveView::openLengthMenu() {
    CurveView* view = this;
    Tick bar = std::max<Tick>(1, ticksPerBar(owner.timeSig()));
    Tick now = shown().length;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Drawing length"));
    for (int bars : {1, 2, 4, 8, 16, 32, 64, 128, 256}) {
        Tick length = std::min<Tick>(kMaxCurveLength, Tick(bars) * bar);
        menu->addChild(menus::check(
            lengthLabel(length), "", [=] { return now == length; }, [view, length] { view->setLength(length); }));
    }
    menu->addChild(menus::hint("The segment on the ruler sets the part that plays"));
}

ShapeSpot CurveView::wholeSpot() {
    return {"whole curve", [this] { ctx.state().canvasPart = curveEdits::Part{0, shown().length}; }};
}

void CurveView::openPointMenu(int index) {
    CurveView* view = this;
    CurveDrawing d = shown();
    if (index < 0 || index >= int(d.points.size()))
        return;
    CurveType kind = d.points[size_t(index)].curve;
    // On a picked point it acts on every picked point, as the toolbox's point kinds do.
    if (!isPicked(size_t(index))) {
        picked = {size_t(index)};
        ctx.state().canvasPart = curveEdits::Part();
    }
    auto setKind = [view](curveEdits::Change kind) { view->canvas->change(kind); };
    rack::ui::Menu* menu = menus::open();
    std::string value = picked.size() > 1 ? std::to_string(picked.size()) + " points"
                                          : "point at " + format(d.points[size_t(index)].value);
    menu->addChild(menus::label(title() + " \u00b7 " + value));
    menu->addChild(menus::check(
        icons::kHold, "Hold", "until the next point", [kind] { return kind == CurveType::Hold; },
        [setKind] { setKind(curveEdits::Change::Hold); }));
    menu->addChild(menus::check(
        icons::kStraight, "Straight", "to the next point", [kind] { return kind == CurveType::Linear; },
        [setKind] { setKind(curveEdits::Change::Straight); }));
    menu->addChild(menus::check(
        icons::kCurved, "Curved", "easing into the next point", [kind] { return kind == CurveType::SCurve; },
        [setKind] { setKind(curveEdits::Change::Curved); }));
    menu->addChild(menus::separator());
    bool several = picked.size() > 1;
    menu->addChild(menus::item(icons::kDelete, several ? "Delete points" : "Delete point",
                               several ? shortcutLabel(Action::Delete) : "double-click",
                               [view] { view->deletePicked(); }));
    CurveMenu about;
    about.spot = wholeSpot();
    about.forPoint = true;
    appendCurveTools(menu, ctx, tools->actions(), about);
}

std::string CurveView::movesText() {
    TesseraModule* m = ctx.module();
    if (!m)
        return "";
    const Modulator* mod = modulator();
    if (!mod)
        return title();
    int drawn = mods::drawnRoute(*mod);
    if (drawn < 0)
        return mod->routes.empty() ? "nothing yet" : deviceActions::targetName(m->song(), mod->routes.front());
    std::string text = deviceActions::targetName(m->song(), mod->routes[size_t(drawn)]);
    if (mod->routes.size() > 1)
        text += " +" + std::to_string(mod->routes.size() - 1);
    return text;
}

void CurveView::openMovesMenu() {
    TesseraModule* m = ctx.module();
    const Modulator* mod = modulator();
    if (!m || !mod)
        return;
    EditorContext* c = &ctx;
    ModulatorId id = mod->id;
    int drawn = mods::drawnRoute(*mod);
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(mod->name + " moves"));
    if (mod->routes.empty())
        menu->addChild(menus::hint("No targets"));
    for (size_t r = 0; r < mod->routes.size(); r++) {
        std::string amount;
        if (int(r) == drawn) {
            amount = "as drawn";
        } else {
            char text[16];
            snprintf(text, sizeof(text), "%+.0f%%", double(mod->routes[r].amount) * 100);
            amount = text;
        }
        int index = int(r);
        bool asDrawn = int(r) == drawn;
        menu->addChild(menus::submenu(deviceActions::targetName(m->song(), mod->routes[r]), amount,
                                      [c, id, index, asDrawn](rack::ui::Menu* sub) {
                                          if (!asDrawn) {
                                              sub->addChild(new RouteAmountSlider(*c, id, index));
                                              sub->addChild(menus::separator());
                                          }
                                          sub->addChild(menus::item(icons::kDelete, "Remove", "", [c, id, index] {
                                              if (TesseraModule* mm = c->module())
                                                  mm->perform(removeRoute(mm->song(), id, index));
                                          }));
                                      }));
    }
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kTurnKnob, "Map to settings", "", [c, id] {
        c->mappingModulator = id.value;
        c->state().openModulator = 0;
    }));
    menu->addChild(menus::item(icons::kJack, "CV out…", "", [c, id] { deviceActions::openCvOutMenu(*c, id); }));
}

void CurveView::openMenu() {
    if (!hasCurve())
        return;
    EditorContext* c = &ctx;
    CurveView* view = this;
    rack::ui::Menu* menu = menus::open();
    if (modulator()) {
        CurveMenu about;
        about.name = title();
        about.spot = wholeSpot();
        appendCurveTitle(menu, tools->actions(), about);
        appendCurveTools(menu, ctx, tools->actions(), about);
    } else {
        menu->addChild(menus::label(title()));
    }
    menu->addChild(menus::item(icons::kFullSize, "Fit the drawing", "", [view] { view->fitAll(); }));
    menu->addChild(menus::item(icons::kPosition, "Align with the notes", "", [view] { view->fit(); }));
    if (const Modulator* mod = modulator()) {
        ModulatorId id = mod->id;
        menu->addChild(menus::item(icons::kDelete, "Delete modulator", "", [c, id] {
            if (TesseraModule* m = c->module())
                m->perform(removeModulator(m->song(), id));
        }));
    }
}

CursorShape CurveView::hoverCursor(Vec pos, Modifiers mods) {
    if (!hasCurve())
        return CursorShape::Arrow;
    if (pos.y < kHead) {
        for (const HeaderPart& part : headerParts())
            if (part.rect.contains(pos))
                return CursorShape::Hand;
        return CursorShape::Arrow;
    }
    if (pos.y < kHead + kBar) {
        CurveDrawing d = shown();
        float x0 = xOf(double(d.segmentStart)), x1 = xOf(double(d.segmentEnd));
        if (pos.y < kHead + kRulerLabels)
            return CursorShape::Arrow;
        if (std::fabs(pos.x - x0) <= kGripHit || std::fabs(pos.x - x1) <= kGripHit)
            return CursorShape::ResizeH;
        return pos.x > x0 && pos.x < x1 ? CursorShape::Move : CursorShape::Arrow;
    }
    if (pos.x < left)
        return CursorShape::Arrow;
    int point = pointAt(pos);
    return canvas->cursorAt(pos, point >= 0 ? std::optional<size_t>(size_t(point)) : std::nullopt,
                            CursorShape::AddPoint);
}

void CurveView::drawHeader(NVGcontext* vg, NVGcolor color) {
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, left, 0, box.size.x - left, kHead);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);
    draw::TextStyle label{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle choice{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.text1,
                           NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    for (const HeaderPart& part : headerParts()) {
        Rect r = part.rect;
        switch (part.kind) {
        case HeaderPart::Kind::Length: {
            draw::text(vg, label, r.pos.x - 40, r.getCenter().y, "Length");
            draw::roundedRect(vg, r, 3, c.bg2);
            draw::TextStyle value = choice;
            value.color = color;
            value.align = NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE;
            draw::text(vg, value, r.pos.x + 7, r.getCenter().y, lengthLabel(shown().length));
            // A small arrow: it opens a list.
            float ax = r.getRight() - 9, ay = r.getCenter().y;
            nvgBeginPath(vg);
            nvgMoveTo(vg, ax - 3, ay - 1.5f);
            nvgLineTo(vg, ax + 3, ay - 1.5f);
            nvgLineTo(vg, ax, ay + 2);
            nvgClosePath(vg);
            nvgFillColor(vg, c.text1);
            nvgFill(vg);
            break;
        }
        case HeaderPart::Kind::Close: {
            Vec m = r.getCenter();
            nvgBeginPath(vg);
            nvgMoveTo(vg, m.x - 4, m.y - 4);
            nvgLineTo(vg, m.x + 4, m.y + 4);
            nvgMoveTo(vg, m.x + 4, m.y - 4);
            nvgLineTo(vg, m.x - 4, m.y + 4);
            nvgStrokeColor(vg, c.text1);
            nvgStrokeWidth(vg, 1.4f);
            nvgStroke(vg);
            break;
        }
        case HeaderPart::Kind::Remove:
            draw::roundedRectStroke(vg, r, 3, c.line2, 1);
            choice.color = c.text1;
            draw::text(vg, choice, r.getCenter().x, r.getCenter().y, "Delete modulator");
            break;
        case HeaderPart::Kind::Moves: {
            draw::roundedRect(vg, r, 3, c.bg2);
            draw::TextStyle what = choice;
            what.color = color;
            what.align = NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE;
            draw::text(vg, label, r.pos.x + 7, r.getCenter().y, "Moves");
            float lx = r.pos.x + 7 + draw::textWidth(vg, label, "Moves") + 6;
            draw::text(vg, what, lx, r.getCenter().y,
                       draw::ellipsize(vg, what, movesText(), std::max(10.f, r.getRight() - 16 - lx)));
            float ax = r.getRight() - 9, ay = r.getCenter().y;
            nvgBeginPath(vg);
            nvgMoveTo(vg, ax - 3, ay - 1.5f);
            nvgLineTo(vg, ax + 3, ay - 1.5f);
            nvgLineTo(vg, ax, ay + 2);
            nvgClosePath(vg);
            nvgFillColor(vg, c.text1);
            nvgFill(vg);
            break;
        }
        }
    }
}

void CurveView::drawRuler(NVGcontext* vg, NVGcolor color, const CurveDrawing& d) {
    const theme::Palette& c = theme::colors();
    TimeSig ts = owner.timeSig();
    nvgBeginPath(vg);
    nvgRect(vg, left, kHead, box.size.x - left, kBar);
    nvgFillColor(vg, c.bg0);
    nvgFill(vg);
    nvgSave(vg);
    nvgIntersectScissor(vg, left, kHead, box.size.x - left, kBar);
    // Positions in the drawing, as on the piano roll's ruler.
    GridSpacing grid = gridSpacing(time.pxPerTick(), ts);
    draw::TextStyle label{theme::fonts::mono(), 9, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    for (double t = std::floor(time.left() / double(grid.label)) * double(grid.label); t < time.right();
         t += double(grid.label)) {
        if (t < 0)
            continue;
        float x = xOf(t);
        nvgBeginPath(vg);
        nvgRect(vg, x, kHead + 2, 1, kRulerLabels - 3);
        nvgFillColor(vg, c.line1);
        nvgFill(vg);
        draw::text(vg, label, x + 3, kHead + kRulerLabels / 2 + 1, timeline::positionLabel(Tick(t), grid.label, ts));
    }
    // The segment that plays, under the positions, drawn like a playhead's segment: grips at both ends, the bar
    // between.
    float x0 = xOf(double(d.segmentStart)), x1 = xOf(double(d.segmentEnd));
    float row = kHead + kRulerLabels, rowH = kBar - kRulerLabels;
    float top = row + 3, h = rowH - 6;
    Rect bar(x0, top, std::max(2.f, x1 - x0), h);
    draw::roundedRect(vg, bar, 2, nvgTransRGBAf(color, 0.35f));
    draw::roundedRectStroke(vg, bar, 2, color, 1);
    float grip = theme::metrics::kSegmentGrip;
    draw::roundedRect(vg, Rect(x0 - 2, row + 1, grip, rowH - 2), 1.5f, color);
    draw::roundedRect(vg, Rect(x1 - grip + 2, row + 1, grip, rowH - 2), 1.5f, color);
    draw::TextStyle plays{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.text0,
                          NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::string text = "plays " + lengthLabel(d.segmentEnd - d.segmentStart);
    if (x0 + grip + 3 + draw::textWidth(vg, plays, text) < x1 - grip - 3)
        draw::text(vg, plays, std::max(x0, left) + grip + 3, top + h / 2, text);
    nvgRestore(vg);
}

void CurveView::drawRows(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    float top = kHead + kBar, bottom = box.size.y;
    draw::TextStyle label{theme::fonts::mono(), 9.5f, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::vector<float> rows = rowValues();
    std::vector<std::pair<float, std::string>> labels;
    if (rows.size() > 1) {
        float spacing = std::fabs(yOf(rows[0]) - yOf(rows[1]));
        int every = std::max(1, int(std::ceil(13 / std::max(1.f, spacing))));
        // Labels count out from the row as set, so it always has one.
        int middle = int(std::min_element(rows.begin(), rows.end(),
                                          [](float a, float b) { return std::fabs(a - 0.5f) < std::fabs(b - 0.5f); }) -
                         rows.begin());
        for (size_t i = 0; i < rows.size(); i++) {
            float y = yOf(rows[i]);
            if (y < top - spacing || y > bottom + spacing)
                continue;
            if ((int(i) - middle) % 2 == 0) {
                nvgBeginPath(vg);
                nvgRect(vg, left, y - spacing / 2, box.size.x - left, spacing);
                nvgFillColor(vg, theme::recessed(c, c.bg0, 0.25f));
                nvgFill(vg);
            }
            if ((int(i) - middle) % every == 0)
                labels.push_back({y, format(rows[i])});
        }
    } else {
        for (int k = 0; k <= 4; k++) {
            float v = low + (high - low) * float(k) / 4;
            labels.push_back({std::clamp(yOf(v), top + 6, bottom - 6), format(v)});
        }
    }
    // The middle: the setting as set, which the curve adds to.
    float mid = yOf(0.5f);
    nvgBeginPath(vg);
    for (float x = left; x < box.size.x; x += 6) {
        nvgMoveTo(vg, x, mid);
        nvgLineTo(vg, x + 3, mid);
    }
    nvgStrokeColor(vg, c.text2);
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
    // Labels sit in the column on the left, where the piano keys are above, so the curve never hides them.
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, left, bottom - top);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);
    label.align = NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE;
    for (auto& [y, text] : labels)
        if (y > top && y < bottom)
            draw::text(vg, label, left - 5, y, draw::ellipsize(vg, label, text, left - 8));
    label.align = NVG_ALIGN_RIGHT | NVG_ALIGN_BOTTOM;
    if (mid > top + 10 && mid < bottom)
        draw::text(vg, label, box.size.x - 6, mid - 2, "as set: " + format(0.5f));
}

void CurveView::drawCurve(NVGcontext* vg, NVGcolor color, const CurveDrawing& d, bool points) {
    const theme::Palette& c = theme::colors();
    float top = kHead + kBar, bottom = box.size.y;
    // The segment lit across the rows; past the drawing's end, darker.
    float s0 = xOf(double(d.segmentStart)), s1 = xOf(double(d.segmentEnd)), end = xOf(double(d.length));
    nvgBeginPath(vg);
    nvgRect(vg, s0, top, s1 - s0, bottom - top);
    nvgFillColor(vg, nvgTransRGBAf(color, 0.07f));
    nvgFill(vg);
    for (float x : {s0, s1}) {
        nvgBeginPath(vg);
        nvgRect(vg, x - 0.5f, top, 1, bottom - top);
        nvgFillColor(vg, nvgTransRGBAf(color, 0.6f));
        nvgFill(vg);
    }
    if (end < box.size.x) {
        nvgBeginPath(vg);
        nvgRect(vg, end, top, box.size.x - end, bottom - top);
        nvgFillColor(vg, theme::recessed(c, c.bg0, 0.35f));
        nvgFill(vg);
    }
    nvgSave(vg);
    nvgTranslate(vg, left, top);
    timeline::drawGrid(vg, time, owner.timeSig(), bottom - top, snap());
    nvgRestore(vg);

    // The line, piece by piece: a step goes across then up or down, a ramp straight to the next point. Inside the
    // segment it is bright, outside faint.
    std::vector<AutoPoint> pts = d.points;
    float firstValue = pts.empty() ? 0.5f : pts.front().value;
    auto strokeSpan = [&](double from, double to, float alpha, float width) {
        if (to <= from)
            return;
        mods::Drawn drawn{pts.data(), int(pts.size()), d.length, d.segmentStart, d.segmentEnd};
        nvgSave(vg);
        nvgIntersectScissor(vg, xOf(from), top, std::max(0.f, xOf(to) - xOf(from)), bottom - top);
        nvgBeginPath(vg);
        double a = std::max(0.0, time.left()), b = std::min(double(d.length), time.right());
        nvgMoveTo(vg, xOf(a), yOf(pts.empty() ? 0.5f : mods::drawnAt(drawn, a)));
        for (size_t i = 0; i < pts.size(); i++) {
            const AutoPoint& p = pts[i];
            double t = double(p.t);
            if (t < a)
                continue;
            if (t > b)
                break;
            const AutoPoint* prev = i > 0 ? &pts[i - 1] : nullptr;
            if (!prev || isStep(*prev)) {
                nvgLineTo(vg, xOf(t), yOf(prev ? prev->value : firstValue));
            } else if (prev->curve != CurveType::Linear || prev->tension != 0) {
                const int pieces = std::clamp(int(xOf(t) - xOf(double(prev->t))), 2, 24);
                for (int k = 1; k < pieces; k++) {
                    double u = double(prev->t) + (t - double(prev->t)) * k / pieces;
                    if (u > a)
                        nvgLineTo(vg, xOf(u), yOf(mods::drawnAt(drawn, u)));
                }
            }
            nvgLineTo(vg, xOf(t), yOf(p.value));
        }
        nvgLineTo(vg, xOf(b), yOf(pts.empty() ? 0.5f : mods::drawnAt(drawn, b)));
        nvgStrokeColor(vg, nvgTransRGBAf(color, alpha));
        nvgStrokeWidth(vg, width);
        nvgStroke(vg);
        nvgRestore(vg);
    };
    strokeSpan(0, double(d.segmentStart), 0.4f, 1.4f);
    strokeSpan(double(d.segmentEnd), double(d.length), 0.4f, 1.4f);
    strokeSpan(double(d.segmentStart), double(d.segmentEnd), 1, 2);

    // A ramp on a setting with steps is heard a step at a time: those stairs, dotted under it.
    if (stepped()) {
        mods::Drawn drawn{pts.data(), int(pts.size()), d.length, d.segmentStart, d.segmentEnd};
        for (size_t i = 0; i + 1 < pts.size(); i++) {
            if (isStep(pts[i]) || pts[i].t >= pts[i + 1].t)
                continue;
            // Only where it plays at all: inside the drawing.
            float xa = std::max(left, xOf(double(pts[i].t)));
            float xb = std::min({box.size.x, xOf(double(pts[i + 1].t)), xOf(double(d.length))});
            if (xb <= xa)
                continue;
            nvgBeginPath(vg);
            float lastY = yOf(heard(mods::drawnAt(drawn, tAt(xa))));
            nvgMoveTo(vg, xa, lastY);
            for (float x = xa + 1; x <= xb; x += 1) {
                float y = yOf(heard(mods::drawnAt(drawn, tAt(x))));
                if (y != lastY) {
                    nvgLineTo(vg, x, lastY);
                    nvgLineTo(vg, x, y);
                    lastY = y;
                }
            }
            nvgLineTo(vg, xb, lastY);
            nvgStrokeColor(vg, nvgTransRGBAf(color, 0.55f));
            nvgStrokeWidth(vg, 1);
            nvgStroke(vg);
        }
    }

    // Points: a square holds, a circle goes on to the next; dim outside the segment and past the end.
    Vec mouse = localMouse();
    bool over = Rect(Vec(), box.size).contains(mouse);
    draw::CurvePoints marks(vg, over ? std::optional<Vec>(mouse) : std::nullopt, c.bg0);
    for (size_t i = 0; points && i < pts.size(); i++) {
        const AutoPoint& p = pts[i];
        float x = xOf(double(p.t)), y = yOf(p.value);
        if (x < -6 || x > box.size.x + 6)
            continue;
        bool inside = p.t >= d.segmentStart && p.t <= d.segmentEnd;
        float alpha = p.t > d.length ? 0.3f : inside ? 1.f : 0.5f;
        bool on = isPicked(i);
        float before = i > 0 ? xOf(double(pts[i - 1].t)) : x - box.size.x;
        float after = i + 1 < pts.size() ? xOf(double(pts[i + 1].t)) : x + box.size.x;
        marks.add(Vec(x, y), draw::roomFor(x, before, after),
                  on ? c.select : nvgTransRGBAf(nvgLerpRGBA(color, c.text0, 0.4f), alpha),
                  on ? draw::CurvePoints::Look::Picked : draw::CurvePoints::Look::Plain, isStep(p));
    }
    marks.draw();
}

void CurveView::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg0);
    nvgFill(vg);
    TesseraModule* m = ctx.module();
    if (!m || !hasCurve())
        return;
    nvgSave(vg);
    nvgIntersectScissor(vg, 0, 0, box.size.x, box.size.y);
    ParamRef ref = target();
    NVGcolor color = c.accent;
    if (const Modulator* mod = modulator())
        color = deviceActions::colorOf(mod->id);
    if (ref.kind == ParamRef::Kind::Playhead)
        if (const Playhead* p = findPlayhead(m->song(), PlayheadId(ref.owner)))
            color = theme::playheadColor(p->color);
    if (ref.kind == ParamRef::Kind::Device)
        if (const Device* d = findDevice(m->song(), DeviceId(ref.owner)); d && d->type == DeviceType::Motion)
            color = theme::playheadColor(d->color);
    CurveDrawing d = shown();

    drawRows(vg);
    nvgSave(vg);
    nvgIntersectScissor(vg, left, kHead + kBar, box.size.x - left, box.size.y - kHead - kBar);
    // A live shape shows on the line as it would be kept, with its handles; a picked part shows its band.
    CurveDrawing drawn = d;
    if (curveEdits::Points live = canvas->withLive(); !live.empty())
        drawn.points = live;
    drawCurve(vg, color, drawn, !canvas->live());
    canvas->drawHandles(vg);
    // The curve's own playhead: where it reads now, counted from when its clip started.
    double since = sinceClipStart();
    if (std::isfinite(since)) {
        mods::Drawn drawn{d.points.data(), int(d.points.size()), d.length, d.segmentStart, d.segmentEnd};
        float x = xOf(mods::drawnPlace(drawn, since));
        nvgSave(vg);
        nvgTranslate(vg, 0, kHead + kBar);
        timeline::drawPlayhead(vg, x, box.size.y - kHead - kBar);
        nvgRestore(vg);
    }
    nvgRestore(vg);
    drawRuler(vg, color, d);
    drawHeader(vg, color);
    if (d.points.empty()) {
        draw::TextStyle hint{theme::fonts::ui(), 11, c.text1, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, hint, (left + box.size.x) / 2, (kHead + kBar + box.size.y) / 2 - 14,
                   "Click to add a point, draw, or place a shape from the toolbox: " + title() + " starts moving.");
    }
    nvgRestore(vg);
}

} // namespace tessera
