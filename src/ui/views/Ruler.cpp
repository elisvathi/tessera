#include "Ruler.hpp"

#include "../../model/Playheads.hpp"
#include "../../model/TrackColors.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "SlotDraw.hpp"
#include "TimelineDraw.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

namespace tessera {

namespace {

constexpr double kClickSlopPx = 3;
constexpr double kRulerZoomPerPx = 0.01; // drag down 100 px = zoom in ×e
constexpr float kMarkerFlagWidth = 6;
constexpr float kMinOverviewWindow = 6;

std::string lengthText(Tick length, TimeSig ts) {
    double bars = double(length) / double(ticksPerBar(ts));
    char buf[32];
    if (std::fabs(bars - std::round(bars)) < 1e-9)
        snprintf(buf, sizeof(buf), "%d bar%s", int(std::round(bars)), std::round(bars) == 1 ? "" : "s");
    else
        snprintf(buf, sizeof(buf), "%.2f bars", bars);
    return buf;
}

} // namespace

void Ruler::autoScroll(double dx, double dy) {
    ctx.touchNavigation();
    viewport.time.scrollByPx(dx);
}

// ---- Gestures -----------------------------------------------------------------------------------------------

/// Draws a new loop region, moves it, or drags one of its edges.
/// Drags the end of the timeline clip the piano roll was opened from (Trello, 13 Oct): the clip plays longer or
/// shorter on the timeline. Snaps to the grid; Alt drags freely.
class InstanceEndGesture : public DragGesture {
  public:
    explicit InstanceEndGesture(Ruler& ruler) : ruler(ruler), end(ruler.source.instanceEnd()) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        double tick = ruler.viewport.time.xToTick(pos.x);
        end = std::max(1.0, ruler.snapped(tick, mods.alt));
        ruler.source.previewInstanceEnd(end);
    }
    void commit() override { ruler.source.setInstanceEnd(end); }
    void cancel() override { ruler.source.previewInstanceEnd(NAN); }
    std::string readout() const override {
        return "Ends " + timeline::positionText(end, ruler.source.meter()) + " on the timeline";
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }
    bool autoScrollX() const override { return true; }

  private:
    Ruler& ruler;
    double end;
};

/// Dragging the selected playhead's segment: an end to resize it, the bar to move it, the white tick to move where it
/// starts. Snapped to the grid (at most 1/16 steps); one undo step on release.
class PlayheadSegmentGesture : public DragGesture {
  public:
    PlayheadSegmentGesture(Ruler& ruler, TimelineSource::PlayheadSegment segment, Ruler::SegmentGrab grab, double press)
        : ruler(ruler), original(segment), now(segment), grab(grab), press(press) {}
    void update(rack::math::Vec pos, Modifiers mods) override {
        double step = double(std::min<Tick>(std::max<Tick>(1, ruler.snapStep()), kPpq / 4));
        double tick = ruler.viewport.time.xToTick(pos.x);
        double delta = std::round((tick - press) / step) * step;
        double most = playheads::kMaxRegionSteps * double(kPpq) / 4;
        now = original;
        switch (grab) {
        // The drag stops where the stored segment would: at the piano roll's start, and at the most its settings
        // hold (so nothing snaps back on release).
        case Ruler::SegmentGrab::Start:
            now.start = std::clamp(original.start + delta, std::max(0.0, original.end - most), original.end - step);
            break;
        case Ruler::SegmentGrab::End:
            now.end = std::clamp(original.end + delta, original.start + step, original.start + most);
            break;
        case Ruler::SegmentGrab::Move:
            delta = std::clamp(delta, -original.start, most - original.start);
            now.start += delta;
            now.end += delta;
            break;
        default:
            break;
        }
        ruler.segmentPreview = now;
    }
    void commit() override {
        ruler.segmentPreview.reset();
        if (now.start != original.start || now.end != original.end)
            ruler.source.setPlayheadSegment(now.id, now.start, now.end);
    }
    void cancel() override { ruler.segmentPreview.reset(); }
    std::string readout() const override { return "Where it plays"; }
    CursorShape cursor() const override {
        return grab == Ruler::SegmentGrab::Move ? CursorShape::Move : CursorShape::ResizeH;
    }

  private:
    Ruler& ruler;
    TimelineSource::PlayheadSegment original, now;
    Ruler::SegmentGrab grab;
    double press;
};

class LoopGesture : public DragGesture {
  public:
    enum class Mode { Create, Move, ResizeStart, ResizeEnd };

    LoopGesture(Ruler& ruler, Mode mode, double pressTick)
        : ruler(ruler), mode(mode), pressTick(pressTick), start(ruler.source.loopStart()), end(ruler.source.loopEnd()) {
    }

    void update(rack::math::Vec pos, Modifiers mods) override {
        Tick step = ruler.snapStep();
        double tick = ruler.viewport.time.xToTick(pos.x);
        Tick a = start, b = end;
        switch (mode) {
        case Mode::Create: {
            Tick t0 = Tick(ruler.snapped(pressTick, mods.alt));
            Tick t1 = Tick(ruler.snapped(tick, mods.alt));
            a = std::max<Tick>(0, std::min(t0, t1));
            b = std::max(t0, t1);
            if (b <= a)
                b = a + step;
            break;
        }
        case Mode::Move: {
            // The loop's start lands on a line; its length stays.
            Tick delta = Tick(ruler.snapped(double(start) + tick - pressTick, mods.alt)) - start;
            delta = std::max(delta, -start);
            a = start + delta;
            b = end + delta;
            break;
        }
        case Mode::ResizeStart:
            a = std::clamp<Tick>(Tick(ruler.snapped(tick, mods.alt)), 0, end - 1);
            break;
        case Mode::ResizeEnd:
            b = std::max<Tick>(Tick(ruler.snapped(tick, mods.alt)), start + 1);
            break;
        }
        ruler.loopPreview = std::make_pair(a, b);
    }
    void commit() override {
        auto loop = *ruler.loopPreview;
        ruler.loopPreview.reset();
        if (loop.first != start || loop.second != end)
            ruler.source.setLoop(loop.first, loop.second);
    }
    void cancel() override { ruler.loopPreview.reset(); }

