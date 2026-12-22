#pragma once

#include "../../model/CurveEdits.hpp"
#include "../EditorContext.hpp"
#include "ToolButton.hpp"

#include <functional>
#include <string>
#include <vector>

namespace tessera {

/// What the curve toolbox does in the editor it sits in.
struct CurveToolboxHost {
    std::string backLabel; // the editor's own tools, which the first button goes back to: "Clips", "Notes"; empty: none
    std::string backTooltip; // what going back means there
    std::function<void()> back;
    std::function<void(curveEdits::Change)> change;
    std::function<void()> copy, paste;
    std::function<void(curveEdits::ShapeKind)> shape; // a Shape button: on the part, or armed for a drag
    std::function<void()> settle;                     // before another tool: a live shape becomes points
    std::function<bool()> hasPart;                    // a part of the curve is picked
    std::function<bool()> hasPoints;                  // the curve has points to change
    std::function<std::string()> title;               // optional: the edited curve's name, on a button after back
    std::function<void()> pickTitle;                  // that button: pick another curve
    bool hints = false;                               // says what to do next, in the room after the icons
    std::string idleHint; // that text while nothing is picked; empty: the one for a single curve
};

/// The curve toolbox (docs/design/CURVES.md): one strip of icons, the same in every curve editor. While a curve is
/// being edited it takes the place of the editor's own tool strip. Groups that don't fit fold into a "more" menu,
/// from the right, so the tools always show.
class CurveToolbox : public rack::widget::Widget {
  public:
    CurveToolbox(EditorContext& ctx, CurveToolboxHost host);

    /// Places the buttons from the left, each `size` square, folding the groups that don't fit in `width`.
    void layout(float width, float size);
    /// How wide the toolbox is as laid out.
    float usedWidth() const { return used; }
    /// How wide it is with every group showing, for buttons of `size`.
    float fullWidth(float size) const;

    void draw(const DrawArgs& args) override;

  private:
    /// One icon: its button, and its name and action for the "more" menu.
    struct Item {
        ToolButton* button;
        std::string name;
        std::function<void()> action;
        std::function<bool()> enabled;
    };
    /// Icons that fold into the "more" menu together.
    struct Group {
        std::vector<Item> items;
        bool folded = false;
    };

    /// A button with a line icon and its menu twin, for the "more" menu.
    Item add(Group& group, const char* paths, const std::string& name, const std::string& tooltip,
             std::function<void()> action, std::function<bool()> active = nullptr,
             std::function<bool()> enabled = nullptr);
    /// What to do next, for the tool in use: pick a part, choose a shape, drag its handles.
    std::string hint() const;
    /// The "more" menu: the folded groups' actions, by name.
    void openMore();

    EditorContext& ctx;
    CurveToolboxHost host;
    ToolButton* backButton;
    ToolButton* titleButton = nullptr; // with host.title: the curve's name, which picks another
    ToolButton* moreButton;
    std::vector<Group> groups;
    std::vector<float> dividers; // x of the line before each group shown after the first
    float used = 0;
};

} // namespace tessera
