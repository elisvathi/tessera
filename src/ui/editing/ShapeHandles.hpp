#pragma once

#include "../../model/CurveEdits.hpp"
#include "../EditorContext.hpp"
#include "../interaction/Gesture.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace tessera {

/// What a picked part of a curve, or a live shape on it, offers to grab: a box that hugs the curve, and a row of chips
/// by it. Every curve editor (lanes, the curves on the notes, the Curve modulator, a zoomed drum hit) lays these out,
/// hits, drags and draws them with this one file, so a wobble has the same handles in the same places wherever it is.
struct ShapeHandles {
    enum class Grip {
        None,
        From,
        To,
        Top,
        Bottom,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        Body,
        Scale,
        Depth,
        Rate,
        FadeIn,
        FadeOut,
        Dice,
        Flip,
        Keep,
        Cancel
    };

    rack::math::Rect area, band, scale, depth, rate, dice, flip, keep, cancel; // empty when not shown
    rack::math::Vec fadeIn, fadeOut;
    float fadeFoot = 0; // the height the fade lines grow from
    bool fades = false;
    bool mirrored = false; // the shape swings both ways, so its fade lines show below too
    bool live = false;
    bool box = false; // the top, the bottom and the corners can be dragged too

    /// What is under `pos`. The box's edges and body come last, so a host can test its points before them.
    Grip at(rack::math::Vec pos) const;
    /// Only the chips and fade dots: what wins over a curve's own points, with any tool.
    Grip chipAt(rack::math::Vec pos) const;
    /// Only the box's squares and its sides. They win over the points too: a picked part has points on its sides.
    Grip frameAt(rack::math::Vec pos) const;
    /// Whether the sides, or the top and bottom, have a square in their middle: a small box has them on its corners.
    bool sidesHaveSquares() const;
    bool topHasSquares() const;
};

/// Says that a click has just added a point to a curve, in any view.
void markPointAdded();
/// Whether a click added one a moment ago. A double-click whose first click did must not add another, nor delete that
/// one.
bool pointJustAdded();

/// The cursor over a grip.
CursorShape gripCursor(ShapeHandles::Grip grip);
/// Whether a grip belongs to the box itself: an edge, a corner or its inside.
bool isBoxGrip(ShapeHandles::Grip grip);

/// What the handles go around: a live shape, else a picked part (both null: nothing), and the heights the curve
/// reaches in it.
struct HandleTarget {
    const curveEdits::Part* part = nullptr;
    const curveEdits::LiveShape* live = nullptr;
    float top = 0, bottom = 0;
    bool box = false;  // one curve and the Select tool: every side of the box can be dragged
    bool many = false; // a live shape over several notes: its fades show by the topmost curve only
    float rest = 0;    // where the curve rests, 0..1
    bool bothWays = false; // the live shape swings above and below the curve in full
};

/// Lays out the handles inside `area`, where the curve is drawn.
ShapeHandles layoutHandles(rack::math::Rect area, const std::function<float(double)>& xOf, const HandleTarget& target);

/// Draws the box's fill and outline under the curve. Call before the curve.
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

/// The drag of a live shape's grip: Depth (up and down), the speed, a fade, an edge of its part, or its
/// body, which moves it in time. The shape stays out of the song, so a drag is no undo step; Keep makes the one step.
/// On the dice it rolls new random values, and on the flip chip it turns the shape round, at once with no drag (null).
/// Ctrl or Shift: a tenth of the way, off the grid, and a Wobble's speed in tenths of a cycle.
std::unique_ptr<DragGesture> dragLiveShape(EditorContext& ctx, ShapeDragHost host, rack::math::Vec press,
                                           ShapeHandles::Grip grip);
/// The drag of a picked part's edge.
std::unique_ptr<DragGesture> dragPartEdge(ShapeDragHost host, bool from);

/// What dragging the box, or its Scale chip, needs on top of that.
struct BoxDragHost {
    ShapeDragHost base;
    curveEdits::Extent extent; // the lowest and highest value in the part, 0..1
    float rest = 0;            // where the curve rests: what Scale moves the values toward
    std::string restText;      // the same in words: "0.00 V", "the note"
    bool stretches = true; // one curve, whose points can move in time; else a drag inside only moves them up or down
    /// The drag as far as the points can go in time before they meet the ones around the box; empty: anywhere.
    std::function<curveEdits::Reshape(const curveEdits::Reshape&)> limit;
    std::function<float(float change)> snapValue;         // whole steps for a change of value; empty: free
    std::function<void(const curveEdits::Reshape&)> show; // previews the drag, its box included
    std::function<void(const curveEdits::Reshape&, const std::string& verb)> keep; // makes it one undo step
    std::function<void()> cancel;                                                  // puts the picked part back
};

/// The drag of the box: top or bottom makes the part taller or flatter from the other side, or from its rest
/// line when it swings both ways (Alt: from the middle), a
/// side stretches it in time, a corner does both (Ctrl on a top corner tilts it), the inside moves it, and the Scale
/// chip scales every curve toward its own rest. Ctrl (but on a top corner) or Shift: fine values. Alt: times off the
/// grid.
std::unique_ptr<DragGesture> dragBox(BoxDragHost host, rack::math::Vec press, ShapeHandles::Grip grip);

/// Lights up the stretches of a curve's line the toolbox button under the mouse would change. `xOf` places a time,
/// `yAt` gives the line's height at an x; only what is between `left` and `right` is drawn.
void drawReach(NVGcontext* vg, const std::vector<curveEdits::Part>& stretches, const std::function<float(double)>& xOf,
               const std::function<float(float x)>& yAt, float left, float right);

/// "1.5 beats": a length for a readout.
std::string beatsText(Tick ticks);

} // namespace tessera
