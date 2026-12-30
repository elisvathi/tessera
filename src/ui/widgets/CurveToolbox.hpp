#pragma once

#include "../../model/CurveEdits.hpp"
#include "../EditorContext.hpp"
#include "../interaction/Shortcuts.hpp"
#include "ToolButton.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tessera {

/// One curve tool: a toolbox button, and a row in menus.
struct CurveTool {
    const char* paths; // draw::linePaths
    std::string name;
    std::string right; // its shortcut, in menus
    std::string tooltip;
    std::function<void()> action;
    std::function<bool()> active;  // lit while true
    std::function<bool()> enabled; // greyed out and inert while false
    std::optional<curveEdits::Change> reach = std::nullopt; // lights up what this change would reach, while hovered
    std::optional<Action> key = std::nullopt;               // the action whose shortcut presses it
};

/// What is picked on the curve a toolbox works on.
struct CurvePicked {
    bool part = false; // a part of time; `points` counts the points in it
    int points = 0;

    /// Whether there is a stretch of time for a shape: a part, or two or more points.
    bool stretch() const { return part || points > 1; }
};

/// What the curve toolbox does in the editor it sits in.
struct CurveToolboxHost {
    CurveTarget target = CurveTarget::Lane;
    std::string backLabel; // the editor's own tools, which the first button goes back to: "Clips", "Notes"; empty: none
    const char* backPaths = nullptr; // an icon in place of those words
    std::string backTooltip; // what going back means there
    std::function<void()> back;
    std::function<void(curveEdits::Change)> change;
    std::function<void()> copy, paste;
    std::function<void(curveEdits::ShapeKind)> shape; // a Shape button: on the part, or armed for a drag
    std::function<void()> settle;                     // before another tool: a live shape becomes points
    std::function<CurvePicked()> picked;              // the picked part or points
    std::function<bool()> hasPoints;                  // the curve has points to change
    std::function<std::optional<CurveType>()> kind;   // the kind of all the picked lines; nothing when they differ
    std::function<std::string()> title;               // optional: the edited curve's name, on a button after back
    std::function<void()> pickTitle;                  // that button: pick another curve
    bool hints = false;                               // says what to do next, in the room after the icons
    std::function<std::string()> whole;               // what a change reaches with no part picked; none: "Whole curve"
    std::string dragOver = "Drag across the curve";   // how a part is picked here, as the help says it
    std::string idleHint; // that text while nothing is picked; empty: the one for a single curve
};

/// The change of the toolbox button under the mouse, when it works on this kind of curve: the curve lights up what
/// that button would change.
std::optional<curveEdits::Change> hoveredChange(EditorContext& ctx, CurveTarget target);

/// The curve tools a host offers, in groups: the tools, the shapes, the changes, the point kinds, and copy, paste and
/// clear. The toolbox and every curve's right-click menu are made from this one list.
std::vector<std::vector<CurveTool>> curveTools(EditorContext& ctx, const CurveToolboxHost& host);

/// Presses the curve tool whose shortcut is `action`, as a click on its button would: greyed out, it does nothing.
/// False when no tool has that shortcut. Every curve editor asks this first with the keys it gets.
bool runCurveShortcut(EditorContext& ctx, const CurveToolboxHost& host, Action action);

/// Where a shape goes when nothing is picked: `pick` picks it, `name` says it ("this bar").
struct ShapeSpot {
    std::string name;
    std::function<void()> pick;
};

/// What a curve's right-click menu is about.
struct CurveMenu {
    std::string name;      // the curve: "Cutoff"
    uint32_t color = 0;    // its track's, 0 for none
    ShapeSpot spot = {};   // with no part picked, where a shape goes: the bar or note under the pointer
    bool forPoint = false; // opened on a point: its own rows come first, and the shapes fold into a submenu
};

/// The title of a curve's right-click menu and what it acts on: "Cutoff · this bar".
void appendCurveTitle(rack::ui::Menu* menu, const CurveToolboxHost& host, const CurveMenu& about);

/// The curve commands of a right-click menu: the shapes one by one, Adjust and Point type as submenus, then copy, paste
/// and clear. The drawing tools stay in the toolbox. A shape goes on `about.spot`, so it lands where you clicked and
/// the next drag keeps its usual meaning.
void appendCurveTools(rack::ui::Menu* menu, EditorContext& ctx, const CurveToolboxHost& host, const CurveMenu& about);

/// The curve toolbox (docs/design/CURVES.md): one strip of icons, the same in every curve editor. While a curve is
/// being edited it takes the place of the editor's own tool strip. Groups that don't fit fold into a "more" menu.
/// The tools always show, and the shapes and point kinds go last.
class CurveToolbox : public rack::widget::Widget {
  public:
    CurveToolbox(EditorContext& ctx, CurveToolboxHost host);

    /// What its buttons do, for the same tools in a right-click menu.
    const CurveToolboxHost& actions() const { return host; }
    /// Places the buttons from the left, each `size` square, folding the groups that don't fit in `width`.
    void layout(float width, float size);
    /// How wide the toolbox is as laid out.
    float usedWidth() const { return used; }
    /// How wide it is with every group showing, for buttons of `size`.
    float fullWidth(float size) const;

    /// Tells the curve which button is under the mouse, so it can light up what that button would change.
    void step() override;
    void draw(const DrawArgs& args) override;

  private:
    /// One icon: its button, and what it is, for the "more" menu.
    struct Item {
        ToolButton* button;
        CurveTool tool;
    };
    /// Icons that fold into the "more" menu together.
    struct Group {
        std::vector<Item> items;
        bool folded = false;
    };

    /// What to do next, for the tool in use: pick a part, choose a shape, drag its handles.
    std::string hint() const;
    /// The "more" menu: the folded groups, as rows with the same icons.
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
