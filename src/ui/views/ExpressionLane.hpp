#pragma once

#include "../../model/ExpressionEdits.hpp"
#include "../../model/NoteEdits.hpp"
#include "../editing/ShapeHandles.hpp"
#include "../interaction/InteractiveView.hpp"
#include "../interaction/Shortcuts.hpp"

#include <memory>

namespace tessera {

class CurveToolbox;
class PianoRollView;

/// A per-note expression lane under the piano roll (EDITOR_UX §4.6): each note's pitch bend, timbre or
/// pressure curve, drawn across the note's time span.
///
/// Click inside a note's span to add a point, drag points to move them, drag a segment's middle handle to bend
/// it, double-click a point to delete it. Pitch values snap to semitones with Shift. With notes selected, only
/// their curves can be changed.
///
/// Zoomed onto one drum hit (PianoRollView::curveFocus), the hit's span fills the lane under a header holding the
/// curve toolbox (docs/design/CURVES.md step 5), whose first button goes back; only its curve is shown and edited,
/// with the toolbox's tools, shapes and handles; right-click also deletes a point there.
class ExpressionLane : public InteractiveView {
  public:
    ExpressionLane(EditorContext& ctx, PianoRollView& owner);
    ~ExpressionLane() override;

    expr::Curve curve = expr::Curve::Pitch;

    void step() override;
    /// Where notes are in time: the piano roll's axis, or the zoomed hit's own.
    const TimeAxis& axis() const;

    /// The values the lane's height shows. Pitch has a choosable window (±2 to ±48 semitones).
    float low() const;
    float high() const;
    float valueAt(float y) const;
    float yFor(float value) const;
    edits::IdSet editable();
    std::string describe(float value) const;

    /// What the pointer is over.
    struct Hit {
        enum class Kind { None, Point, Bend, Span } kind = Kind::None;
        NoteId note;
        size_t index = 0; // the point, or the segment's first point
    };
    Hit hitTest(rack::math::Vec pos);
    /// The editing keys while zoomed onto a hit: Delete clears the picked part, Q quantizes, Copy and Paste copy and
    /// paste a shape. True when the key was used.
    bool handleAction(Action action);

  protected:
    std::unique_ptr<DragGesture> startGesture(rack::math::Vec pos, int button, Modifiers mods) override;
    void doubleClick(rack::math::Vec pos, Modifiers mods) override;
    /// Adds a point at `pos` to the hit the lane is zoomed onto.
    void addPointAt(rack::math::Vec pos, bool wholeSemitones);
    /// The right-click menu: the curve tools, and Delete point on a point.
    void openTools(rack::math::Vec pos, Modifiers mods);
    void wheel(rack::math::Vec pos, rack::math::Vec delta, Modifiers mods) override;
    CursorShape hoverCursor(rack::math::Vec pos, Modifiers mods) override;
    void onLeave(const LeaveEvent& e) override;
    void drawView(const DrawArgs& args) override;

  private:
    rack::math::Rect rangeButton() const;
    static constexpr float kPad = 5; // px above the scale (with no header) and below it

    // ---- The curve toolbox on the clip's notes (ExpressionLaneTools.cpp) ----

    /// Whether the toolbox works on the curve shown here (never on a zoomed hit, which has its own).
    bool hasTools();
    /// px from the bottom of the curve's whole range to its top.
    float spanPx() const;
    /// The box around the picked part, or a live shape's handles, while the tools are down here.
    ShapeHandles noteHandles();
    /// A press on the lane: the handles, then the tool in use. The first one brings the toolbox down here.
    std::unique_ptr<DragGesture> toolGesture(rack::math::Vec pos, Modifiers mods);
    /// Drags a point (every picked one with it), a segment's bend, or a point added on the line.
    std::unique_ptr<DragGesture> pointGesture(Hit hit, rack::math::Vec pos, Modifiers mods);
    CursorShape toolCursor(rack::math::Vec pos, Modifiers mods);
    /// Adds a point on one note's line, where it runs at `tick`.
    void addPointOn(NoteId note, double tick);
    /// Adds a point at `pos` on every note there that the tools reach.
    void addPointsAt(rack::math::Vec pos);

    /// Where the value scale starts: under the header while zoomed onto a hit.
    float top() const;
    /// The volts of a note curve at the lane's top and bottom, and 0 V where the range crosses it.
    void drawVoltScale(NVGcontext* vg, float rest);
    /// The zoomed hit's header: the toolbox, what is shaped, and how long the curve lasts.
    void drawFocusHeader(NVGcontext* vg, const Note& note);

    class Canvas;
    /// The point under the pointer, larger than the rest, or the handle that bends the segment under it.
    void drawHovered(NVGcontext* vg, NVGcolor color);

    PianoRollView& owner;
    rack::math::Vec hoverPos;
    bool hovering = false;
    NoteId focus;                   // the zoomed hit, refreshed each frame
    NoteId canvasFor;               // the hit the picked part and a live shape belong to
    TimeAxis focusAxis;             // its span across the lane
    std::unique_ptr<Canvas> canvas; // the toolbox's gestures and handles on the zoomed hit
    CurveToolbox* tools;
};

} // namespace tessera
