#pragma once

#include "../../model/DeviceLookup.hpp"
#include "../interaction/InteractiveView.hpp"
#include "../widgets/HoverTooltip.hpp"

#include <optional>
#include <vector>

namespace tessera {

/// An open modulator, two columns right beside the list it was picked in, in room the strip or the device makes for
/// them (docs/DECISIONS.md §163, §250, §266). First its picture over a joined row of cells, one per setting; then
/// "Moves": what it moves and how far, over Map and CV out. A click on its row in the list closes both.
class ModulatorPopover : public InteractiveView {
  public:
    explicit ModulatorPopover(EditorContext& ctx) : InteractiveView(ctx) {}

    /// How wide the two columns of `mod` are.
    static float widthFor(const Modulator& mod);
    /// How much of its left and right edge to hide: the parts of the strip it sits in that scrolled out of sight.
    float clipLeft = 0, clipRight = 0;
    /// Whether a modulator is open.
    bool isOpen() { return modulator() != nullptr; }

    struct Part {
        enum class Kind { Setting, EditCurve, StepBars, RouteAmount, RouteMenu, Map, CvOut, Chance, Menu, Title };
        Kind kind;
        rack::math::Rect rect;
        int index = 0;     // the setting's cell, or the route
        bool first = true; // a cell: whether it starts and ends its row
        bool last = true;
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
    /// What the part under the mouse says on hover: a cell is an icon and a value, so it needs its name there.
    void updateTip();
    std::string tipFor(const Part& p);
    /// Opens the menu of a setting's choices, or the box to type its number, under its cell.
    void openSetting(int param, rack::math::Rect cell);
    /// The ⋯ of a row of what it moves.
    void openRouteMenu(ModulatorId id, int index);
    ParamRef settingRef(int index) const {
        return {ParamRef::Kind::Modulator, ctx.state().openModulator, uint16_t(index)};
    }

    std::vector<Part> parts;
    int hovered = -1;
    HoverTooltip tip{""};
    std::string tipText;
    rack::math::Rect picture;          // over the cells
    float movesX = 0;                  // where the column of what it moves starts
    rack::math::Rect moves;            // its rows
    float scroll = 0, mostScroll = 0;  // that list, when it is longer than its room
};

} // namespace tessera
