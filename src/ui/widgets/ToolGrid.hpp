#pragma once

#include <rack.hpp>

#include <functional>
#include <string>
#include <vector>

namespace tessera {

/// One icon tool: a toolbox button, or a cell of a menu's icon grid.
struct CurveTool {
    const char* paths; // draw::linePaths
    std::string name;
    std::string tooltip;
    std::function<void()> action;
    std::function<bool()> active;  // lit while true
    std::function<bool()> enabled; // greyed out and inert while false
};

/// Rows of icon tools inside a menu, one row per group, with the name of the one under the pointer below them. A
/// click runs the tool and closes the menu.
class ToolGrid : public rack::ui::MenuEntry {
  public:
    explicit ToolGrid(std::vector<std::vector<CurveTool>> rows);

    void draw(const DrawArgs& args) override;
    void onHover(const HoverEvent& e) override;
    void onLeave(const LeaveEvent& e) override;
    void onButton(const ButtonEvent& e) override;
    void onDragDrop(const DragDropEvent& e) override;

  private:
    /// The tool at `pos`, or nullptr between the icons.
    const CurveTool* toolAt(rack::math::Vec pos) const;

    std::vector<std::vector<CurveTool>> rows;
    const CurveTool* hovered = nullptr;
};

} // namespace tessera
