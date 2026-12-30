#pragma once

#include "../interaction/ShortcutSheet.hpp"

#include <rack.hpp>

#include <vector>

namespace tessera {

/// The shortcut sheet over an editor ("?"): every key in groups, in as many columns as the window has room for, with
/// text that grows with the window. In a small window it scrolls.
class ShortcutSheetView {
  public:
    /// Draws the sheet over `bounds`, which starts at 0, 0.
    void draw(NVGcontext* vg, rack::math::Vec bounds);
    /// Scrolls by `pixels`, more than 0 going down.
    void scroll(float pixels);
    /// Whether the sheet is taller than the window.
    bool scrolls() const { return most > 0; }
    /// Goes back to the top, when the sheet closes.
    void reset() { offset = 0; }

  private:
    void drawBlock(NVGcontext* vg, const shortcutSheet::Block& block, float x, float y);

    std::vector<shortcutSheet::Block> blocks;
    shortcutSheet::Layout layout;
    rack::math::Vec laidOutFor;
    float offset = 0, most = 0; // how far it is scrolled, and how far it can be
};

} // namespace tessera
