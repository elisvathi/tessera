#pragma once

#include "../EditorContext.hpp"

#include <rack.hpp>

#include <functional>

namespace tessera {

class EditorPane;
class Splitter;
class FoldedBar;

/// The top pane (launcher or arranger) above, the detail area below, a draggable splitter between them, and either one
/// maximized. The overlay and the in-panel editor both use it, so panes behave the same everywhere. Layout comes from
/// EditorState (topFraction, maximized), so both editors show the same panes.
class PaneStack : public rack::widget::Widget {
  public:
    /// The stack takes ownership of both panes. `minPaneHeight` keeps either pane from collapsing.
    PaneStack(EditorContext& ctx, EditorPane* top, rack::widget::Widget* bottom, float minPaneHeight,
              std::function<void()> onSplitterDoubleClick);

    void layout();
    /// Where the folded pane's bar has its arrow that brings both panes back, in this widget's coordinates.
    rack::math::Rect restoreRect() const;
    /// True while the pointer is on the splitter or dragging it (for the cursor).
    bool splitterActive() const;

  private:
    EditorContext& ctx;
    EditorPane* top;
    rack::widget::Widget* bottom;
    Splitter* splitter;
    FoldedBar* bar; // the folded pane's switch while the other pane is maximised
    float minPaneHeight;
};

} // namespace tessera
