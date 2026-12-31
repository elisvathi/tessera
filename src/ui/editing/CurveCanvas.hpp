#pragma once

#include "../../model/CurveEdits.hpp"
#include "../EditorContext.hpp"
#include "../interaction/Gesture.hpp"
#include "../widgets/CurveToolbox.hpp"
#include "ShapeHandles.hpp"

#include <memory>
#include <optional>
#include <string>

namespace tessera {

/// One curve edited with the curve toolbox (docs/design/CURVES.md step 5), for the lower pane's own curve editors:
/// the Curve modulator's drawing and a zoomed drum hit. It holds what every such editor shares: picking a part,
/// drawing, straight lines, erasing, the box around the part, live shapes with their handles, and the toolbox's
/// actions. A host says where the curve is drawn, what its points are and how an edit is kept; point picking and
/// moving stay with the host. Values are 0..1 of what the host shows; times are the host's ticks.
class CurveCanvas {
  public:
    explicit CurveCanvas(EditorContext& ctx) : ctx(ctx) {}
    virtual ~CurveCanvas() = default;

    // ---- What the host says ---------------------------------------------------------------------------------

    /// The curve's points as they are now (with a running drag's preview).
    virtual curveEdits::Points points() = 0;
    /// Shows `points` in place of the curve while a drag runs; nullopt stops.
    virtual void preview(std::optional<curveEdits::Points> points) = 0;
    /// Keeps `points` as one undo step named `name`.
    virtual void commit(const curveEdits::Points& points, const std::string& name) = 0;
    /// Across: where tick `t` is, and back. Up: where value `v` is, and back (`free`: no snapping to steps).
    virtual float xOf(double t) = 0;
    virtual double tickAt(float x) = 0;
    virtual float yOf(float value) = 0;
    virtual float valueAt(float y, bool free) = 0;
    /// Where the curve is drawn, in the host's coordinates; handles stay inside it.
    virtual rack::math::Rect area() = 0;
    /// The value the curve rests at where nothing is drawn.
    virtual float rest() = 0;
    /// The grid step for times, in ticks (a fraction on a tuplet grid).
    virtual double snap() = 0;
    /// The earliest and latest times a point may have.
    virtual curveEdits::Part bounds() = 0;
    /// How a change of `delta` (in 0..1) reads: "+0.25 V", "+3 st", "+25%".
    virtual std::string deltaText(float delta) = 0;
    /// What the curve is called in undo step names: "curve", "timbre".
    virtual std::string noun() = 0;
    /// Where the curve rests, in words, for Scale's readout: "the knob as set", "the note".
    virtual std::string restText() = 0;
    /// Whether new points hold until the next one (a setting with steps).
    virtual bool stepped() { return false; }
    /// How far a new shape moves at first, in 0..1: a quarter of what the editor shows.
    virtual float startDepth() { return 0.25f; }
    /// How closely shapes and tools must keep the curve (curveEdits::bakeShape's `detail`).
    virtual float detail() { return 1; }
    /// The live shape, tagged with this curve, so every place that keeps a live shape keeps it here.
    virtual LiveCurveShape tag(const curveEdits::LiveShape& shape) = 0;
    /// Whether `live` belongs to this curve.
    virtual bool owns(const LiveCurveShape& live) = 0;
    /// The picked part (in EditorState, so Esc can let go of it).
    curveEdits::Part& part() { return ctx.state().canvasPart; }
    /// The host's picked points, by index (point kinds and Clear act on them when no part is picked).
    virtual autoEdits::Selection pickedPoints() { return {}; }
    virtual void setPickedPoints(autoEdits::Selection points) {}

    // ---- The toolbox --------------------------------------------------------------------------------------