    std::string readout() const override {
        if (!ruler.loopPreview)
            return {};
        Meter meter = ruler.source.meter();
        auto [a, b] = *ruler.loopPreview;
        return "Loop " + timeline::positionText(double(a), meter) + " – " + timeline::positionText(double(b), meter) +
               "  (" + lengthText(b - a, meter.at(a)) + ")";
    }
    CursorShape cursor() const override { return mode == Mode::Move ? CursorShape::Move : CursorShape::ResizeH; }
    bool autoScrollX() const override { return true; }

  private:
    Ruler& ruler;
    Mode mode;
    double pressTick;
    Tick start, end;
};

/// Drags a marker; a click without movement jumps the playhead to it.
class MarkerGesture : public DragGesture {
  public:
    MarkerGesture(Ruler& ruler, std::vector<Marker> markers, int index, rack::math::Vec press)
        : ruler(ruler), original(std::move(markers)), index(index), press(press) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        if (pos.minus(press).norm() > kClickSlopPx)
            moved = true;
        if (!moved)
            return;
        std::vector<Marker> m = original;
        double tick = ruler.snapped(ruler.viewport.time.xToTick(pos.x), mods.alt);
        m[size_t(index)].position = std::max<Tick>(0, Tick(tick));
        ruler.markersPreview = m;
    }
    void commit() override {
        if (!moved) {
            ruler.source.seek(double(original[size_t(index)].position), false);
            return;
        }
        std::vector<Marker> m = *ruler.markersPreview;
        ruler.markersPreview.reset();
        std::stable_sort(m.begin(), m.end(), [](const Marker& a, const Marker& b) { return a.position < b.position; });
        ruler.source.setMarkers(std::move(m), "Move marker");
    }
    void cancel() override { ruler.markersPreview.reset(); }
    std::string readout() const override {
        if (!ruler.markersPreview)
            return {};
        return timeline::positionText(double((*ruler.markersPreview)[size_t(index)].position), ruler.source.meter());
    }
    CursorShape cursor() const override { return moved ? CursorShape::ResizeH : CursorShape::Hand; }
    bool autoScrollX() const override { return moved; }

  private:
    Ruler& ruler;
    std::vector<Marker> original;
    int index;
    rack::math::Vec press;
    bool moved = false;
};

/// A press on a time signature chip. Up or down changes the number pressed, like the top bar's time signature;
/// sideways moves the change to another bar line (not the song's own, which always starts at bar 1). One undo step on
/// release; a click without movement does nothing.
class MeterGesture : public DragGesture {
  public:
    MeterGesture(Ruler& ruler, int change, MeterPart part, rack::math::Vec press)
        : ruler(ruler), original(ruler.source.meter()), change(change), part(part), press(press) {
        changes = changesOf(original);
        Tick from = change < 0 ? 0 : changes[size_t(change)].at;
        startSig = original.at(from);
        at = from;
    }

    void update(rack::math::Vec pos, Modifiers mods) override {
        rack::math::Vec d = pos.minus(press);
        if (mode == Mode::None && d.norm() > kClickSlopPx)
            mode = std::fabs(d.y) >= std::fabs(d.x) || change < 0 ? Mode::Value : Mode::Move;
        if (mode == Mode::Value) {
            sig = meterDragged(startSig, part, -d.y);
            ruler.meterPreview = ruler.withMeterAt(original, at, sig);
            return;
        }
        if (mode != Mode::Move)
            return;
        std::vector<MeterChange> rest = changes;
        MeterChange dragged = rest[size_t(change)];
        rest.erase(rest.begin() + change);
        // Onto the nearest bar line of the bars without this change, never onto the first.
        Meter without(original.base(), rest);
        Tick tick = Tick(std::llround(ruler.viewport.time.xToTick(pos.x)));
        Tick a = without.barLineAtOrBefore(tick), b = without.nextBarLine(a);
        dragged.at = std::max(tick - a < b - tick ? a : b, without.barStart(1));
        rest.push_back(dragged);
        std::stable_sort(rest.begin(), rest.end(),
                         [](const MeterChange& x, const MeterChange& y) { return x.at < y.at; });
        ruler.meterPreview = Meter(original.base(), rest);
        movedTo = dragged.at;
    }
    void commit() override {
        std::optional<Meter> m = ruler.meterPreview;
        ruler.meterPreview.reset();
        if (mode == Mode::Value && sig != startSig)
            ruler.setMeterAt(at, sig);
        else if (mode == Mode::Move && m)
            ruler.source.setMeter(m->base(), changesOf(*m), "Move time signature change");
    }
    void cancel() override { ruler.meterPreview.reset(); }
    std::string readout() const override {
        if (mode == Mode::Value)
            return meterText(sig);
        if (mode == Mode::Move && ruler.meterPreview)
            return "Bar " + std::to_string(ruler.meterPreview->barIndex(movedTo) + 1);
        return {};
    }
    CursorShape cursor() const override { return mode == Mode::Move ? CursorShape::ResizeH : CursorShape::ResizeV; }
    bool autoScrollX() const override { return mode == Mode::Move; }

  private:
    enum class Mode { None, Value, Move };
    /// The changes a meter was built from, in order.
    static std::vector<MeterChange> changesOf(const Meter& m) {
        std::vector<MeterChange> out;
        for (size_t i = 1; i < m.all().size(); i++)
            out.push_back({m.all()[i].start, m.all()[i].sig});
        return out;
    }
    Ruler& ruler;
    Meter original;
    std::vector<MeterChange> changes;
    int change;
    MeterPart part;
    rack::math::Vec press;
    Mode mode = Mode::None;
    Tick at = 0;      // where the pressed signature starts
    TimeSig startSig; // and what it was
    TimeSig sig;      // what a drag up or down makes it
    Tick movedTo = 0;
};

/// The minimap: drag the window to scroll, drag its edges to zoom, press elsewhere to jump there.
class OverviewGesture : public DragGesture {
  public:
    enum class Mode { Scroll, ResizeLeft, ResizeRight };

