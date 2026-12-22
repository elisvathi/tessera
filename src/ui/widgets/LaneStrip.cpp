#include "LaneStrip.hpp"

#include "../Theme.hpp"

namespace tessera {

namespace {

constexpr float kButton = 22;
constexpr float kMargin = 6;

} // namespace

LaneStrip::LaneStrip(EditorContext& ctx, CurveToolboxHost host) : tools(new CurveToolbox(ctx, std::move(host))) {
    addChild(tools);
}

void LaneStrip::layout() {
    tools->box.pos = rack::math::Vec(kMargin, (theme::metrics::kLaneStrip - kButton) / 2);
    tools->layout(std::max(kButton, box.size.x - 2 * kMargin), kButton);
}

float LaneStrip::neededWidth() const { return tools->fullWidth(kButton) + 2 * kMargin; }

void LaneStrip::draw(const DrawArgs& args) {
    const theme::Palette& c = theme::colors();
    nvgSave(args.vg);
    nvgIntersectScissor(args.vg, 0, 0, box.size.x, box.size.y);
    nvgBeginPath(args.vg);
    nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(args.vg, c.bg2);
    nvgFill(args.vg);
    // Its top edge in the accent colour: this lane is the one being edited.
    nvgBeginPath(args.vg);
    nvgRect(args.vg, 0, 0, box.size.x, 1.5f);
    nvgFillColor(args.vg, c.accent);
    nvgFill(args.vg);
    OpaqueWidget::draw(args);
    nvgRestore(args.vg);
}

} // namespace tessera