    /// The toolbox's Change buttons: on the part, else on the picked points, else the whole curve. One undo step.
    void change(curveEdits::Change change);
    void copyShape();
    /// Fits the copied shape into the part; without one, it says to pick one.
    void pasteShape();
    /// A Shape button: on the part, with live handles; with no part, armed for the next drag. On a live shape, it
    /// changes its kind.
    void placeShape(curveEdits::ShapeKind kind);
    /// Whether a double-click at `pos` may add or delete a point: not on a handle, on a live or armed shape, or with
    /// Erase or Paint.
    bool takesPoint(rack::math::Vec pos);
    /// Makes `shape` the live one, with the settings its kind was last given.
    void startShape(const curveEdits::LiveShape& shape);
    /// What is picked: the part, or how many points.
    CurvePicked picked();
    /// The kind of all the lines of what is picked, for the lit button; nothing when they differ.
    std::optional<CurveType> kind();
    /// The stretch of time picked: the part, or from the first of several picked points to the last.
    curveEdits::Part pickedStretch();
    /// Whether the Change buttons have anything to act on.
    bool hasCurve();
    /// The live shape on this curve, or null.
    const LiveCurveShape* live();

    // ---- Mouse and drawing --------------------------------------------------------------------------------

    /// A press that belongs to a live shape, an armed shape or the part's handles. `handled` is set when the press
    /// was theirs, even with no drag (Keep, ✕, a press inside the shape).
    std::unique_ptr<DragGesture> handleGesture(rack::math::Vec pos, Modifiers mods, bool& handled);
    /// A press on a point: picks it and lets go of a picked part, or keeps every picked point when it is one of them;
    /// then `drag` moves what is picked. A click leaves just that point picked; with Shift it adds or takes it out.
    /// In a crowd of points a sideways drag picks a part, or moves the box, and only up or down moves the point.
    std::unique_ptr<DragGesture> pointPress(size_t point, rack::math::Vec pos, Modifiers mods,
                                            const std::function<std::unique_ptr<DragGesture>()>& drag);
    /// Moves all picked points together, by the inside of their box.
    std::unique_ptr<DragGesture> movePicked(rack::math::Vec pos);
    /// A press with the current tool where the host found no point: Draw strokes, Line, Erase, and Select's drag
    /// across to pick a part (a click lets go of the part, or runs `onClick`).
    std::unique_ptr<DragGesture> toolGesture(rack::math::Vec pos, Modifiers mods, std::function<void()> onClick);
    /// The box around the part, or a live shape's, with its chips.
    void drawHandles(NVGcontext* vg);
    /// The live shape added to the curve, for drawing the line while it is live; empty without one.
    curveEdits::Points withLive();

    /// The handles of the live shape, or the box around the picked part or points.
    ShapeHandles handles();
    /// The cursor at `pos`: the handles', the tool's, or `otherwise` (the host's own) where neither says.
    /// `point`: the host's point there, if any.
    CursorShape cursorAt(rack::math::Vec pos, std::optional<size_t> point, CursorShape otherwise);
    /// A press on the curve's line or a bend handle: up or down runs the host's drag, sideways moves the box
    /// or picks a part, and a click runs `onClick`.
    std::unique_ptr<DragGesture> orPickPart(std::unique_ptr<DragGesture> upDown, rack::math::Vec pos,
                                            std::function<void()> onClick);

    EditorContext& ctx;

  private:
    /// Whether point `i` stands too close to its neighbours to be aimed at, and isn't picked.
    bool crowded(size_t i);
    /// Whether `pos` is on the curve's line, or a few px from it.
    bool nearLine(rack::math::Vec pos);
    /// What dragging a handle needs to know of this curve.
    ShapeDragHost dragHost();
    /// What dragging the box needs to know of this curve.
    BoxDragHost boxHost();
    /// What the box goes around: the picked part, else the span of two or more picked points of `now`.
    curveEdits::Part boxedPart(const curveEdits::Points& now);
    /// A sideways drag: it moves the box when it starts `inBox`, else picks a part.
    std::unique_ptr<DragGesture> across(rack::math::Vec pos, bool inBox);

    // withLive's last answer, so a live shape is not fitted again every frame.
    curveEdits::LiveShape cachedShape;
    curveEdits::Points cachedFrom, cachedLive;
};

/// Keeps a live shape on a Curve modulator's drawing (LiveCurveShape::modulator) as one undo step. Called by every
/// place that keeps a live shape.
void keepModulatorShape(EditorContext& ctx);

} // namespace tessera
