#include "ShapeHandles.hpp"

#include "../../model/ShapeMemory.hpp"
#include "../Theme.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "DeviceActions.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <tuple>

using rack::math::Rect;
using rack::math::Vec;

namespace tessera {

namespace {

using Grip = ShapeHandles::Grip;
constexpr float kFineFactor = 0.1f; // Ctrl or Shift: fine values
constexpr float kFineLetGo = 12;    // px the mouse moves after Ctrl or Shift is let go before the drag is coarse again
constexpr float kRateStepPx = 16;   // px up or to the right per step of the speed (curveEdits::draggedRate)
constexpr float kScaleChipPx = 80;  // px up that double the part's height
constexpr float kAxisSlopPx = 6;    // a move in time stays level until the mouse goes this far up or down
constexpr float kSwings = 0.1f;     // a curve this much of its height past its rest, both ways, swings around it
constexpr float kFlat = 1e-3f;      // a curve with less height than this has nothing to scale

/// Where a drag has got to when Ctrl or Shift slows it down. Pressing or letting go of the key moves nothing, so a fine
/// value survives letting go of the key just before the mouse button.
class FineDrag {
  public:
    explicit FineDrag(Vec press) : at(press), last(press) {}
    /// Takes the mouse to `pos`; `fine` is whether the key is down.
    void move(Vec pos, bool fine) {
        if (fine) {
            slow = true;
            letGo = pos;
        } else if (slow && pos.minus(letGo).norm() > kFineLetGo) {
            slow = false;
        }
        at = at.plus(pos.minus(last).mult(slow ? kFineFactor : 1.f));
        last = pos;
    }
    /// Whether the drag is fine now: times then leave the grid.
    bool isFine() const { return slow; }

    Vec at; // where the mouse would be, had it moved this little

  private:
    Vec last, letGo;
    bool slow = false;
};

/// Drags a live shape's grip.
class DragLive : public DragGesture {
  public:
    DragLive(EditorContext& ctx, ShapeDragHost host, Vec press, Grip grip)
        : ctx(ctx), host(std::move(host)), press(press), grip(grip), drag(press), start(ctx.state().liveShape->shape) {}
    void update(Vec mouse, Modifiers mods) override {
        std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (!live)
            return;
        drag.move(mouse, mods.shift || mods.ctrl);
        Vec pos = drag.at;
        bool fine = drag.isFine(), free = mods.alt || fine;
        curveEdits::LiveShape s = start;
        Tick length = s.part.to - s.part.from;
        switch (grip) {
        case Grip::FadeIn:
            s.fadeIn = std::clamp<Tick>(host.tickAt(pos.x, free) - s.part.from, 0, length - s.fadeOut);
            break;
        case Grip::FadeOut:
            s.fadeOut = std::clamp<Tick>(s.part.to - host.tickAt(pos.x, free), 0, length - s.fadeIn);
            break;
        case Grip::Depth: {
            float dy = (press.y - pos.y) / std::max(1.f, host.span);
            s.depth = std::clamp(start.depth + dy, -1.f, 1.f);
            break;
        }
        case Grip::Rate: {
            double by = double(pos.x - press.x + press.y - pos.y) / kRateStepPx;
            // A speed in tenths stays until the drag asks for another.
            double rate = curveEdits::draggedRate(start.rate, by);
            if (fine || std::fabs(rate - start.rate) >= 0.5)
                s.rate = curveEdits::snapRate(s.kind, rate, fine, s.part);
            break;
        }
        case Grip::From:
        case Grip::To:
            s = curveEdits::onNewPart(
                s, curveEdits::withEdge(s.part, grip == Grip::From, host.tickAt(pos.x, free), host.bounds));
            break;
        case Grip::Body:
            // Whole grid steps from where it was, so a part that starts off the grid keeps its place in it.
            s = curveEdits::onNewPart(
                s, curveEdits::movedPart(s.part, host.tickAt(pos.x, free) - host.tickAt(press.x, free), host.bounds));
            break;
        default:
            return;
        }
        live->shape = s;
        if (!(s.part == start.part) || !(host.part == s.part))
            host.pickPart(s.part);
    }
    void commit() override {
        // What was set here is how the next shape of this kind starts.
        const std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (!live || live->shape == start)
            return;
        if (grip == Grip::Depth)
            shapeMemory().remember(*live, ShapeMemory::Setting::Depth);
        else if (grip == Grip::Rate)
            shapeMemory().remember(*live, ShapeMemory::Setting::Rate);
        else if (grip == Grip::FadeIn || grip == Grip::FadeOut)
            shapeMemory().remember(*live, ShapeMemory::Setting::Fades);
    }
    void cancel() override {
        if (!ctx.state().liveShape)
            return;
        ctx.state().liveShape->shape = start;
        host.pickPart(host.part);
    }
    std::string readout() const override {
        if (!ctx.state().liveShape)
            return "";
        const curveEdits::LiveShape& s = ctx.state().liveShape->shape;
        switch (grip) {
        case Grip::FadeIn:
            return "Fade in " + beatsText(s.fadeIn);
        case Grip::FadeOut:
            return "Fade out " + beatsText(s.fadeOut);
        case Grip::Depth:
            return "Depth " + host.depthText(s.depth);
        case Grip::Rate:
            return curveEdits::rateText(s.kind, s.rate);
        default:
            return std::string(curveEdits::shapeName(s.kind)) + " on " + beatsText(s.part.to - s.part.from);
        }
    }
    CursorShape cursor() const override { return gripCursor(grip); }