    OverviewGesture(Ruler& ruler, Mode mode, rack::math::Vec press)
        : ruler(ruler), mode(mode), press(press), start(ruler.viewport.time.state()) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        TimeAxis& t = ruler.viewport.time;
        t.restore(start);
        double tickAt = ruler.overviewTickAt(pos.x);
        switch (mode) {
        case Mode::Scroll:
            t.scrollTo(start.left + (tickAt - ruler.overviewTickAt(press.x)));
            break;
        case Mode::ResizeLeft:
            t.showRange(std::min(tickAt, t.right() - 1), t.right());
            break;
        case Mode::ResizeRight:
            t.showRange(t.left(), std::max(tickAt, t.left() + 1));
            break;
        }
        ruler.ctx.touchNavigation();
    }
    void cancel() override { ruler.viewport.time.restore(start); }
    CursorShape cursor() const override { return mode == Mode::Scroll ? CursorShape::Move : CursorShape::ResizeH; }

  private:
    Ruler& ruler;
    Mode mode;
    rack::math::Vec press;
    TimeAxis::State start;
};

/// The time ruler: a click moves the playhead; dragging zooms (down = in) around the click point while
/// horizontal movement pans.
class RulerTimeGesture : public DragGesture {
  public:
    RulerTimeGesture(Ruler& ruler, rack::math::Vec press)
        : ruler(ruler), press(press), start(ruler.viewport.time.state()) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        if (pos.minus(press).norm() > kClickSlopPx)
            zooming = true;
        free = mods.alt;
        if (!zooming)
            return;
        TimeAxis& t = ruler.viewport.time;
        t.restore(start);
        t.setZoom(start.pxPerTick * std::exp((pos.y - press.y) * kRulerZoomPerPx), press.x);
        t.scrollByPx(press.x - pos.x);
        ruler.ctx.touchNavigation();
    }
    void commit() override {
        if (zooming)
            return;
        if (!ruler.source.canSeek()) {
            ruler.source.explainNoSeek();
            return;
        }
        double tick = ruler.viewport.time.xToTick(press.x);
        ruler.source.seek(std::max(0.0, ruler.snapped(tick, free)), false);
    }
    void cancel() override {
        if (zooming)
            ruler.viewport.time.restore(start);
    }
    CursorShape cursor() const override { return zooming ? CursorShape::ResizeV : CursorShape::Arrow; }

  private:
    Ruler& ruler;
    rack::math::Vec press;
    TimeAxis::State start;
    bool zooming = false;
    bool free = false;
};

// ---- Ruler --------------------------------------------------------------------------------------------------

Ruler::Strips Ruler::stripsFor(TimelineSource& source, Surface surface) {
    using namespace theme::metrics;
    bool panel = surface == Surface::Panel;
    bool segments = !source.playheadSegments().empty();
    Strips s;
    s.segments = segments ? kSegmentRow : 0;
    s.markers = !source.hasMarkers() ? 0 : panel ? kMarkerRowPanel : kMarkerRow;
    // With playheads there is no loop to show, unless the row holds a timeline clip's end.
    s.loop = segments && !std::isfinite(source.instanceEnd()) ? 0 : panel ? kLoopStripPanel : kLoopStrip;
    s.time = panel ? kTimeRulerPanel : kTimeRuler;
    s.overview = panel ? kOverviewPanel : kOverview;
    return s;
}

float Ruler::heightFor(TimelineSource& source, Surface surface) { return stripsFor(source, surface).total(); }

float Ruler::fitHeight(float most) {
    roomForRows = most;
    return strips().total();
}

Ruler::Strips Ruler::strips() {
    Strips s = stripsFor(source, ctx.surface);
    for (float* row : {&s.overview, &s.segments, &s.loop, &s.markers})
        if (s.total() > roomForRows)
            *row = 0;
    return s;
}

Tick Ruler::snapStep() { return gridSpacing(viewport.time.pxPerTick(), source.timeSig()).line; }

double Ruler::snapped(double tick, bool free) {
    if (free)
        return tick;
    SnapSetting zoom; // the ruler snaps to the lines the zoom shows
    return double(TimeGrid(zoom, viewport.time.pxPerTick(), source.meter()).snap(tick));
}

Ruler::Zone Ruler::zoneAt(float y) {
    if (y < segmentsBottom())
        return Zone::Segments;
    if (y < markersBottom())
        return Zone::Markers;
    if (y < loopBottom())
        return Zone::Loop;
    if (y < timeBottom())
        return Zone::Time;
    return Zone::Overview;
}

int Ruler::markerAt(const std::vector<Marker>& markers, float x) {
    for (int i = int(markers.size()) - 1; i >= 0; i--) {
        float mx = float(viewport.time.tickToX(double(markers[size_t(i)].position)));
        if (x >= mx - 2 && x <= mx + kMarkerFlagWidth + 40)
            return i;
    }
    return -1;
}

double Ruler::overviewEnd() { return std::max(source.contentEnd(), viewport.time.right()); }

double Ruler::overviewTickAt(float x) { return double(x) / box.size.x * overviewEnd(); }

rack::math::Rect Ruler::overviewWindow() {
    double end = overviewEnd();
    float x0 = float(viewport.time.left() / end) * box.size.x;
    float x1 = float(viewport.time.right() / end) * box.size.x;
    if (x1 - x0 < kMinOverviewWindow) {
        float mid = (x0 + x1) / 2;
        x0 = mid - kMinOverviewWindow / 2;
        x1 = mid + kMinOverviewWindow / 2;
    }
    return rack::math::Rect(x0, timeBottom(), x1 - x0, strips().overview);
}

