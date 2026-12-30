#include "MeterField.hpp"

#include "../Theme.hpp"
#include "Draw.hpp"
#include "InlineTextField.hpp"

namespace tessera {

TimeSig meterDragged(TimeSig from, MeterPart part, float upPx) {
    int steps = int(upPx / kMeterPxPerStep);
    if (part == MeterPart::Beats)
        return stepBeats(from, steps);
    if (part == MeterPart::Unit)
        return stepBeatUnit(from, steps);
    return from;
}

std::string meterText(TimeSig ts) { return std::to_string(ts.num) + "/" + std::to_string(ts.den); }

void applyTypedMeter(EditorContext& ctx, const std::string& text, TimeSig now,
                     const std::function<void(TimeSig)>& apply) {
    if (std::optional<TimeSig> ts = parseTimeSig(text, now)) {
        if (*ts != now)
            apply(*ts);
        return;
    }
    ctx.toast("Type a time signature like 7/8: 1 to " + std::to_string(kMaxBeatsPerBar) +
              " beats of 1, 2, 4, 8, 16 or 32");
}

MeterPart MeterField::partAt(float x) const {
    if (x < 0 || x > box.size.x)
        return MeterPart::None;
    return x < box.size.x / 2 ? MeterPart::Beats : MeterPart::Unit;
}

void MeterField::draw(const DrawArgs& args) {
    const theme::Palette& c = theme::colors();
    std::optional<TimeSig> now = get();
    if (!now)
        return;
    if (children.empty()) {
        TimeSig ts = preview.value_or(*now);
        float mid = box.size.x / 2;
        // The number being dragged, or else the one under the pointer, sits on its own raised half.
        MeterPart lit = preview ? pressed : hovered;
        if (lit != MeterPart::None) {
            rack::math::Rect half = lit == MeterPart::Beats ? rack::math::Rect(0, 0, mid, box.size.y)
                                                            : rack::math::Rect(mid, 0, box.size.x - mid, box.size.y);
            draw::roundedRect(args.vg, half, theme::metrics::kRadiusControl, preview ? c.line0 : c.bg2);
        }
        float y = box.size.y / 2;
        draw::text(args.vg, {theme::fonts::mono(), 15, c.text0, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE}, mid - 5, y,
                   std::to_string(ts.num));
        draw::text(args.vg, {theme::fonts::mono(), 15, c.text2, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE}, mid, y, "/");
        draw::text(args.vg, {theme::fonts::mono(), 15, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE}, mid + 5, y,
                   std::to_string(ts.den));
    }
    OpaqueWidget::draw(args);
}

void MeterField::step() {
    tip.step();
    OpaqueWidget::step();
}

void MeterField::onEnter(const EnterEvent& e) { tip.enter(); }

void MeterField::onLeave(const LeaveEvent& e) {
    hovered = MeterPart::None;
    tip.leave();
}

void MeterField::onHover(const HoverEvent& e) {
    OpaqueWidget::onHover(e);
    hovered = partAt(e.pos.x);
    if (children.empty())
        ctx.cursor = CursorShape::ResizeV;
}

void MeterField::onButton(const ButtonEvent& e) {
    if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT)
        pressed = partAt(e.pos.x);
    OpaqueWidget::onButton(e);
}

void MeterField::onDragStart(const DragStartEvent& e) {
    std::optional<TimeSig> now = get();
    if (e.button != GLFW_MOUSE_BUTTON_LEFT || !now || pressed == MeterPart::None || !children.empty())
        return;
    tip.leave();
    dragFrom = *now;
    dragUpPx = 0;
    preview = dragFrom;
}

void MeterField::onDragMove(const DragMoveEvent& e) {
    if (!preview)
        return;
    dragUpPx -= e.mouseDelta.y / getAbsoluteZoom();
    preview = meterDragged(dragFrom, pressed, dragUpPx);
}

void MeterField::onDragEnd(const DragEndEvent& e) {
    if (preview && *preview != dragFrom)
        set(*preview);
    preview.reset();
}

void MeterField::onHoverScroll(const HoverScrollEvent& e) {
    e.consume(this);
    std::optional<TimeSig> now = get();
    MeterPart part = partAt(e.pos.x);
    if (!now || part == MeterPart::None || e.scrollDelta.y == 0 || preview || !children.empty())
        return;
    TimeSig next = meterDragged(*now, part, e.scrollDelta.y > 0 ? kMeterPxPerStep : -kMeterPxPerStep);
    if (next != *now)
        set(next);
}

void MeterField::onDoubleClick(const DoubleClickEvent& e) {
    e.consume(this);
    std::optional<TimeSig> now = get();
    if (!now || !children.empty())
        return;
    tip.leave();
    preview.reset();
    EditorContext* c = &ctx;
    std::function<void(TimeSig)> apply = set;
    TimeSig from = *now;
    auto* field = new InlineTextField(
        meterText(from), [c, from, apply](const std::string& text) { applyTypedMeter(*c, text, from, apply); });
    field->box = rack::math::Rect(rack::math::Vec(), box.size);
    addChild(field);
    field->focus();
}

} // namespace tessera