  private:
    EditorContext& ctx;
    ShapeDragHost host;
    Vec press;
    Grip grip;
    FineDrag drag;
    curveEdits::LiveShape start;
};

/// Drags an edge of the picked part.
class DragEdge : public DragGesture {
  public:
    DragEdge(ShapeDragHost host, bool from) : host(std::move(host)), from(from), part(this->host.part) {}
    void update(Vec pos, Modifiers mods) override {
        part = curveEdits::withEdge(host.part, from, host.tickAt(pos.x, mods.alt), host.bounds);
        host.pickPart(part);
    }
    void commit() override {}
    void cancel() override { host.pickPart(host.part); }
    std::string readout() const override { return beatsText(part.to - part.from); }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    ShapeDragHost host;
    bool from;
    curveEdits::Part part;
};

/// Drags the box, or its Scale chip.
class DragBox : public DragGesture {
  public:
    DragBox(BoxDragHost host, Vec press, Grip grip) : host(std::move(host)), press(press), grip(grip), drag(press) {
        r.from = r.to = this->host.base.part;
    }
    void update(Vec pos, Modifiers mods) override {
        const ShapeDragHost& base = host.base;
        r = curveEdits::Reshape();
        r.from = r.to = base.part;
        bool top = grip == Grip::Top || grip == Grip::TopLeft || grip == Grip::TopRight;
        bool bottom = grip == Grip::Bottom || grip == Grip::BottomLeft || grip == Grip::BottomRight;
        bool left = grip == Grip::From || grip == Grip::TopLeft || grip == Grip::BottomLeft;
        bool right = grip == Grip::To || grip == Grip::TopRight || grip == Grip::BottomRight;
        tilting = top && (left || right) && mods.ctrl;
        // Only values go fine here: the times keep to the mouse. On a top corner Ctrl tilts instead.
        drag.move(pos, mods.shift || (mods.ctrl && !(top && (left || right))));
        float up = press.y - drag.at.y;
        change = up / std::max(1.f, base.span);
        if (grip == Grip::Scale) {
            r.anchor = host.rest;
            r.startFactor = r.endFactor = std::max(0.f, 1 + up / kScaleChipPx);
        } else if (grip == Grip::Body) {
            if (host.stretches)
                // Whole grid steps from where it was, so a part that starts off the grid keeps its place in it.
                r.to = curveEdits::movedPart(r.from, base.tickAt(pos.x, mods.alt) - base.tickAt(press.x, mods.alt),
                                             base.bounds);
            lifted = lifted || !host.stretches || std::fabs(pos.y - press.y) > kAxisSlopPx;
            if (lifted)
                r.offset = host.snapValue && !mods.alt ? host.snapValue(change) : change;
        } else if (top || bottom) {
            scaleTo(top, mods.alt && !left && !right, left);
        }
        if ((left || right) && !tilting)
            r.to = curveEdits::withEdge(r.from, left, base.tickAt(pos.x, mods.alt), base.bounds);
        if (host.limit)
            r = host.limit(r);
        host.show(r);
    }
    void commit() override {
        bool time = !(r.to == r.from);
        bool shaped = r.startFactor != 1 || r.endFactor != 1;
        host.keep(r, tilting                                    ? "Tilt"
                     : grip == Grip::Body || (!time && !shaped) ? "Move"
                     : shaped                                   ? "Scale"
                                                                : "Stretch");
    }
    void cancel() override { host.cancel(); }
    std::string readout() const override {
        char text[48];
        std::string out;
        auto add = [&](const std::string& s) { out += (out.empty() ? "" : "   ") + s; };
        if (tilting) {
            snprintf(text, sizeof(text), "Tilt %.0f%%",
                     double(grip == Grip::TopLeft ? r.startFactor : r.endFactor) * 100);
            return text;
        }
        if (r.startFactor != 1 || grip == Grip::Scale) {
            snprintf(text, sizeof(text), "Scale %.0f%%", double(r.startFactor) * 100);
            add(grip == Grip::Scale ? text + (" toward " + host.restText) : std::string(text));
        }
        if (r.offset != 0)
            add(host.base.depthText(r.offset));
        if (grip == Grip::Body && !(r.to == r.from))
            add((r.to.from > r.from.from ? "+" : "") + beatsText(r.to.from - r.from.from));
        else if (!(r.to == r.from))
            add(beatsText(r.to.to - r.to.from));
        return out;
    }
    CursorShape cursor() const override { return gripCursor(grip); }