std::unique_ptr<DragGesture> Ruler::startGesture(rack::math::Vec pos, int button, Modifiers mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return nullptr;
    const float edge = theme::metrics::kEdgeHit;
    TimeAxis& t = viewport.time;
    switch (zoneAt(pos.y)) {
    case Zone::Markers: {
        std::vector<Marker> m = source.markers();
        int i = markerAt(m, pos.x);
        if (i >= 0)
            return std::make_unique<MarkerGesture>(*this, std::move(m), i, pos);
        return nullptr;
    }
    case Zone::Segments: {
        TimelineSource::PlayheadSegment segment{};
        if (SegmentGrab grab = segmentGrabAt(pos.x, &segment); grab != SegmentGrab::None)
            return std::make_unique<PlayheadSegmentGesture>(*this, segment, grab, t.xToTick(pos.x));
        return nullptr;
    }
    case Zone::Loop: {
        if (std::isfinite(source.instanceEnd()) && instanceTag().grow(rack::math::Vec(edge / 2, 0)).contains(pos))
            return std::make_unique<InstanceEndGesture>(*this);
        if (source.loopLocked() || loopByPlayheads())
            return nullptr;
        float x0 = float(t.tickToX(double(source.loopStart())));
        float x1 = float(t.tickToX(double(source.loopEnd())));
        LoopGesture::Mode mode = LoopGesture::Mode::Create;
        if (std::fabs(pos.x - x0) <= edge)
            mode = LoopGesture::Mode::ResizeStart;
        else if (std::fabs(pos.x - x1) <= edge)
            mode = LoopGesture::Mode::ResizeEnd;
        else if (pos.x > x0 && pos.x < x1)
            mode = LoopGesture::Mode::Move;
        return std::make_unique<LoopGesture>(*this, mode, t.xToTick(pos.x));
    }
    case Zone::Time:
        if (const MeterChip* chip = meterChipAt(pos))
            return std::make_unique<MeterGesture>(*this, chip->change, chip->partAt(pos.x), pos);
        return std::make_unique<RulerTimeGesture>(*this, pos);
    case Zone::Overview: {
        rack::math::Rect w = overviewWindow();
        if (std::fabs(pos.x - w.pos.x) <= edge / 2)
            return std::make_unique<OverviewGesture>(*this, OverviewGesture::Mode::ResizeLeft, pos);
        if (std::fabs(pos.x - (w.pos.x + w.size.x)) <= edge / 2)
            return std::make_unique<OverviewGesture>(*this, OverviewGesture::Mode::ResizeRight, pos);
        if (pos.x < w.pos.x || pos.x > w.pos.x + w.size.x) {
            // Jump: center the view on the pressed point, then keep dragging from there.
            t.scrollTo(overviewTickAt(pos.x) - t.visibleTicks() / 2);
            ctx.touchNavigation();
        }
        return std::make_unique<OverviewGesture>(*this, OverviewGesture::Mode::Scroll, pos);
    }
    }
    return nullptr;
}

void Ruler::click(rack::math::Vec pos, int button, Modifiers mods) {
    if (button == GLFW_MOUSE_BUTTON_RIGHT && zoneAt(pos.y) == Zone::Segments) {
        TimelineSource::PlayheadSegment segment{};
        if (segmentGrabAt(pos.x, &segment) != SegmentGrab::None)
            source.openPlayheadSegmentMenu(segment.id);
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_RIGHT)
        return;
    if (zoneAt(pos.y) == Zone::Time)
        if (const MeterChip* chip = meterChipAt(pos); chip && chip->change >= 0) {
            openMeterMenu(chip->change);
            return;
        }
    if (zoneAt(pos.y) == Zone::Markers) {
        std::vector<Marker> m = source.markers();
        if (int i = markerAt(m, pos.x); i >= 0) {
            openMarkerMenu(m[size_t(i)].id);
            return;
        }
    }
    if (zoneAt(pos.y) != Zone::Overview)
        openRulerMenu(pos);
}

void Ruler::sectionAround(Tick at, Tick& start, Tick& end) {
    start = 0;
    end = Tick(std::ceil(source.contentEnd()));
    for (const Marker& mk : source.markers()) {
        if (mk.position <= at)
            start = std::max(start, mk.position);
        else
            end = std::min(end, mk.position);
    }
}

void Ruler::openRulerMenu(rack::math::Vec pos) {
    TimeAxis& t = viewport.time;
    Tick at = std::max<Tick>(0, Tick(snapped(t.xToTick(pos.x), false)));
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(timeline::positionText(double(at), source.meter())));
    if (source.canSeek())
        menu->addChild(menus::item(icons::kLaunch, "Play from here", "double-click in the time row",
                                   [this, at] { source.seek(double(at), true); }));
    if (source.hasMarkers() || source.canSeek())
        menu->addChild(menus::item(icons::kMarker, "Add marker here", "double-click in the marker row", [this, at] {
            std::vector<Marker> m = source.markers();
            Marker marker;
            marker.id = source.newMarkerId();
            marker.position = at;
            marker.name = "Marker " + std::to_string(m.size() + 1);
            m.push_back(marker);
            std::stable_sort(m.begin(), m.end(),
                             [](const Marker& a, const Marker& b) { return a.position < b.position; });
            source.setMarkers(std::move(m), "Add marker");
        }));
    if (source.hasMeterChanges()) {
        Meter meter = source.meter();
        Tick bar = meter.barLineAtOrBefore(at);
        std::string label =
            bar <= 0 ? "Time signature…" : "Time signature from bar " + std::to_string(meter.barIndex(bar) + 1) + "…";
        menu->addChild(menus::item(label, meterText(meter.at(bar)), [this, bar] { startMeterTyping(bar); }));
    }
    // The loop is set by playheads or a drum clip's lanes in some views; then it is shown, not set here.
    bool fixed = loopByPlayheads() || source.loopLocked();
    menu->addChild(menus::separator());
    bool on = source.loopOn();
    menu->addChild(menus::check(
        icons::kLoop, "Loop", shortcutLabel(Action::ToggleLoop), [on] { return on; }, [this] { source.toggleLoop(); },
        fixed));
    if (!source.markers().empty()) {
        Tick start = 0, end = 0;
        sectionAround(at, start, end);
        if (end > start)
            menu->addChild(menus::item(
                icons::kLoop, "Loop this section", "from marker to marker",
                [this, start, end, on] {
                    source.setLoop(start, end);
                    if (!on)
                        source.toggleLoop();
                },
                fixed));
    }
}

void Ruler::changeMarker(MarkerId id, const std::string& undoName,
                         const std::function<void(std::vector<Marker>&, size_t)>& change) {
    std::vector<Marker> m = source.markers();
    auto it = std::find_if(m.begin(), m.end(), [id](const Marker& x) { return x.id == id; });
    if (it == m.end())
        return;
    change(m, size_t(it - m.begin()));
    source.setMarkers(std::move(m), undoName);
}

