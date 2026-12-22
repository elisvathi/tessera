#include "ToolGrid.hpp"

#include "../Theme.hpp"
#include "Draw.hpp"

#include <algorithm>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kCell = 28;
constexpr float kMargin = 5;
constexpr float kNameRow = 18;

/// Where the icon of `column` in `row` sits.
Rect cellRect(size_t row, size_t column) {
    return Rect(kMargin + float(column) * kCell, kMargin + float(row) * kCell, kCell, kCell);
}

} // namespace

ToolGrid::ToolGrid(std::vector<std::vector<CurveTool>> groups) : rows(std::move(groups)) {
    size_t columns = 0;
    for (const std::vector<CurveTool>& row : rows)
        columns = std::max(columns, row.size());
    box.size = Vec(2 * kMargin + float(columns) * kCell, 2 * kMargin + float(rows.size()) * kCell + kNameRow);
}

const CurveTool* ToolGrid::toolAt(Vec pos) const {
    for (size_t r = 0; r < rows.size(); r++)
        for (size_t i = 0; i < rows[r].size(); i++)
            if (cellRect(r, i).contains(pos))
                return &rows[r][i];
    return nullptr;
}

void ToolGrid::draw(const DrawArgs& args) {
    const theme::Palette& c = theme::colors();
    for (size_t r = 0; r < rows.size(); r++)
        for (size_t i = 0; i < rows[r].size(); i++) {
            const CurveTool& tool = rows[r][i];
            Rect cell = cellRect(r, i);
            bool on = tool.active && tool.active(), usable = !tool.enabled || tool.enabled();
            if (usable && (on || &tool == hovered))
                draw::roundedRect(args.vg, cell.grow(Vec(-1, -1)), theme::metrics::kRadiusItem,
                                  nvgTransRGBAf(c.accent, on ? 0.45f : 0.25f));
            // Rack's menus are dark in every colour scheme, so the icons are light.
            NVGcolor ink = bndGetTheme()->menuItemTheme.textColor;
            draw::linePaths(args.vg, tool.paths, cell.grow(Vec(-4, -4)), nvgTransRGBAf(ink, usable ? 1.f : 0.3f));
        }
    draw::TextStyle style{theme::fonts::ui(), theme::metrics::kTextUi, bndGetTheme()->menuTheme.textColor,
                          NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    if (hovered)
        draw::text(args.vg, style, kMargin + 5, box.size.y - kMargin - kNameRow / 2, hovered->name);
}

void ToolGrid::onHover(const HoverEvent& e) {
    hovered = toolAt(e.pos);
    MenuEntry::onHover(e);
}

void ToolGrid::onLeave(const LeaveEvent& e) {
    hovered = nullptr;
    MenuEntry::onLeave(e);
}

void ToolGrid::onButton(const ButtonEvent& e) {
    // Taken, so the menu stays open between the icons and on a greyed one.
    e.consume(this);
}

void ToolGrid::onDragDrop(const DragDropEvent& e) {
    if (e.origin != this || !hovered || (hovered->enabled && !hovered->enabled()))
        return;
    std::function<void()> action = hovered->action;
    if (auto* overlay = getAncestorOfType<rack::ui::MenuOverlay>())
        overlay->requestDelete();
    if (action)
        action();
}

} // namespace tessera