  private:
    /// Moves the top (or bottom) of the part by `change`, holding its other side; `middle` holds its middle. A part
    /// that swings both ways holds its rest line, so a vibrato stays centred on its note. A flat part has no height to
    /// scale, so it moves instead.
    void scaleTo(bool top, bool middle, bool left) {
        float lo = host.extent.lo, hi = host.extent.hi, height = hi - lo;
        if (height < kFlat) {
            r.offset = change;
            tilting = false;
            return;
        }
        r.anchor = middle ? (lo + hi) / 2 : top ? lo : hi;
        if (!middle && std::min(hi - host.rest, host.rest - lo) > height * kSwings)
            r.anchor = host.rest;
        float reach = top ? hi - r.anchor : r.anchor - lo; // from what is held to the side being dragged
        float factor = std::max(0.f, 1 + (top ? change : -change) / reach);
        r.startFactor = tilting && !left ? 1 : factor;
        r.endFactor = tilting && left ? 1 : factor;
    }

    BoxDragHost host;
    Vec press;
    Grip grip;
    FineDrag drag;
    curveEdits::Reshape r;
    float change = 0;
    bool lifted = false, tilting = false;
};

/// A dashed straight line.
void dashed(NVGcontext* vg, Vec a, Vec b) {
    constexpr float kDash = 3.5f, kGap = 3;
    Vec d = b.minus(a);
    float length = d.norm();
    int dashes = int(length / (kDash + kGap)) + 1;
    if (!(length > 1) || dashes > 400)
        return;
    d = d.div(length);
    for (int i = 0; i < dashes; i++) {
        float at = float(i) * (kDash + kGap);
        Vec p = a.plus(d.mult(at)), q = a.plus(d.mult(std::min(length, at + kDash)));
        nvgMoveTo(vg, p.x, p.y);
        nvgLineTo(vg, q.x, q.y);
    }
}

/// The icon of a kind of shape, as on its toolbox button.
const char* shapeIcon(curveEdits::ShapeKind kind) {
    using K = curveEdits::ShapeKind;
    return kind == K::Wobble  ? icons::kWobble
           : kind == K::Ramp  ? icons::kRamp
           : kind == K::Swell ? icons::kSwell
           : kind == K::Steps ? icons::kSteps
           : kind == K::Fade  ? icons::kFade
                              : icons::kJitter;
}

} // namespace

void drawReach(NVGcontext* vg, const std::vector<curveEdits::Part>& stretches, const std::function<float(double)>& xOf,
               const std::function<float(float x)>& yAt, float left, float right) {
    if (stretches.empty())
        return;
    NVGcolor color = theme::colors().select;
    nvgSave(vg);
    nvgLineJoin(vg, NVG_ROUND);
    nvgLineCap(vg, NVG_ROUND);
    nvgBeginPath(vg);
    for (const curveEdits::Part& s : stretches)
        draw::sampleSpan(xOf(double(s.from)), xOf(double(s.to)), left, right, 1,
                         [&](float x, bool first) { first ? nvgMoveTo(vg, x, yAt(x)) : nvgLineTo(vg, x, yAt(x)); });
    // A soft wide line under a clear one: it stands out over the curve's own colour.
    nvgStrokeColor(vg, nvgTransRGBAf(color, 0.3f));
    nvgStrokeWidth(vg, theme::metrics::kReachGlow);
    nvgStroke(vg);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, theme::metrics::kReachLine);
    nvgStroke(vg);
    nvgRestore(vg);
}