void Ruler::startMarkerRename(MarkerId id) {
    std::vector<Marker> m = source.markers();
    auto it = std::find_if(m.begin(), m.end(), [id](const Marker& x) { return x.id == id; });
    if (it == m.end())
        return;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Marker name"));
    auto* field = new MenuTextField(it->name, [this, id](const std::string& name) {
        // The marker may be gone by the time the field closes (an undo meanwhile); changeMarker checks.
        changeMarker(id, "Rename marker to " + name, [&](std::vector<Marker>& m, size_t i) { m[i].name = name; });
    });
    menu->addChild(field);
    APP->event->setSelectedWidget(field);
}

void Ruler::openMarkerMenu(MarkerId id) {
    std::vector<Marker> m = source.markers();
    auto it = std::find_if(m.begin(), m.end(), [id](const Marker& x) { return x.id == id; });
    if (it == m.end())
        return;
    uint32_t current = it->color;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(it->name.empty() ? "Marker" : it->name));
    menu->addChild(menus::item(icons::kRename, "Rename", "double-click", [this, id] { startMarkerRename(id); }));
    menu->addChild(menus::submenu(icons::kColour, "Colour", "", [this, id, current](rack::ui::Menu* sub) {
        auto setColor = [this, id](uint32_t color) {
            changeMarker(id, "Change marker colour", [color](std::vector<Marker>& m, size_t i) { m[i].color = color; });
        };
        sub->addChild(menus::check("None", "", [current] { return current == 0; }, [setColor] { setColor(0); }));
        sub->addChild(menus::separator());
        sub->addChild(menus::swatches([current](uint32_t color) { return current == color; }, setColor));
    }));
    Tick start = 0, end = 0;
    sectionAround(it->position, start, end);
    bool on = source.loopOn();
    if (end > start)
        menu->addChild(menus::item(
            icons::kLoop, "Loop this section", "to the next marker",
            [this, start, end, on] {
                source.setLoop(start, end);
                if (!on)
                    source.toggleLoop();
            },
            loopByPlayheads() || source.loopLocked()));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kDelete, "Delete", "", [this, id] {
        changeMarker(id, "Delete marker", [](std::vector<Marker>& m, size_t i) { m.erase(m.begin() + long(i)); });
    }));
}

void Ruler::doubleClick(rack::math::Vec pos, Modifiers mods) {
    TimeAxis& t = viewport.time;
    switch (zoneAt(pos.y)) {
    case Zone::Segments:
        return;
    case Zone::Markers: {
        std::vector<Marker> m = source.markers();
        if (int i = markerAt(m, pos.x); i >= 0) {
            startMarkerRename(m[size_t(i)].id);
            return;
        }
        Marker marker;
        marker.id = source.newMarkerId();
        marker.position = std::max<Tick>(0, Tick(snapped(t.xToTick(pos.x), mods.alt)));
        marker.name = "Marker " + std::to_string(m.size() + 1);
        m.push_back(marker);
        std::stable_sort(m.begin(), m.end(), [](const Marker& a, const Marker& b) { return a.position < b.position; });
        source.setMarkers(std::move(m), "Add marker");
        break;
    }
    case Zone::Loop:
        if (!loopByPlayheads())
            source.toggleLoop();
        break;
    case Zone::Time:
        if (const MeterChip* chip = meterChipAt(pos)) {
            startMeterTyping(chip->at);
            return;
        }
        if (source.canSeek())
            source.seek(std::max(0.0, snapped(t.xToTick(pos.x), mods.alt)), true);
        break;
    case Zone::Overview: {
        TimeAxis copy = t;
        copy.showRange(0, source.contentEnd());
        viewport.jump(copy.state());
        ctx.touchNavigation();
        break;
    }
    }
}

CursorShape Ruler::hoverCursor(rack::math::Vec pos, Modifiers mods) {
    const float edge = theme::metrics::kEdgeHit;
    TimeAxis& t = viewport.time;
    bool onLockedLoop = zoneAt(pos.y) == Zone::Loop && source.loopLocked() &&
                        pos.x >= float(t.tickToX(double(source.loopStart()))) &&
                        pos.x <= float(t.tickToX(double(source.loopEnd())));
    bool onSegment = zoneAt(pos.y) == Zone::Segments && segmentGrabAt(pos.x, nullptr) != SegmentGrab::None;
    const MeterChip* chip = zoneAt(pos.y) == Zone::Time ? meterChipAt(pos) : nullptr;
    meterHover.reset();
    if (chip)
        meterHover = std::make_pair(chip->at, chip->partAt(pos.x));
    Tip want = onLockedLoop ? Tip::LockedLoop : onSegment ? Tip::Segment : chip ? Tip::Meter : Tip::None;
    if (want != tipOn) {
        tipOn = want;
        tip.leave();
        if (tipOn == Tip::LockedLoop)
            tip.setText("Loop " + lengthText(source.loopEnd() - source.loopStart(), source.timeSig()) +
                        ": set by the lane lengths. It runs until every lane lines up again");
        else if (tipOn == Tip::Segment)
            tip.setText("Where this playhead plays: drag it, or a grip. Right-click to move or resize it in time");
        else if (tipOn == Tip::Meter)
            tip.setText(chip->change < 0
                            ? std::string(kMeterTip)
                            : std::string(kMeterTip) + ". Drag sideways to move it; right-click to remove");
        if (tipOn != Tip::None)
            tip.enter();
    }
    if (chip)
        return CursorShape::ResizeV;
    switch (zoneAt(pos.y)) {
    case Zone::Markers:
        return markerAt(source.markers(), pos.x) >= 0 ? CursorShape::Hand : CursorShape::Arrow;
    case Zone::Segments: {
        SegmentGrab grab = segmentGrabAt(pos.x, nullptr);
        return grab == SegmentGrab::None   ? CursorShape::Arrow
               : grab == SegmentGrab::Move ? CursorShape::Move
                                           : CursorShape::ResizeH;
    }
    case Zone::Loop: {
        if (std::isfinite(source.instanceEnd()) && instanceTag().grow(rack::math::Vec(edge / 2, 0)).contains(pos))
            return CursorShape::ResizeH;
        if (source.loopLocked() || loopByPlayheads())
            return CursorShape::Arrow;
        float x0 = float(t.tickToX(double(source.loopStart())));
        float x1 = float(t.tickToX(double(source.loopEnd())));
        if (std::fabs(pos.x - x0) <= edge || std::fabs(pos.x - x1) <= edge)
            return CursorShape::ResizeH;
        return pos.x > x0 && pos.x < x1 ? CursorShape::Move : CursorShape::Arrow;
    }
    case Zone::Time:
        return CursorShape::ResizeV;
    case Zone::Overview: {
        rack::math::Rect w = overviewWindow();
        if (std::fabs(pos.x - w.pos.x) <= edge / 2 || std::fabs(pos.x - (w.pos.x + w.size.x)) <= edge / 2)
            return CursorShape::ResizeH;
        return CursorShape::Move;
    }
    }
    return CursorShape::Arrow;
}

