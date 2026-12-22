#include "EditorPane.hpp"

#include "../Theme.hpp"
#include "../widgets/Draw.hpp"

namespace tessera {

void EditorPane::onButton(const ButtonEvent& e) {
    Widget::onButton(e);
    if (e.action != GLFW_PRESS || !ctx.module())
        return;
    ctx.state().focus = which; // clicking anywhere in a pane focuses it
}

void EditorPane::draw(const DrawArgs& args) {
    Widget::draw(args);
    if (ctx.module() && focused()) {
        rack::math::Rect frame = keyFrame().shrink(rack::math::Vec(0.5f, 0.5f));
        draw::roundedRectStroke(args.vg, frame, 0, nvgTransRGBAf(theme::colors().accent, 0.7f), 1);
    }
}

} // namespace tessera