std::string beatsText(Tick ticks) {
    char text[32];
    double beats = double(ticks) / double(kPpq);
    snprintf(text, sizeof(text), "%g %s", std::round(beats * 100) / 100,
             std::fabs(beats - 1) < 1e-9 ? "beat" : "beats");
    return text;
}

static double pointAddedAt = -1; // seconds, Rack's clock

void markPointAdded() { pointAddedAt = rack::system::getTime(); }

bool pointJustAdded() {
    constexpr double kDoubleClick = 0.6; // longer than Rack's own, for the time the first click took
    return pointAddedAt >= 0 && rack::system::getTime() - pointAddedAt < kDoubleClick;
}

ShapeHandles::Grip ShapeHandles::chipAt(Vec pos) const {
    const std::pair<const Rect*, Grip> chips[] = {{&scale, Grip::Scale},  {&depth, Grip::Depth}, {&rate, Grip::Rate},
                                                  {&dice, Grip::Dice},    {&flip, Grip::Flip},   {&keep, Grip::Keep},
                                                  {&cancel, Grip::Cancel}};
    for (const auto& [rect, grip] : chips)
        if (rect->size.x > 0 && rect->contains(pos))
            return grip;
    if (fades) {
        float in = pos.minus(fadeIn).norm(), out = pos.minus(fadeOut).norm();
        if (std::min(in, out) <= theme::metrics::kFadeDotHit)
            return in <= out ? Grip::FadeIn : Grip::FadeOut;
    }
    return Grip::None;
}

ShapeHandles::Grip ShapeHandles::frameAt(Vec pos) const {
    if (!box || band.size.x <= 0)
        return Grip::None;
    using namespace theme::metrics;
    float l = band.pos.x, r = band.getRight(), t = band.pos.y, b = band.getBottom();
    auto nearby = [&](float x, float y) {
        return std::fabs(pos.x - x) <= kCurveBoxHit && std::fabs(pos.y - y) <= kCurveBoxHit;
    };
    const std::tuple<float, float, Grip> corners[] = {
        {l, t, Grip::TopLeft}, {r, t, Grip::TopRight}, {l, b, Grip::BottomLeft}, {r, b, Grip::BottomRight}};
    for (const auto& [x, y, grip] : corners)
        if (nearby(x, y))
            return grip;
    if (sidesHaveSquares() && nearby(l, (t + b) / 2))
        return Grip::From;
    if (sidesHaveSquares() && nearby(r, (t + b) / 2))
        return Grip::To;
    if (topHasSquares() && nearby((l + r) / 2, t))
        return Grip::Top;
    if (topHasSquares() && nearby((l + r) / 2, b))
        return Grip::Bottom;
    float in = std::min(kPartEdgeHit, band.size.x / 4);
    if (pos.y < t || pos.y > b)
        return Grip::None;
    if (pos.x >= l - kPartEdgeHit && pos.x <= l + in)
        return Grip::From;
    return pos.x >= r - in && pos.x <= r + kPartEdgeHit ? Grip::To : Grip::None;
}

bool ShapeHandles::sidesHaveSquares() const {
    return live || (box && band.size.y >= 4 * theme::metrics::kCurveBoxHandle);
}

bool ShapeHandles::topHasSquares() const { return box && band.size.x >= 4 * theme::metrics::kCurveBoxHandle; }