void Ruler::step() {
    InteractiveView::step();
    tip.step();
}

void Ruler::onLeave(const LeaveEvent& e) {
    tipOn = Tip::None;
    meterHover.reset();
    tip.leave();
    InteractiveView::onLeave(e);
}

void Ruler::wheel(rack::math::Vec pos, rack::math::Vec delta, Modifiers mods) {
    // On a time signature chip the wheel steps the number under it, as on the top bar.
    if (zoneAt(pos.y) == Zone::Time && delta.y != 0)
        if (const MeterChip* chip = meterChipAt(pos)) {
            TimeSig next =
                meterDragged(chip->sig, chip->partAt(pos.x), delta.y > 0 ? kMeterPxPerStep : -kMeterPxPerStep);
            if (next != chip->sig)
                setMeterAt(chip->at, next);
            return;
        }
    ctx.touchNavigation();
    viewport.time.scrollByPx(-delta.x);
    if (delta.y != 0)
        viewport.time.animateZoomAt(pos.x, wheelZoomFactor(delta.y), kZoomAnimationSeconds);
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void Ruler::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);

    nvgSave(vg);
    nvgScissor(vg, 0, 0, box.size.x, box.size.y);
    if (strips().markers > 0) {
        nvgSave(vg);
        nvgTranslate(vg, 0, segmentsBottom());
        drawMarkers(vg);
        nvgRestore(vg);
    }
    drawLoop(vg);
    drawPlayheadSegments(vg);
    drawTimeLabels(vg);
    drawOverview(vg);

    // With playheads, the clip's own position means nothing on the canvas: they draw their own lines below.
    double p = loopByPlayheads() ? NAN : source.playhead();
    if (std::isfinite(p)) {
        float x = float(viewport.time.tickToX(p));
        nvgSave(vg);
        nvgTranslate(vg, 0, markersBottom());
        timeline::drawPlayhead(vg, x, timeBottom() - markersBottom(), true);
        nvgRestore(vg);
    }
    double waiting = source.pendingSeek();
    if (std::isfinite(waiting) && slotDraw::blinkOn()) {
        // A click waiting for its beat blinks where it will land, as a queued clip launch blinks.
        float x = float(viewport.time.tickToX(waiting));
        nvgSave(vg);
        nvgTranslate(vg, 0, markersBottom());
        timeline::drawPlayhead(vg, x, timeBottom() - markersBottom(), true, c.queue);
        nvgRestore(vg);
    }
    if (ctx.snapAxis == &viewport && std::isfinite(ctx.snapMark)) {
        // Where the dragged note snaps, while dragging (EDITOR_UX §8).
        float x = float(viewport.time.tickToX(ctx.snapMark));
        nvgBeginPath(vg);
        nvgRect(vg, x - 1, timeBottom() - 7, 2, 7);
        nvgFillColor(vg, c.accent);
        nvgFill(vg);
    }
    nvgRestore(vg);

    nvgBeginPath(vg);
    nvgMoveTo(vg, 0, box.size.y - 0.5f);
    nvgLineTo(vg, box.size.x, box.size.y - 0.5f);
    nvgStrokeColor(vg, c.line1);
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
}

