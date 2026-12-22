#pragma once

#include "../../model/CurveEdits.hpp"
#include "../EditorContext.hpp"
#include "../interaction/Gesture.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace tessera {

/// What a picked part of a curve, or a live shape on it, offers to grab. Every curve editor (lanes, the curves on the
/// notes, the Curve modulator, a zoomed drum hit) lays these out, hits, drags and draws them with this one file, so
/// a wobble has the same handles in the same places wherever it is.
struct ShapeHandles {
    enum class Grip { None, From, To, Body, Scale, Offset, Depth, Rate, FadeIn, FadeOut, Keep, Cancel };

    rack::math::Rect area, band, scale, offset, depth, rate, keep, cancel; // empty when not shown
    rack::math::Vec fadeIn, fadeOut;
    bool fades = false;
    bool live = false;

    /// What is under `pos`. The part's edges and body come last, so a host can test its points before them.
    Grip at(rack::math::Vec pos) const;
    /// Only the pills and fade grips: what wins over a curve's own points.
    Grip pillAt(rack::math::Vec pos) const;
};

/// The cursor over a grip.
CursorShape gripCursor(ShapeHandles::Grip grip);

/// Lays out the handles of `live`, else of `part` (null: neither), inside `area`, where the curve is drawn.
ShapeHandles layoutHandles(rack::math::Rect area, const std::function<float(double)>& xOf, const curveEdits::Part* part,
                           const curveEdits::LiveShape* live);

/// Draws the part's band under the curve. Call before the curve.
void drawPartBand(NVGcontext* vg, const ShapeHandles& handles);
/// Draws the handles over the curve. `depth` is the live shape's depth in the curve's own units ("+2.50 V").
void drawShapeHandles(NVGcontext* vg, const ShapeHandles& handles, const curveEdits::LiveShape* live,
                      const std::string& depth);

/// What dragging a handle needs from the editor the curve is in.
struct ShapeDragHost {
    std::function<Tick(float x, bool free)> tickAt;        // the time at x, on the grid unless `free`
    std::function<std::string(float depth)> depthText;     // a change of value in the curve's own units
    std::function<void(const curveEdits::Part&)> pickPart; // makes this the picked part
    curveEdits::Part part;                                 // the picked part as the drag starts
    curveEdits::Part bounds;                               // times a part may cover
    float span = 1;                                        // px from the bottom of the range to its top
};

/// The drag of a live shape's grip: Depth (up and down, Shift fine), the speed, a fade, an edge of its part, or its
/// body, which moves it in time. The shape stays out of the song, so a drag is no undo step; Keep makes the one step.
std::unique_ptr<DragGesture> dragLiveShape(EditorContext& ctx, ShapeDragHost host, rack::math::Vec press,
                                           ShapeHandles::Grip grip);
/// The drag of a picked part's edge.
std::unique_ptr<DragGesture> dragPartEdge(ShapeDragHost host, bool from);

/// "1.5 beats": a length for a readout.
std::string beatsText(Tick ticks);

} // namespace tessera