ShapeHandles::Grip ShapeHandles::at(Vec pos) const {
    if (Grip chip = chipAt(pos); chip != Grip::None)
        return chip;
    if (band.size.x <= 0)
        return Grip::None;
    if (Grip frame = frameAt(pos); frame != Grip::None)
        return frame;
    using theme::metrics::kPartEdgeHit;
    float l = band.pos.x, r = band.getRight(), t = band.pos.y, b = band.getBottom();
    // The edges reach a little outside the box, and inward only as far as leaves a small box a body to grab.
    float inX = std::min(kPartEdgeHit, band.size.x / 4), inY = std::min(kPartEdgeHit, band.size.y / 4);
    if (pos.y < t - kPartEdgeHit || pos.y > b + kPartEdgeHit || pos.x < l - kPartEdgeHit || pos.x > r + kPartEdgeHit)
        return Grip::None;
    if (pos.y >= t && pos.y <= b) {
        if (pos.x <= l + inX)
            return Grip::From;
        if (pos.x >= r - inX)
            return Grip::To;
    }
    if (pos.x < l || pos.x > r)
        return Grip::None;
    if (box && pos.y <= t + inY)
        return Grip::Top;
    if (box && pos.y >= b - inY)
        return Grip::Bottom;
    return pos.y >= t && pos.y <= b ? Grip::Body : Grip::None;
}

bool isBoxGrip(ShapeHandles::Grip grip) {
    switch (grip) {
    case Grip::From:
    case Grip::To:
    case Grip::Top:
    case Grip::Bottom:
    case Grip::TopLeft:
    case Grip::TopRight:
    case Grip::BottomLeft:
    case Grip::BottomRight:
    case Grip::Body:
        return true;
    default:
        return false;
    }
}

CursorShape gripCursor(ShapeHandles::Grip grip) {
    switch (grip) {
    case Grip::Scale:
    case Grip::Depth:
    case Grip::Top:
    case Grip::Bottom:
        return CursorShape::ResizeV;
    case Grip::FadeIn:
    case Grip::FadeOut:
    case Grip::From:
    case Grip::To:
        return CursorShape::ResizeH;
    case Grip::Dice:
    case Grip::Flip:
    case Grip::Keep:
    case Grip::Cancel:
        return CursorShape::Hand;
    case Grip::TopLeft:
    case Grip::BottomRight:
    case Grip::TopRight:
    case Grip::BottomLeft:
    case Grip::Body:
    case Grip::Rate:
        return CursorShape::Move;
    default:
        return CursorShape::Arrow;
    }
}