void Ruler::drawMarkers(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    std::vector<Marker> markers = markersPreview ? *markersPreview : source.markers();
    draw::TextStyle text{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.bg0,
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float h = strips().markers;
    for (const Marker& m : markers) {
        float x = std::round(float(viewport.time.tickToX(double(m.position))));
        if (x < -200 || x > box.size.x)
            continue;
        NVGcolor color = m.color ? theme::track(m.color) : c.queue;
        text.color = m.color ? c.onTile : c.ink;
        float width = kMarkerFlagWidth + draw::textWidth(vg, text, m.name) + 6;
        draw::roundedRect(vg, rack::math::Rect(x, 1, width, h - 2), 2, color);
        draw::text(vg, text, x + kMarkerFlagWidth - 2, h / 2, m.name);
    }
}

Ruler::SegmentGrab Ruler::segmentGrabAt(float x, TimelineSource::PlayheadSegment* segment) {
    for (const TimelineSource::PlayheadSegment& sg : source.playheadSegments()) {
        if (!sg.selected)
            continue;
        float x0 = float(viewport.time.tickToX(sg.start)), x1 = float(viewport.time.tickToX(sg.end));
        if (segment)
            *segment = sg;
        // Each grip reaches a little way into the bar, but never past its middle, so a short segment keeps both.
        float inside = std::min(theme::metrics::kSegmentGrip + 6, (x1 - x0) / 2);
        if (x >= x0 - 7 && x <= x0 + inside)
            return SegmentGrab::Start;
        if (x >= x1 - inside && x <= x1 + 7)
            return SegmentGrab::End;
        if (x > x0 && x < x1)
            return SegmentGrab::Move;
    }
    return SegmentGrab::None;
}

void Ruler::drawPlayheadSegments(NVGcontext* vg) {
    float top = 0;
    float h = segmentsBottom();
    if (h <= 0)
        return;
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, h);
    nvgFillColor(vg, theme::colors().bg0);
    nvgFill(vg);
    for (TimelineSource::PlayheadSegment sg : source.playheadSegments()) {
        if (segmentPreview && segmentPreview->id == sg.id)
            sg = *segmentPreview;
        NVGcolor color = theme::playheadColor(sg.color);
        float x0 = float(viewport.time.tickToX(sg.start)), x1 = float(viewport.time.tickToX(sg.end));
        if (!sg.selected) {
            nvgBeginPath(vg);
            nvgRect(vg, x0, top + h - 3, std::max(1.f, x1 - x0), 2);
            nvgFillColor(vg, nvgTransRGBAf(color, 0.7f));
            nvgFill(vg);
            continue;
        }
        // Drawn like the clip loop bar, in the playhead's colour, with solid grips standing out at its ends.
        float y = top + 3, bh = h - 6;
        rack::math::Rect bar(x0, y, std::max(2.f, x1 - x0), bh);
        draw::roundedRect(vg, bar, 2, nvgTransRGBAf(color, 0.35f));
        draw::roundedRectStroke(vg, bar, 2, color, 1);
        float grip = theme::metrics::kSegmentGrip;
        draw::roundedRect(vg, rack::math::Rect(x0 - 2, top + 1, grip, h - 2), 1.5f, color);
        draw::roundedRect(vg, rack::math::Rect(x1 - grip + 2, top + 1, grip, h - 2), 1.5f, color);
        draw::TextStyle label{theme::fonts::uiStrong(), theme::metrics::kTextRuler, theme::colors().text0,
                              NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        float nameX = x0 + grip + 3;
        if (!sg.name.empty() && nameX + draw::textWidth(vg, label, sg.name) < x1 - grip - 3)
            draw::text(vg, label, nameX, y + bh / 2, sg.name);
    }
}

void Ruler::drawLoop(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    float top = markersBottom();
    float h = strips().loop;
    if (h <= 0)
        return;
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, c.bg0);
    nvgFill(vg);

    auto [a, b] = loopPreview ? *loopPreview : std::make_pair(source.loopStart(), source.loopEnd());
    float x0 = float(viewport.time.tickToX(double(a)));
    float x1 = float(viewport.time.tickToX(double(b)));
    NVGcolor color = source.loopOn() ? nvgTransRGBAf(c.accent, 0.6f) : nvgTransRGBAf(c.text2, 0.5f);
    // Opened from a timeline clip, the strip's lower edge holds a second bracket: the span that clip plays, with a
    // handle at its end to drag (Trello, 13 Oct). The loop bar gives it room.
    bool instance = std::isfinite(source.instanceEnd());
    float loopHeight = instance ? h - 7 : h - 4;
    rack::math::Rect bar(x0, top + 2, std::max(1.f, x1 - x0), loopHeight);
    // A locked loop is an outline: it shows where the loop is, but has nothing to grab. With playheads there is
    // no loop to show, only the timeline clip's end.
    if (!loopByPlayheads()) {
        if (source.loopLocked() && source.loopOn()) {
            draw::roundedRect(vg, bar, 2, nvgTransRGBAf(c.accent, 0.2f));
            draw::roundedRectStroke(vg, bar, 2, color, 1);
        } else {
            draw::roundedRect(vg, bar, 2, color);
        }
    }
    if (instance) {
        float s0 = float(viewport.time.tickToX(source.instanceStart()));
        float s1 = float(viewport.time.tickToX(source.instanceEnd()));
        draw::roundedRect(vg, rack::math::Rect(s0, top + h - 4, std::max(1.f, s1 - s0), 3), 1.5f, c.queue);
        draw::roundedRect(vg, instanceTag(), 1.5f, c.queue);
    }
}

rack::math::Rect Ruler::instanceTag() {
    float x = float(viewport.time.tickToX(source.instanceEnd()));
    return rack::math::Rect(x - 3, markersBottom() + 2, 4, strips().loop - 2);
}

