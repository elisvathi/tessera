#include "ShapeHandles.hpp"

#include "../Theme.hpp"
#include "../widgets/Draw.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

using rack::math::Rect;
using rack::math::Vec;

namespace tessera {

namespace {

using Grip = ShapeHandles::Grip;
constexpr float kFineFactor = 0.1f; // Shift: fine values
constexpr float kRateStepPx = 16;   // px up or to the right per cycle, step or change

/// Drags a live shape's grip.
class DragLive : public DragGesture {
  public:
    DragLive(EditorContext& ctx, ShapeDragHost host, Vec press, Grip grip)
        : ctx(ctx), host(std::move(host)), press(press), grip(grip), start(ctx.state().liveShape->shape) {}
    void update(Vec pos, Modifiers mods) override {
        std::optional<LiveCurveShape>& live = ctx.state().liveShape;
        if (!live)
            return;
        curveEdits::LiveShape s = start;
        Tick length = s.part.to - s.part.from;
        switch (grip) {
        case Grip::FadeIn:
            s.fadeIn = std::clamp<Tick>(host.tickAt(pos.x, mods.alt) - s.part.from, 0, length - s.fadeOut);
            break;
        case Grip::FadeOut:
            s.fadeOut = std::clamp<Tick>(s.part.to - host.tickAt(pos.x, mods.alt), 0, length - s.fadeIn);
            break;
        case Grip::Depth: {
            float dy = (press.y - pos.y) / std::max(1.f, host.span) * (mods.shift ? kFineFactor : 1.f);
            s.depth = std::clamp(start.depth + dy, -1.f, 1.f);
            break;
        }
        case Grip::Rate: {
            int least = s.kind == curveEdits::ShapeKind::Steps ? 2 : 1;
            s.rate =
                std::clamp(start.rate + int(std::lround((pos.x - press.x + press.y - pos.y) / kRateStepPx)), least, 64);
            break;
        }
        case Grip::From:
        case Grip::To:
            s = curveEdits::onNewPart(
                s, curveEdits::withEdge(s.part, grip == Grip::From, host.tickAt(pos.x, mods.alt), host.bounds));
            break;
        case Grip::Body:
            // Whole grid steps from where it was, so a part that starts off the grid keeps its place in it.
            s = curveEdits::onNewPart(
                s, curveEdits::movedPart(s.part, host.tickAt(pos.x, mods.alt) - host.tickAt(press.x, mods.alt),
                                         host.bounds));
            break;
        default:
            return;
        }
        live->shape = s;
        if (!(s.part == start.part) || !(host.part == s.part))
            host.pickPart(s.part);
    }
    void commit() override {}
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

} // namespace

std::string beatsText(Tick ticks) {
    char text[32];
    double beats = double(ticks) / double(kPpq);
    snprintf(text, sizeof(text), "%g %s", std::round(beats * 100) / 100,
             std::fabs(beats - 1) < 1e-9 ? "beat" : "beats");
    return text;
}

ShapeHandles::Grip ShapeHandles::pillAt(Vec pos) const {
    const std::pair<const Rect*, Grip> pills[] = {{&scale, Grip::Scale}, {&offset, Grip::Offset},
                                                  {&depth, Grip::Depth}, {&rate, Grip::Rate},
                                                  {&keep, Grip::Keep},   {&cancel, Grip::Cancel}};
    for (const auto& [rect, grip] : pills)
        if (rect->size.x > 0 && rect->contains(pos))
            return grip;
    if (fades) {
        float in = pos.minus(fadeIn).norm(), out = pos.minus(fadeOut).norm();
        if (std::min(in, out) <= theme::metrics::kFadeGripHit)
            return in <= out ? Grip::FadeIn : Grip::FadeOut;
    }
    return Grip::None;
}

ShapeHandles::Grip ShapeHandles::at(Vec pos) const {
    if (Grip pill = pillAt(pos); pill != Grip::None)
        return pill;
    if (band.size.x <= 0 || pos.y < area.pos.y || pos.y > area.getBottom())
        return Grip::None;
    // The edges reach a little outside the band, and inward only as far as leaves a narrow band a body to grab.
    using theme::metrics::kPartEdgeHit;
    float inside = std::min(kPartEdgeHit, band.size.x / 4);
    if (pos.x >= band.pos.x - kPartEdgeHit && pos.x <= band.pos.x + inside)
        return Grip::From;
    if (pos.x >= band.getRight() - inside && pos.x <= band.getRight() + kPartEdgeHit)
        return Grip::To;
    return pos.x > band.pos.x && pos.x < band.getRight() ? Grip::Body : Grip::None;
}

CursorShape gripCursor(ShapeHandles::Grip grip) {
    switch (grip) {
    case Grip::Scale:
    case Grip::Offset:
    case Grip::Depth:
        return CursorShape::ResizeV;
    case Grip::FadeIn:
    case Grip::FadeOut:
    case Grip::From:
    case Grip::To:
        return CursorShape::ResizeH;
    case Grip::Keep:
    case Grip::Cancel:
        return CursorShape::Hand;
    case Grip::Body:
    case Grip::Rate:
        return CursorShape::Move;
    default:
        return CursorShape::Arrow;
    }
}

ShapeHandles layoutHandles(Rect area, const std::function<float(double)>& xOf, const curveEdits::Part* part,
                           const curveEdits::LiveShape* live) {
    using namespace theme::metrics;
    ShapeHandles h;
    h.area = area;
    if (live)
        part = &live->part;
    if (!part || part->empty())
        return h;
    float x0 = xOf(double(part->from)), x1 = xOf(double(part->to));
    h.band = Rect(x0, area.pos.y, x1 - x0, area.size.y);
    h.live = live != nullptr;
    if (x1 < area.pos.x || x0 > area.getRight() || area.size.y < kCurvePillHeight + 2)
        return h; // out of view, or no room
    // The pills in a row from the part's left, kept inside the area so a part near its edge still shows them.
    auto pills = [&](std::initializer_list<std::pair<Rect*, float>> list) {
        float total = -kCurvePillGap;
        for (const auto& p : list)
            total += p.second + kCurvePillGap;
        float least = area.pos.x + 3;
        float x = std::clamp(x0 + 3, least, std::max(least, area.getRight() - total - 3));
        for (const auto& p : list) {
            *p.first = Rect(x, area.pos.y + 3, p.second, kCurvePillHeight);
            x += p.second + kCurvePillGap;
        }
    };
    if (!live) {
        pills({{&h.scale, kScalePill}, {&h.offset, kOffsetPill}});
        return h;
    }
    if (curveEdits::shapeHasRate(live->kind))
        pills({{&h.depth, kDepthPill}, {&h.rate, kRatePill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
    else
        pills({{&h.depth, kDepthPill}, {&h.keep, kKeepPill}, {&h.cancel, kCancelPill}});
    // The fade grips sit low on the part, on the line that shows how the shape grows, clear of the pills.
    h.fades = curveEdits::shapeHasFades(live->kind) && x1 - x0 >= 16 && area.size.y >= kCurvePillHeight + 20;
    float y = area.getBottom() - kFadeRise - 2;
    h.fadeIn = Vec(xOf(double(live->part.from + live->fadeIn)), y);
    h.fadeOut = Vec(xOf(double(live->part.to - live->fadeOut)), y);
    return h;
}

void drawPartBand(NVGcontext* vg, const ShapeHandles& h) {
    if (h.band.size.x <= 0)
        return;
    const theme::Palette& c = theme::colors();
    NVGcolor color = h.live ? c.queue : c.select;
    nvgBeginPath(vg);
    nvgRect(vg, h.band.pos.x, h.area.pos.y, h.band.size.x, h.area.size.y);
    nvgFillColor(vg, nvgTransRGBAf(color, 0.12f));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, h.band.pos.x - 0.5f, h.area.pos.y, 1, h.area.size.y);
    nvgRect(vg, h.band.getRight() - 0.5f, h.area.pos.y, 1, h.area.size.y);
    nvgFillColor(vg, nvgTransRGBAf(color, 0.7f));
    nvgFill(vg);
}

void drawShapeHandles(NVGcontext* vg, const ShapeHandles& h, const curveEdits::LiveShape* live,
                      const std::string& depth) {
    using namespace theme::metrics;
    const theme::Palette& c = theme::colors();
    draw::TextStyle ink{theme::fonts::uiStrong(), kTextRuler, c.ink, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    auto pill = [&](Rect rect, NVGcolor fill, const std::string& label) {
        if (rect.size.x <= 0)
            return;
        draw::roundedRect(vg, rect, rect.size.y / 2, fill);
        if (!label.empty())
            draw::text(vg, ink, rect.getCenter().x, rect.getCenter().y, label);
    };
    pill(h.scale, c.select, "Scale");
    pill(h.offset, c.select, "Offset");
    if (!live)
        return;
    if (h.fades) {
        float low = h.area.getBottom() - 2;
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
        // Each grip says what it is, inside the part, while there is room between the two.
        draw::TextStyle name{theme::fonts::uiStrong(), kTextRuler, c.queue, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        float in = draw::textWidth(vg, name, "Fade in"), out = draw::textWidth(vg, name, "Fade out");
        if (h.fadeOut.x - h.fadeIn.x >= in + out + 6 * kFadeGrip) {
            float gap = kFadeGrip + 4, y = h.fadeIn.y - kFadeGrip - 3;
            draw::text(vg, name, h.fadeIn.x + gap, y, "Fade in");
            draw::text(vg, name, h.fadeOut.x - gap - out, y, "Fade out");
        }
    }
    pill(h.depth, c.queue, "Depth " + depth);
    pill(h.rate, c.queue, curveEdits::rateText(live->kind, live->rate));
    pill(h.keep, c.accent, "Keep");
    pill(h.cancel, c.line1, "");
    if (h.cancel.size.x <= 0)
        return;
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
}

std::unique_ptr<DragGesture> dragLiveShape(EditorContext& ctx, ShapeDragHost host, Vec press, Grip grip) {
    return std::make_unique<DragLive>(ctx, std::move(host), press, grip);
}

std::unique_ptr<DragGesture> dragPartEdge(ShapeDragHost host, bool from) {
    return std::make_unique<DragEdge>(std::move(host), from);
}

} // namespace tessera