ShapeHandles layoutHandles(Rect area, const std::function<float(double)>& xOf, const HandleTarget& target) {
    using namespace theme::metrics;
    ShapeHandles h;
    h.area = area;
    const curveEdits::LiveShape* live = target.live;
    const curveEdits::Part* part = live ? &live->part : target.part;
    if (!part || part->empty())
        return h;
    float x0 = xOf(double(part->from)), x1 = xOf(double(part->to));
    // The box hugs the curve; a curve that runs out of the view takes the box to its edge, not past it.
    float inset = live ? kFadeDot + 1 : kCurveBoxHandle / 2 + 1; // its dots and squares stay whole there
    float least = area.pos.y + inset, most = area.getBottom() - inset;
    float top = std::clamp(target.top - kCurveBoxPad, least, std::max(least, most - 2 * kCurveBoxPad));
    float bottom = std::clamp(target.bottom + kCurveBoxPad, std::min(most, top + 2 * kCurveBoxPad), most);
    h.band = Rect(x0, top, x1 - x0, bottom - top);
    h.live = live != nullptr;
    h.box = target.box && !live;
    if (x1 < area.pos.x || x0 > area.getRight() || area.size.y < kCurveChipHeight + 2)
        return h; // out of view, or no room
    // The chips sit above the box, else below it. In a low lane, where neither fits, they go beside it, and over its
    // top only when it leaves no room there either.
    constexpr float kAway = 6;
    float y = top - kAway - kCurveChipHeight;
    bool over = false;
    auto chips = [&](std::initializer_list<std::pair<Rect*, float>> list) {
        float total = -kCurveChipGap;
        for (const auto& p : list)
            total += p.second + kCurveChipGap;
        float x = x0, first = area.pos.x + 3, last = area.getRight() - total - 3;
        if (y < area.pos.y + 2)
            y = bottom + kAway;
        if (y + kCurveChipHeight > area.getBottom() - 2) {
            y = std::clamp((top + bottom - kCurveChipHeight) / 2, area.pos.y + 2,
                           std::max(area.pos.y + 2, area.getBottom() - kCurveChipHeight - 2));
            if (x1 + 2 * kAway <= last)
                x = x1 + 2 * kAway;
            else if (x0 - 2 * kAway - total >= first)
                x = x0 - 2 * kAway - total;
            else {
                over = true;
                x = x0 + kAway;
                y = area.pos.y + 3;
            }
        }
        x = std::clamp(x, first, std::max(first, last));
        for (const auto& p : list) {
            *p.first = Rect(x, y, p.second, kCurveChipHeight);
            x += p.second + kCurveChipGap;
        }
    };
    if (!live) {
        chips({{&h.scale, kScaleChip}});
        return h;
    }
    if (live->kind == curveEdits::ShapeKind::Jitter)
        chips({{&h.depth, kDepthChip},
               {&h.rate, kRateChip},
               {&h.dice, kCurveChipIcon + 10},
               {&h.keep, kKeepChip},
               {&h.cancel, kDiscardChip}});
    else if (live->kind == curveEdits::ShapeKind::Steps)
        chips({{&h.depth, kDepthChip},
               {&h.flip, kCurveChipIcon + 10},
               {&h.rate, kRateChip},
               {&h.keep, kKeepChip},
               {&h.cancel, kDiscardChip}});
    else if (curveEdits::shapeHasDirection(live->kind))
        chips(
            {{&h.depth, kDepthChip}, {&h.flip, kCurveChipIcon + 10}, {&h.keep, kKeepChip}, {&h.cancel, kDiscardChip}});
    else if (!curveEdits::shapeHasDepth(live->kind))
        chips({{&h.keep, kKeepChip}, {&h.cancel, kDiscardChip}});
    else if (curveEdits::shapeHasRate(live->kind))
        chips({{&h.depth, kDepthChip}, {&h.rate, kRateChip}, {&h.keep, kKeepChip}, {&h.cancel, kDiscardChip}});
    else
        chips({{&h.depth, kDepthChip}, {&h.keep, kKeepChip}, {&h.cancel, kDiscardChip}});
    // The fade dots ride the box's top edge, or its bottom one where the chips cover the top.
    h.fades = curveEdits::shapeHasFades(live->kind) && x1 - x0 >= 16;
    float dotY = over ? bottom : top;
    h.mirrored = target.bothWays && !target.many;
    float height = target.many ? std::min(16.f, bottom - top) : h.mirrored ? (bottom - top) / 2 : bottom - top;
    h.fadeFoot = over ? dotY - height : dotY + height;
    h.fadeIn = Vec(xOf(double(live->part.from + live->fadeIn)), dotY);
    h.fadeOut = Vec(xOf(double(live->part.to - live->fadeOut)), dotY);
    return h;
}

void drawPartBand(NVGcontext* vg, const ShapeHandles& h) {
    if (h.band.size.x <= 0)
        return;
    const theme::Palette& c = theme::colors();
    NVGcolor color = h.live ? c.queue : c.select;
    nvgBeginPath(vg);
    nvgRect(vg, h.band.pos.x, h.band.pos.y, h.band.size.x, h.band.size.y);
    nvgFillColor(vg, nvgTransRGBAf(color, 0.1f));
    nvgFill(vg);
    nvgStrokeColor(vg, nvgTransRGBAf(color, 0.85f));
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
}

