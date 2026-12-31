#pragma once

#include "../../model/AutomationEdits.hpp"
#include "../EditorContext.hpp"
#include "../editing/ShapeHandles.hpp"
#include "../interaction/Axes.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/CurveToolbox.hpp"

#include "../interaction/Snap.hpp"
#include <cmath>
#include <memory>

#include <optional>

namespace tessera {

/// Where a lane sits inside its host view, and how its time maps to x.
struct LaneFrame {
    LaneOwner owner;
    AutomationId lane;
    rack::math::Rect rect;          // in the host view's coordinates
    const TimeAxis* time = nullptr; // lane ticks (timeline or clip) to x
    double snap = 0;                // grid step for snapping in ticks (a fraction on a tuplet grid), 0 = off
    const TimeGrid* grid = nullptr; // on the song's timeline: its grid, which follows time signature changes
    double playhead = NAN;          // lane ticks, NaN when not playing
    NVGcolor color;
};

/// Draws and edits one automation lane inside a host view (EDITOR_UX §6.6). The arranger uses it for track
/// lanes and the piano roll for clip lanes, so editing works the same everywhere.
class AutomationEditor {
  public:
    static constexpr float kPad = 4; // room above and below the curve
    static constexpr float kPointRadius = 3.5f;
    static constexpr float kPointHit = 6;

    explicit AutomationEditor(EditorContext& ctx) : ctx(ctx) {}

    void draw(NVGcontext* vg, const LaneFrame& frame);
    std::unique_ptr<DragGesture> startGesture(const LaneFrame& frame, rack::math::Vec pos, int button, Modifiers mods);
    /// Right-click: the point's menu or the lane's.
    void click(const LaneFrame& frame, rack::math::Vec pos, int button, Modifiers mods);
    void doubleClick(const LaneFrame& frame, rack::math::Vec pos, Modifiers mods);
    CursorShape hover(const LaneFrame& frame, rack::math::Vec pos, Modifiers mods);
    void leave() { hovered = Hover(); }

    /// Keyboard edits on the selected points. `pasteAt` is where Paste puts points (lane ticks).
    bool handleAction(Action action, double grid, double pasteAt);

    /// The lane menu: settings, functions, shape stamps, delete. Shared with the lane header.
    /// Makes a menu action that changes a copy of a lane and records it as one undo step.
    using LaneEdit = std::function<std::function<void()>(const std::string&, std::function<void(AutomationEnvelope&)>)>;
    /// The lane menu's "Recording" items: what it records from, learn, the AUTO REC channel, the record mode and
    /// "don't record".
    static void appendRecordingItems(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner,
                                     const AutomationEnvelope& lane, const LaneEdit& edit);
    /// The lane's right-click menu: its range and output, recording, the curve toolbox's actions (Quantize on
    /// `grid`, in ticks) and its modulators.
    /// `at` is the lane tick right-clicked, when it was opened on the curve: a shape goes on that bar.
    static void appendLaneMenu(rack::ui::Menu* menu, EditorContext& ctx, LaneOwner owner, AutomationId lane,
                               double grid, std::optional<double> at = std::nullopt);
    /// The curve tools acting on one lane, whichever lane is being edited when they are used.
    static CurveToolboxHost toolHost(EditorContext& ctx, LaneOwner owner, AutomationId lane, double grid);

    /// A lane of the song, or the clip lane that is only added when something is drawn (EditorState::pendingLane).
    static const AutomationEnvelope* laneAt(EditorContext& ctx, LaneOwner owner, AutomationId id);
    /// Keeps `next` as one undo step named `name`, adding the lane when the song doesn't have it yet.
    static void storeLane(EditorContext& ctx, LaneOwner owner, const AutomationEnvelope& next, const std::string& name);
    /// Where a lane rests with nothing drawn: 0 V, or for the clip automation view, where the control is now.
    static float restOf(EditorContext& ctx, LaneOwner owner, const AutomationEnvelope& lane);

    // For gestures

    const AutomationEnvelope* lane(const LaneFrame& frame) const;
    const autoEdits::Points& points(const LaneFrame& frame) const;
    void setPreview(const LaneFrame& frame, autoEdits::Points points);
    void clearPreview() { preview.reset(); }
    /// One undo step replacing the lane's points; the selection becomes `selectAfter`.
    /// Adds a point at `pos`, on the grid (`free`: off it). On the line, or with `free`, it keeps the curve's shape.
    void addPointAt(const LaneFrame& frame, rack::math::Vec pos, bool free, bool onLine);
    void commit(const LaneFrame& frame, const autoEdits::Points& after, const std::string& name,
                const autoEdits::Selection& selectAfter);
    autoEdits::Selection selection(const LaneFrame& frame) const;
    void select(const LaneFrame& frame, autoEdits::Selection points);

