#pragma once

#include "../../model/ClipAutomation.hpp"
#include "../EditorContext.hpp"
#include "../widgets/HoverTooltip.hpp"

#include <rack.hpp>

#include <functional>
#include <string>
#include <vector>

namespace tessera {

class PianoRollView;
class ToolButton;

/// The bar on top of the piano roll's lower lane (docs/DECISIONS.md §221). Two icons switch the lane between note
/// values and the clip's automation; after them, one chip for each thing that view can show. In the automation view the
/// chips are everything the clip's track can move, whether this clip moves it or not, then the icons that add something
/// to move, and Record.
class LaneBar : public rack::widget::OpaqueWidget {
  public:
    LaneBar(EditorContext& ctx, PianoRollView& owner, std::function<void()> openMore);

    /// Places the chips for the bar's size and what the clip can move now.
    void step() override;
    void draw(const DrawArgs& args) override;
    void onButton(const ButtonEvent& e) override;
    /// Double-click on a note curve's chip renames it.
    void onDoubleClick(const DoubleClickEvent& e) override;
    void onHover(const HoverEvent& e) override;
    void onLeave(const LeaveEvent& e) override;

  private:
    /// One thing to show in the lane.
    struct Chip {
        std::string name;    // as drawn
        std::string tooltip; // the whole name, and what it does
        rack::math::Rect box;
        NoteLane lane = NoteLane::Velocity; // in the note values view
        ClipControl control;                // in the automation view
        float now = 0;                      // where the control is now, 0..1
    };

    bool automation() const;
    std::vector<Chip> noteChips() const;
    std::vector<Chip> controlChips() const;
    bool isShown(const Chip& chip) const;
    /// The chip at `pos`, or -1.
    int chipAt(rack::math::Vec pos) const;
    void pick(const Chip& chip);
    /// Right-click on a chip: a note curve's menu, or a control's lane menu (what drawing does when the clip has no
    /// lane for it). The built-in note values have none.
    void openChipMenu(const Chip& chip);
    void openMidiMenu();
    /// Adds an empty lane on a free AUTO channel, for a jack of Auto Out.
    void addJackLane();

    EditorContext& ctx;
    PianoRollView& owner;
    HoverTooltip tip{""};
    ToolButton *valuesButton, *automationButton;
    ToolButton *knobButton, *midiButton, *jackButton; // add something to move
    ToolButton *moreButton, *recordButton;
    std::vector<Chip> chips;
    std::vector<float> dividers;
    int hovered = -1;
};

} // namespace tessera