void drawShapeHandles(NVGcontext* vg, const ShapeHandles& h, const curveEdits::LiveShape* live,
                      const std::string& depth) {
    using namespace theme::metrics;
    const theme::Palette& c = theme::colors();
    if (h.band.size.x <= 0)
        return;
    NVGcolor color = h.live ? c.queue : c.select;
    auto chip = [&](Rect r, const char* icon, const std::string& label, NVGcolor fill, NVGcolor ink, bool edge) {
        if (r.size.x <= 0)
            return;
        draw::roundedRect(vg, r, 5, fill);
        if (edge)
            draw::roundedRectStroke(vg, r, 5, nvgTransRGBAf(color, 0.55f), 1);
        draw::linePaths(vg, icon,
                        Rect(r.pos.x + 5, r.getCenter().y - kCurveChipIcon / 2, kCurveChipIcon, kCurveChipIcon), ink);
        draw::TextStyle style{theme::fonts::uiStrong(), kTextRuler, ink, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        draw::text(vg, style, r.pos.x + kCurveChipIcon + 9, r.getCenter().y, label);
    };
    auto square = [&](float x, float y) {
        Rect r(x - kCurveBoxHandle / 2, y - kCurveBoxHandle / 2, kCurveBoxHandle, kCurveBoxHandle);
        draw::roundedRect(vg, r, 1.5f, c.text0);
        draw::roundedRectStroke(vg, r, 1.5f, color, 1);
    };
    if (h.live && h.fades) {
        // How the shape grows and shrinks, as a dashed outline up to the dots.
        nvgBeginPath(vg);
        float l = h.band.pos.x, r = h.band.getRight();
        dashed(vg, Vec(l, h.fadeFoot), h.fadeIn);
        dashed(vg, h.fadeOut, Vec(r, h.fadeFoot));
        if (h.mirrored) {
            float other = 2 * h.fadeFoot - h.fadeIn.y;
            dashed(vg, Vec(l, h.fadeFoot), Vec(h.fadeIn.x, other));
            dashed(vg, Vec(h.fadeOut.x, other), Vec(r, h.fadeFoot));
        }
        nvgStrokeColor(vg, nvgTransRGBAf(color, 0.8f));
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
    float l = h.band.pos.x, r = h.band.getRight(), t = h.band.pos.y, b = h.band.getBottom();
    if (h.sidesHaveSquares())
        for (float x : {l, r})
            square(x, (t + b) / 2);
    if (h.box) {
        for (float y : {t, b}) {
            square(l, y);
            square(r, y);
            if (h.topHasSquares())
                square((l + r) / 2, y);
        }
    }
    if (h.live && h.fades)
        for (Vec dot : {h.fadeIn, h.fadeOut}) {
            nvgBeginPath(vg);
            nvgCircle(vg, dot.x, dot.y, kFadeDot);
            nvgFillColor(vg, color);
            nvgFill(vg);
            nvgStrokeColor(vg, c.bg0);
            nvgStrokeWidth(vg, 1.5f);
            nvgStroke(vg);
        }
    chip(h.scale, icons::kRange, "Scale", c.bg2, c.text0, true);
    if (!live)
        return;
    chip(h.depth, icons::kRange, depth, c.bg2, c.text0, true);
    chip(h.rate, shapeIcon(live->kind), curveEdits::rateNumber(live->rate), c.bg2, c.text0, true);
    // It shows the way the shape goes now; a click turns it round.
    chip(h.flip, live->falling ? icons::kRampDown : icons::kRamp, "", c.bg2, c.text0, true);
    chip(h.dice, icons::kDice, "", c.bg2, c.text0, true);
    chip(h.keep, icons::kCheck, "Keep", c.play, c.ink, false);
    chip(h.cancel, icons::kClear, "Discard", c.bg2, c.text0, true);
}

std::unique_ptr<DragGesture> dragLiveShape(EditorContext& ctx, ShapeDragHost host, Vec press, Grip grip) {
    if (grip == Grip::Dice) {
        if (std::optional<LiveCurveShape>& live = ctx.state().liveShape)
            live->shape.seed = deviceActions::freshRoll();
        return nullptr;
    }
    if (grip == Grip::Flip) {
        if (std::optional<LiveCurveShape>& live = ctx.state().liveShape) {
            live->shape.falling = !live->shape.falling;
            shapeMemory().remember(*live, ShapeMemory::Setting::Direction);
        }
        return nullptr;
    }
    return std::make_unique<DragLive>(ctx, std::move(host), press, grip);
}

std::unique_ptr<DragGesture> dragBox(BoxDragHost host, Vec press, Grip grip) {
    return std::make_unique<DragBox>(std::move(host), press, grip);
}

std::unique_ptr<DragGesture> dragPartEdge(ShapeDragHost host, bool from) {
    return std::make_unique<DragEdge>(std::move(host), from);
}

} // namespace tessera