void Ruler::drawTimeLabels(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    TimeAxis& t = viewport.time;
    Meter meter = meterPreview ? *meterPreview : source.meter();
    float top = loopBottom();
    float h = strips().time;
    double left = t.left(), right = t.right();

    // Each stretch of one signature counts its own lines from where it starts.
    auto eachLine = [&](bool labels, const std::function<void(Tick, Tick)>& f) {
        for (const Meter::Section& s : meter.all()) {
            Tick origin = std::max<Tick>(s.start, 0);
            double end = s.end == Meter::kNever ? INFINITY : double(s.end);
            if (end < left || double(origin) > right)
                continue;
            GridSpacing g = gridSpacing(t.pxPerTick(), s.sig);
            Tick step = labels ? g.label : g.line;
            Tick first = origin + std::max<Tick>(0, Tick(std::floor((left - double(origin)) / double(step)))) * step;
            for (Tick tick = first; double(tick) <= right && double(tick) < end; tick += step)
                f(tick, step);
        }
    };

    nvgBeginPath(vg);
    eachLine(false, [&](Tick tick, Tick) {
        float x = std::round(float(t.tickToX(double(tick)))) + 0.5f;
        float len = meter.isBarLine(tick) ? h : meter.isBeatLine(tick) ? h * 0.45f : h * 0.25f;
        nvgMoveTo(vg, x, top + h - len);
        nvgLineTo(vg, x, top + h);
    });
    nvgStrokeColor(vg, c.line2);
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);

    draw::TextStyle label{theme::fonts::ui(), theme::metrics::kTextRuler, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
    eachLine(true, [&](Tick tick, Tick step) {
        float x = float(t.tickToX(double(tick)));
        draw::text(vg, label, x + 3, top + 2, timeline::positionLabel(tick, step, meter));
    });

    // The signature chips, right of the bar number where each signature starts.
    meterChips.clear();
    if (!source.hasMeterChanges() || !meter.changes())
        return;
    draw::TextStyle chipText{theme::fonts::ui(), theme::metrics::kTextRuler, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
    float lastRight = -INFINITY;
    const std::vector<Meter::Section>& sections = meter.all();
    for (size_t i = 0; i < sections.size(); i++) {
        Tick at = std::max<Tick>(sections[i].start, 0);
        float x = float(t.tickToX(double(at)));
        std::string beats = std::to_string(sections[i].sig.num), unit = std::to_string(sections[i].sig.den);
        float bar = draw::textWidth(vg, label, std::to_string(meter.barIndex(at) + 1));
        float wb = draw::textWidth(vg, chipText, beats), ws = draw::textWidth(vg, chipText, "/");
        float w = wb + ws + draw::textWidth(vg, chipText, unit) + 6;
        rack::math::Rect r(x + 3 + bar + 3, top + 1, w, std::min(h - 2, 12.f));
        if (r.getRight() < 0 || r.pos.x > box.size.x || r.pos.x < lastRight + 2)
            continue;
        lastRight = r.getRight();
        float split = r.pos.x + 3 + wb + ws / 2;
        draw::roundedRect(vg, r, 2, c.bg2);
        draw::roundedRectStroke(vg, r.shrink(rack::math::Vec(0.5f, 0.5f)), 2, c.line2, 1);
        // The number under the pointer is lit: it is the one a drag or the wheel changes.
        MeterPart lit = meterHover && meterHover->first == at ? meterHover->second : MeterPart::None;
        draw::TextStyle beatsText = chipText, unitText = chipText;
        (lit == MeterPart::Beats ? beatsText : unitText).color = lit == MeterPart::None ? c.text0 : c.accent;
        draw::text(vg, beatsText, r.pos.x + 3, r.pos.y + 1, beats);
        draw::text(vg, {chipText.font, chipText.size, c.text2, chipText.align}, r.pos.x + 3 + wb, r.pos.y + 1, "/");
        draw::text(vg, unitText, r.pos.x + 3 + wb + ws, r.pos.y + 1, unit);
        meterChips.push_back({int(i) - 1, at, sections[i].sig, r, split});
    }
}

const Ruler::MeterChip* Ruler::meterChipAt(rack::math::Vec pos) const {
    for (const MeterChip& chip : meterChips)
        if (chip.rect.grow(rack::math::Vec(2, 2)).contains(pos))
            return &chip;
    return nullptr;
}

Meter Ruler::withMeterAt(const Meter& now, Tick at, TimeSig sig) const {
    TimeSig first = now.base();
    std::vector<MeterChange> changes;
    for (size_t i = 1; i < now.all().size(); i++)
        changes.push_back({now.all()[i].start, now.all()[i].sig});
    if (at <= 0) {
        first = sig;
    } else {
        changes.erase(std::remove_if(changes.begin(), changes.end(), [at](const MeterChange& m) { return m.at == at; }),
                      changes.end());
        changes.push_back({at, sig});
        std::stable_sort(changes.begin(), changes.end(),
                         [](const MeterChange& a, const MeterChange& b) { return a.at < b.at; });
    }
    return Meter(first, changes);
}

void Ruler::setMeterAt(Tick at, TimeSig sig) {
    Meter now = source.meter();
    Meter next = withMeterAt(now, at, sig);
    std::vector<MeterChange> changes;
    for (size_t i = 1; i < next.all().size(); i++)
        changes.push_back({next.all()[i].start, next.all()[i].sig});
    std::string bar = at <= 0 ? "" : " from bar " + std::to_string(now.barIndex(at) + 1);
    source.setMeter(next.base(), std::move(changes), "Set time signature to " + meterText(sig) + bar);
}

void Ruler::startMeterTyping(Tick at) {
    Meter meter = source.meter();
    Tick bar = meter.barLineAtOrBefore(at);
    TimeSig now = meter.at(bar);
    rack::ui::Menu* menu = menus::open();
    menu->addChild(
        menus::label(bar <= 0 ? "Time signature (e.g. 7/8)"
                              : "Time signature from bar " + std::to_string(meter.barIndex(bar) + 1) + " (e.g. 7/8)"));
    auto* field = new MenuTextField(meterText(now), [this, bar, now](const std::string& text) {
        applyTypedMeter(ctx, text, now, [this, bar](TimeSig ts) { setMeterAt(bar, ts); });
    });
    menu->addChild(field);
    APP->event->setSelectedWidget(field);
}

void Ruler::openMeterMenu(int change) {
    Meter meter = source.meter();
    if (change + 1 >= int(meter.all().size()))
        return;
    const Meter::Section& s = meter.all()[size_t(change + 1)];
    Tick at = std::max<Tick>(s.start, 0);
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(meterText(s.sig) + " from bar " + std::to_string(meter.barIndex(at) + 1)));
    menu->addChild(
        menus::item(icons::kEdit, "Type a time signature…", "double-click", [this, at] { startMeterTyping(at); }));
    menu->addChild(menus::item(icons::kDelete, "Remove this change", "", [this, at] {
        Meter now = source.meter();
        std::vector<MeterChange> changes;
        for (size_t i = 1; i < now.all().size(); i++)
            if (now.all()[i].start != at)
                changes.push_back({now.all()[i].start, now.all()[i].sig});
        source.setMeter(now.base(), std::move(changes), "Remove time signature change");
    }));
}

void Ruler::drawOverview(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    float top = timeBottom();
    float h = strips().overview;
    if (h <= 0)
        return;
    double end = overviewEnd();
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, c.bg0);
    nvgFill(vg);

    if (!loopByPlayheads()) {
        float lx0 = float(double(source.loopStart()) / end) * box.size.x;
        float lx1 = float(double(source.loopEnd()) / end) * box.size.x;
        nvgBeginPath(vg);
        nvgRect(vg, lx0, top + h - 2, std::max(1.f, lx1 - lx0), 2);
        nvgFillColor(vg, source.loopOn() ? nvgTransRGBAf(c.accent, 0.6f) : c.line1);
        nvgFill(vg);
    }

    // Neutral, so it never reads as a second loop bar (the loop is the only accent-coloured bar here).
    rack::math::Rect w = overviewWindow();
    draw::roundedRect(vg, w.shrink(rack::math::Vec(0, 1)), 2, nvgTransRGBAf(c.text1, 0.14f));
    draw::roundedRectStroke(vg, w.shrink(rack::math::Vec(0, 1)), 2, c.line2, 1);

    double p = loopByPlayheads() ? NAN : source.playhead();
    if (std::isfinite(p)) {
        float x = float(p / end) * box.size.x;
        nvgBeginPath(vg);
        nvgRect(vg, x, top, 1, h);
        nvgFillColor(vg, c.accent);
        nvgFill(vg);
    }
}

} // namespace tessera
