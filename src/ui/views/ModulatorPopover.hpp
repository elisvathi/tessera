#pragma once

#include "../../model/DeviceLookup.hpp"
#include "../interaction/InteractiveView.hpp"

#include <optional>
#include <vector>

namespace tessera {

/// A modulator's settings, opened from its row in the device strip: a panel right of the row's section or device, in
/// room the strip makes for it (docs/DECISIONS.md §163, §240). It is as low as the strip, so everything flows sideways:
/// the modulator's settings (and the Steps editor for Steps), then what it moves and how far, with Map to settings and
/// CV out.
class ModulatorPopover : public InteractiveView {
  public:
    explicit ModulatorPopover(EditorContext& ctx) : InteractiveView(ctx) {}

    /// How wide the settings of `mod` are in a strip `height` tall.
    static float widthFor(const Modulator& mod, float height);
    /// How much of its left and right edge to hide: the parts of the strip it sits in that scrolled out of sight.
    float clipLeft = 0, clipRight = 0;
    /// Whether a modulator is open.
    bool isOpen() { return modulator() != nullptr; }

    struct Part {
        enum class Kind { Close, Setting, StepBars, RouteAmount, RouteMenu, Map, CvOut, DiceRoll, DiceFixed, DiceNew };
        Kind kind;
        rack::math::Rect rect;
        int index = 0; // the setting or the route
    };

    // What running gestures show before they are committed.
    std::optional<std::pair<int, float>> settingPreview; // setting index, value
    std::optional<std::pair<int, float>> amountPreview;  // route index, amount
    std::optional<std::vector<float>> stepsPreview;

    void step() override;

  protected:
    std::unique_ptr<DragGesture> startGesture(rack::math::Vec pos, int button, Modifiers mods) override;
    void click(rack::math::Vec pos, int button, Modifiers mods) override;
    void doubleClick(rack::math::Vec pos, Modifiers mods) override;
    CursorShape hoverCursor(rack::math::Vec pos, Modifiers mods) override;
    void wheel(rack::math::Vec pos, rack::math::Vec delta, Modifiers mods) override;
    void drawView(const DrawArgs& args) override;

  private:
    const Modulator* modulator(ModulatorPlace* place = nullptr);
    void layoutParts();
    const Part* partAt(rack::math::Vec pos) const;
    /// The ⋯ of a row of what it moves. No remove button there: it sat right under the ◂ that closes the settings.
    void openRouteMenu(ModulatorId id, int index);
    ParamRef settingRef(int index) const {
        return {ParamRef::Kind::Modulator, ctx.state().openModulator, uint16_t(index)};
    }

    std::vector<Part> parts;
    int hovered = -1;
    float movesX = 0, movesBottom = 0; // where the list of what it moves starts, and ends above its buttons
    float scroll = 0, mostScroll = 0;  // that list, when it is longer than its room
};

} // namespace tessera
