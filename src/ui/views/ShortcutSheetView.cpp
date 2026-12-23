#include "ShortcutSheetView.hpp"

#include "../Theme.hpp"
#include "../widgets/Draw.hpp"

#include <algorithm>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kMargin = 16, kPad = 28, kHeader = 56;
constexpr float kTitle = 17, kHeading = 13, kLabel = 13, kWhere = 11, kKey = 12;
constexpr float kCapHeight = 19, kCapPad = 6, kCapGap = 3;

} // namespace

void ShortcutSheetView::draw(NVGcontext* vg, Vec bounds) {
    const theme::Palette& c = theme::colors();
    const shortcutSheet::Metrics m;
    float roomX = bounds.x - 2 * (kMargin + kPad), roomY = bounds.y - 2 * kMargin - kHeader - kPad / 2;
    if (roomX < 80 || roomY < 40)
        return;
    if (blocks.empty())
        blocks = shortcutSheet::blocks();
    if (!laidOutFor.equals(bounds)) {
        layout = shortcutSheet::layout(blocks, roomX, roomY);
        laidOutFor = bounds;
    }
    float s = layout.scale;
    float width = (float(layout.columns) * (m.column + m.gap) - m.gap) * s;
    float shown = std::min(layout.height, roomY);
    most = layout.height - shown;
    offset = std::clamp(offset, 0.f, most);

    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, bounds.x, bounds.y);
    nvgFillColor(vg, nvgTransRGBAf(c.bg0, 0.75f));
    nvgFill(vg);
    Vec size(std::min(width + 2 * kPad, bounds.x - 2 * kMargin), shown + kHeader + kPad / 2);
    Rect sheet(bounds.minus(size).div(2), size);
    draw::roundedRect(vg, sheet, theme::metrics::kRadiusControl * 2, c.bg1);
    draw::roundedRectStroke(vg, sheet, theme::metrics::kRadiusControl * 2, c.line1, 1);

    float left = sheet.pos.x + kPad, right = sheet.getRight() - kPad;
    float titleY = sheet.pos.y + kHeader / 2;
    draw::TextStyle title{theme::fonts::uiStrong(), kTitle * s, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, title, left, titleY, "Keyboard shortcuts");
    draw::TextStyle hint{theme::fonts::ui(), kLabel * s, c.text2, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    float titleRight = left + draw::textWidth(vg, title, "Keyboard shortcuts") + 24;
    std::string find = withShortcut("Find a command", Action::FindAnything);
    std::string all = find + "   ·   Any key or a click closes";
    draw::text(vg, hint, right, titleY, draw::textWidth(vg, hint, all) <= right - titleRight ? all : find);

    nvgSave(vg);
    nvgIntersectScissor(vg, sheet.pos.x, sheet.pos.y + kHeader, sheet.size.x, shown);
    nvgTranslate(vg, left, sheet.pos.y + kHeader - offset);
    nvgScale(vg, s, s);
    float y = 0;
    for (size_t i = 0; i < blocks.size(); i++) {
        if (i > 0 && layout.column[i] != layout.column[i - 1])
            y = 0;
        float h = m.height(blocks[i]);
        if ((y + h) * s > offset && y * s < offset + shown)
            drawBlock(vg, blocks[i], float(layout.column[i]) * (m.column + m.gap), y);
        y += h;
    }
    nvgRestore(vg);

    if (most > 0) {
        float bar = std::max(24.f, shown * shown / layout.height);
        float at = sheet.pos.y + kHeader + (shown - bar) * offset / most;
        draw::roundedRect(vg, Rect(sheet.getRight() - 9, at, 4, bar), 2, c.line2);
    }
}

void ShortcutSheetView::drawBlock(NVGcontext* vg, const shortcutSheet::Block& block, float x, float y) {
    const theme::Palette& c = theme::colors();
    const shortcutSheet::Metrics m;
    draw::TextStyle heading{theme::fonts::uiStrong(), kHeading, c.accent, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle label{theme::fonts::ui(), kLabel, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle where{theme::fonts::ui(), kWhere, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle cap{theme::fonts::mono(), kKey, c.text0, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    draw::TextStyle word{theme::fonts::ui(), kLabel, c.text2, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    draw::text(vg, heading, x, y + m.heading / 2 - 2, block.title);
    y += m.heading;
    for (const shortcutSheet::Row& row : block.rows) {
        float cy = y + m.row / 2 + 0.5f;
        // The keys from the right edge, so they line up down the column.
        float at = x + m.column;
        for (auto token = row.keys.rbegin(); token != row.keys.rend(); ++token) {
            const draw::TextStyle& style = token->cap ? cap : word;
            float w = draw::textWidth(vg, style, token->text) + (token->cap ? 2 * kCapPad : 4);
            if (token->cap)
                w = std::max(w, kCapHeight);
            Rect box(at - w, cy - kCapHeight / 2, w, kCapHeight);
            if (token->cap) {
                draw::roundedRect(vg, box, theme::metrics::kRadiusItem, c.bg2);
                draw::roundedRectStroke(vg, box, theme::metrics::kRadiusItem, c.line2, 1);
            }
            draw::text(vg, style, box.getCenter().x, cy, token->text);
            at -= w + kCapGap;
        }
        float room = at - x - 8;
        std::string text = draw::ellipsize(vg, label, row.label, room);
        draw::text(vg, label, x, cy, text);
        float after = draw::textWidth(vg, label, text) + 8;
        if (!row.where.empty() && after + draw::textWidth(vg, where, row.where) <= room)
            draw::text(vg, where, x + after, cy + 0.5f, row.where);
        y += m.row;
    }
}

void ShortcutSheetView::scroll(float pixels) { offset = std::clamp(offset + pixels, 0.f, most); }

} // namespace tessera