    float yOf(const LaneFrame& f, float value) const {
        return f.rect.pos.y + kPad + (1 - value) * (f.rect.size.y - 2 * kPad);
    }
    float valueAt(const LaneFrame& f, float y) const {
        return std::clamp(1 - (y - f.rect.pos.y - kPad) / std::max(1.f, f.rect.size.y - 2 * kPad), 0.f, 1.f);
    }
    float xOf(const LaneFrame& f, double t) const { return float(f.time->tickToX(t)); }
    double tickAt(const LaneFrame& f, float x) const { return f.time->xToTick(x); }
    /// The readout: volts, or the knob's value for a knob lane.
    std::string valueText(const LaneFrame& f, float value) const;

    /// The part of this lane picked with Select (docs/design/CURVES.md), or null.
    const curveEdits::Part* partOf(const LaneFrame& f) const;
    /// Picks a part of the lane, and the points in it.
    void pickPart(const LaneFrame& f, curveEdits::Part part);
    /// The live shape on this lane, or null.
    const LiveCurveShape* liveOf(const LaneFrame& f) const;
    /// What the box goes around: the picked part, else the span of two or more picked points.
    curveEdits::Part boxedPart(const LaneFrame& f) const;
    /// The handles of the live shape, or the box around the picked part or points, on this lane.
    ShapeHandles handles(const LaneFrame& f) const;
    /// What dragging that box needs to know of this lane.
    BoxDragHost boxHost(const LaneFrame& f);
    /// What dragging one of those handles needs to know of this lane.
    ShapeDragHost dragHost(const LaneFrame& f);
    /// "+2.50 V" (or "+25%" on a lane without volts): a shape's depth.
    std::string depthText(const LaneFrame& f, float depth) const;

    /// A Shape button or menu item (docs/design/CURVES.md step 3): on the edited lane's picked part, with live
    /// handles; with no part, it arms the shape for the next drag across the lane. On a live shape, it changes its
    /// kind.
    static void placeShape(EditorContext& ctx, curveEdits::ShapeKind kind);
    /// Puts a live shape on `part` of a lane.
    static void startShape(EditorContext& ctx, const LaneOwner& owner, AutomationId lane, curveEdits::ShapeKind kind,
                           curveEdits::Part part);
    /// Turns the live shape into points, one undo step. Every other action, another tool, another lane and a click
    /// outside the shape call it first. Does nothing without a live shape.
    static void keepShape(EditorContext& ctx);

    /// The curve toolbox's actions on the lane being edited (EditorState::autoSelection): its picked part, else its
    /// picked points (point kinds, Clear), else the whole lane. One undo step each. `grid` is Quantize's step.
    static void change(EditorContext& ctx, curveEdits::Change change, double grid);
    /// Makes this lane the one being edited (its editor shows the curve toolbox), keeping what is picked when it
    /// already is.
    static void editLane(EditorContext& ctx, const LaneOwner& owner, AutomationId lane);
    /// The modulator a click on this lane opens instead of the curve toolbox: the one that plays it by itself, while
    /// nobody is drawing on the lane. Invalid for any other lane (docs/DECISIONS.md §251).
    static ModulatorId moverInstead(EditorContext& ctx, const LaneOwner& owner, AutomationId lane);
    /// Opens that modulator's settings, and puts away the toolbox of a lane edited before.
    static void openMover(EditorContext& ctx, ModulatorId mover);
    static void copyShape(EditorContext& ctx);
    /// Fits the copied shape into the picked part; without one it says to pick one.
    static void pasteShape(EditorContext& ctx);
    /// What is picked on the lane being edited.
    static CurvePicked picked(EditorContext& ctx);
    /// The kind of all the lines of what is picked there, for the lit button; nothing when they differ.
    static std::optional<CurveType> pickedKind(EditorContext& ctx);
    /// The stretch of time picked there: the part, or from the first of several picked points to the last.
    static curveEdits::Part pickedStretch(EditorContext& ctx);
    /// Whether the lane being edited has points, or a part picked: the toolbox's Change buttons work.
    static bool hasCurve(EditorContext& ctx);
    /// A knob lane on a choice, switch or whole number: new points hold until the next one.
    bool stepped(const LaneFrame& f) const;

    EditorContext& ctx;

  private:
  public:

  private:
    struct Hover {
        AutomationId lane;
        int point = -1;   // a point under the pointer
        int handle = -1;  // the segment whose bend handle is under the pointer
        int segment = -1; // the segment the pointer is over
    };
    Hover hitTest(const LaneFrame& frame, rack::math::Vec pos) const;
    /// Whether a point stands too close to its neighbours to be aimed at, and isn't picked: a sideways drag there
    /// picks a part.
    bool crowded(const LaneFrame& frame, size_t point) const;
    void openPointMenu(const LaneFrame& frame, size_t point);

    Hover hovered;
    rack::math::Vec hoverPos; // where the pointer was then
    std::optional<std::pair<AutomationId, autoEdits::Points>> preview;
};

} // namespace tessera
