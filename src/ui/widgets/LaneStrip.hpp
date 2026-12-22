#pragma once

#include "CurveToolbox.hpp"

namespace tessera {

/// The strip on top of the track lane being edited: the curve toolbox, right where the curve is
/// (docs/DECISIONS.md §220). It takes every press on it, so none reaches the lanes behind.
class LaneStrip : public rack::widget::OpaqueWidget {
  public:
    LaneStrip(EditorContext& ctx, CurveToolboxHost host);

    /// Lays the toolbox out for the strip's size.
    void layout();
    /// The width that shows every tool.
    float neededWidth() const;

    void draw(const DrawArgs& args) override;

  private:
    CurveToolbox* tools;
};

} // namespace tessera
