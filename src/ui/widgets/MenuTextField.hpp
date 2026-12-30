#pragma once

#include "../Theme.hpp"
#include "Draw.hpp"

#include <rack.hpp>

#include <algorithm>
#include <functional>
#include <string>

namespace tessera {

/// A text field for context menus. The edit is committed once, on Enter or when the menu closes.
class MenuTextField : public rack::ui::TextField {
  public:
    MenuTextField(const std::string& initial, std::function<void(const std::string&)> onCommit)
        : initialText(initial), commitFn(std::move(onCommit)) {
        box.size.x = 180;
        setText(initial);
        selectAll();
    }

    ~MenuTextField() override { commit(); }

    void onSelectKey(const SelectKeyEvent& e) override {
        if (e.action == GLFW_PRESS && (e.key == GLFW_KEY_ENTER || e.key == GLFW_KEY_KP_ENTER)) {
            commit();
            if (auto* overlay = getAncestorOfType<rack::ui::MenuOverlay>())
                overlay->requestDelete();
            e.consume(this);
            return;
        }
        TextField::onSelectKey(e);
    }

    /// Drawn in the editor's colours; Rack's own field is made for its grey menus.
    void draw(const DrawArgs& args) override {
        const theme::Palette& c = theme::colors();
        bool focused = APP->event->getSelectedWidget() == this;
        rack::math::Rect r(rack::math::Vec(), box.size);
        nvgSave(args.vg);
        nvgIntersectScissor(args.vg, 0, 0, box.size.x, box.size.y);
        draw::roundedRect(args.vg, r, theme::metrics::kRadiusControl, c.dark ? c.bg1 : c.bg0);
        draw::roundedRectStroke(args.vg, r.grow(rack::math::Vec(-0.5f, -0.5f)), theme::metrics::kRadiusControl,
                                focused ? c.accent : c.line2, 1);
        bndIconLabelCaret(args.vg, 0, 0, box.size.x, box.size.y, -1, c.text0, theme::metrics::kMenuText,
                          text.empty() && !focused ? placeholder.c_str() : text.c_str(), nvgTransRGBAf(c.accent, 0.45f),
                          focused ? std::min(cursor, selection) : 0, focused ? std::max(cursor, selection) : -1);
        nvgRestore(args.vg);
    }

  private:
    void commit() {
        if (committed)
            return;
        committed = true;
        std::string value = getText();
        if (value != initialText && commitFn)
            commitFn(value);
    }

    std::string initialText;
    std::function<void(const std::string&)> commitFn;
    bool committed = false;
};

} // namespace tessera
