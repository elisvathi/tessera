#pragma once

#include "../../model/ExpressionEdits.hpp"
#include "../../model/NoteFields.hpp"
#include "../../model/Render.hpp"
#include "../../model/Ties.hpp"
#include "../editing/NoteGestures.hpp"
#include "../editing/NoteHitTest.hpp"
#include "../editing/ShapeHandles.hpp"
#include "../widgets/Draw.hpp"
#include "TimelineView.hpp"

#include <optional>
#include <set>
#include <tuple>

namespace tessera {

class PianoRollView;
class CachedLayer;

/// The piano roll's note area: draws rows, grid and notes, and turns presses into editing gestures
/// according to the active tool and modifiers (EDITOR_UX §4.2-4.3).
class NoteGrid : public TimelineView {
  public:
    NoteGrid(EditorContext& ctx, PianoRollView& owner);

    double verticalScroll() override;
    void setVerticalScroll(double px) override;
    void zoomVertical(double y, double factor) override;
    void showVerticalRange(double y0, double y1) override;
    double playhead() override;
    /// Fits the selection when there is one, else all notes (or the loop and a middle octave range).
    void zoomToFit() override;
    void glide(const std::function<void()>& move) override;
    void stopGlide() override;

    void step() override;

    /// A playhead playing now: where it is on the canvas, and its colour.
    struct HeadNow {
        double pos;
        NVGcolor color;
        bool shown; // the playhead the editor shows: drawn bolder
    };
    /// A note a playhead is reading now: the pitch it sounds at (moved, for the shown playhead), its colour, and how
    /// far in the playhead is (for the bright start of its glow).
    struct ReadNow {
        uint64_t note;
        int pitch;
        NVGcolor color;
        double into;
    };
    /// The pitch note `index` of the shown clip sounds at now: moved by its Motion, or by the shown playhead when
    /// `shownPlayhead`; else as written. Lights the keyboard's keys.
    int heardPitch(size_t index, bool shownPlayhead) const;
    /// Whether playheads play the shown clip: then they, not the clip's own playhead, light notes and keys.
    bool playheadsPlay() const { return playheadsOn; }
    /// The playheads playing now and the notes they read, worked out once a frame in step().
    const std::vector<HeadNow>& headsNow() const { return heads; }
    const std::vector<ReadNow>& readingNow() const { return reading; }

    /// What dragging one of the shape's handles needs to know of the notes' curve. The lower lane, which has another
    /// scale, sets its own `span`.
    ShapeDragHost curveDragHost(expr::Curve curve);
    /// Point `point` of a note's curve when it stands too close to its neighbours to be aimed at and isn't picked:
    /// a sideways drag there picks a part. The lower lane uses it too.
    std::optional<expr::PointRef> pointInCrowd(NoteId note, int point, expr::Curve curve);
    /// What dragging the box around the part needs to know of the notes under it.
    BoxDragHost curveBoxHost(expr::Curve curve);

  protected:
    std::unique_ptr<DragGesture> startGesture(rack::math::Vec pos, int button, Modifiers mods) override;
    void click(rack::math::Vec pos, int button, Modifiers mods) override;
    void doubleClick(rack::math::Vec pos, Modifiers mods) override;
    CursorShape hoverCursor(rack::math::Vec pos, Modifiers mods) override;
    void onLeave(const LeaveEvent& e) override;
    void drawView(const DrawArgs& args) override;
    void drawForeground(const DrawArgs& args) override;

  private:
    NoteHit hitAt(rack::math::Vec pos);
    /// The pitch curve point or note the Bend tool would grab at pos.
    BendHit bendAt(rack::math::Vec pos);
    /// A bend point or arch handle of a selected note at pos (the Select tool can drag those).
    BendHit selectedBendAt(rack::math::Vec pos);
    /// Starts the drag for a press on a pitch curve: arch a glide, move a point (or all picked points), or add one.
    std::unique_ptr<DragGesture> pitchCurveGesture(BendHit bend, rack::math::Vec pos, Modifiers mods);
    /// The committed note with this id, its pitch line as it is edited, or nullptr.
    const Note* committedNote(NoteId id);
    /// The point or the bend handle of a curve that the pointer is near, larger than the rest.
    void drawHoveredPoint(NVGcontext* vg, const BendHit& hit, expr::Curve curve, const CurveY& yOf, NVGcolor color);
    /// Where the grid draws a pitch curve value of a note.
    CurveY pitchCurveY();
    /// Right-click on a curve point: deletes it, and the whole curve once only resting points are left.
    void removeCurvePoint(const BendHit& hit, expr::Curve curve);
    /// Adds a point to the edited curve at `pos`: on its line when `pos` is on it, else at that height. In a chord it
    /// goes on the note the Draw tool would draw on.
    void addCurvePoint(rack::math::Vec pos);
    /// Whether `pos` is close enough to a curve's line that a click there adds a point.
    bool curveNear(rack::math::Vec pos);

    /// The transform box around the selection, in view coordinates; empty when it isn't shown.
    rack::math::Rect transformFrame();
    noteGestures::BoxHandle boxHandleAt(rack::math::Vec pos);
    /// Selects the pressed note the way a press should: alone, or added with Shift / Ctrl.
    void selectForPress(NoteId id, Modifiers mods);
    void openNoteMenu(NoteId id);
    void openGridMenu();
    void openSliceMenu(NoteId id);

    void paintGrid(NVGcontext* vg, rack::math::Vec size);
    /// A drum track's grid: every step of each lane as a cell, beats shaded in turn, bar lines in the gaps.
    void paintDrumSteps(NVGcontext* vg, rack::math::Vec size);
    void drawNotes(NVGcontext* vg);
    /// Ghost notes: one other note, drawn as an outline, with where it lives.
    struct Ghost {
        Note note;
        uint32_t color;
        TrackId track;
        ClipId clip;
        bool layer = false; // a clip opened together with this one: clicking its notes edits it
    };
    /// Layered editing: the strip of clips opened together, at the bottom of the grid.
    void drawLayerStrip(NVGcontext* vg);
    /// Makes `clip` (on `track`) the edited clip, selecting `note` if given.
    void switchTo(TrackId track, ClipId clip, NoteId note = NoteId());
    /// The ghost notes in view (EDITOR_UX §4.1), refilled each frame.
    void collectGhosts();
    void drawGhosts(NVGcontext* vg);
    /// Opened from a timeline clip: the loop's repeats, faded, up to where that clip stops, and a line there.
    void drawTimelineRepeats(NVGcontext* vg);
    /// Drum lanes with a loop of their own (polymeter): where it ends on the lane's row, and its repeats, faded,
    /// until the clip ends (the end of its lane cycle when it loops). In a lane cycle the other rows repeat the
    /// clip's own loop the same way.
    void drawLaneLoops(NVGcontext* vg);
    /// Rows of muted lanes (or lanes left out by a solo) are dimmed, as their headers are.
    void dimSilentLanes(NVGcontext* vg);
    const Ghost* ghostAt(rack::math::Vec pos);
    /// The step input cursor, and a banner while step input or keyboard play is on.
    void drawLivePlay(NVGcontext* vg);
    /// The track's playheads as lines in their colours, while they read this clip (docs/design/PLAYHEADS.md §3.2).
    /// True when it drew them: the clip's own playhead then shows faint, for reference.
    bool drawPlayheadLines(NVGcontext* vg);
    /// The selected playhead's segment through the notes: a line at each end.
    void drawSegmentEdges(NVGcontext* vg);
    /// A small corner in its Motion device's colour on every note that moves with one (docs/design/PLAYHEADS.md §6.2).
    void drawMotionMarks(NVGcontext* vg);
    /// One moved note: its written place see-through with a dashed outline, a line from its middle to the middle of
    /// where it plays (`move`: another pitch, later, longer or shorter), and the note there in `color` with what
    /// changed ("+7 st · +2 steps").
    void drawMovedNote(NVGcontext* vg, const Note& n, const render::MotionMove& move, NVGcolor color);
    /// Notes a Motion device moves with its knobs and curves, where they play now (with playheads, wherever its
    /// curves are; else the pass playing, the first when stopped). In the Motion's colour.
    void drawMotionGhosts(NVGcontext* vg);
    /// Works out motionCurrent and motionNow; returns the pass.
    int updateMotionMoved();

    /// Works out `moved` again when the song, clip or shown playhead changed; the shown playhead when it moves notes
    /// (a pitched track whose Playheads device is on), else nullptr.
    const Playhead* updateMoved();
    /// Operator marks on a note: repeat ticks, chance and occurrence text, recurrence dots (EDITOR_UX §4.5).
    void drawBadges(NVGcontext* vg, const Note& note, rack::math::Rect r, float labelRight);
    /// The note's expression curve, small, inside its body (EDITOR_UX §4.6).
    void drawCurveInside(NVGcontext* vg, const Note& note, rack::math::Rect r, expr::Curve curve);
    /// Drum hits while the lower pane shows pitch, timbre or pressure: the hit's value on its cell, "+3" for pitch
    /// (a corner mark when the cell is too small) or a thin bar for timbre and pressure.
    void drawHitValue(NVGcontext* vg, const Note& note, rack::math::Rect r, fields::Field field);
    /// How the shown track's notes are swung as they play (its Groove device, else the song's swing); none while the
    /// "Show swing in the editor" setting is off, so nothing swung is drawn.
    SwingFeel swingFeel();
    /// A note that swing moves: a tick where it really starts, joined to where it is written.
    void drawSwingMark(NVGcontext* vg, const Note& note, rack::math::Rect r, const SwingFeel& feel);
    /// Whether the notes show their curve other than Pitch: while it is edited, or faintly with a curve in the lower
    /// pane. Next to a note value such as Velocity it stays away.
    bool curveInView();
    /// Where the pointer is, for the points that open near it; nothing when it is off the notes.
    std::optional<rack::math::Vec> pointerOnCurves();
    /// Whether `pos` is on a chip, a fade dot or the frame of the box around the edited curve.
    bool onCurveHandle(rack::math::Vec pos);
    /// Another note curve is being edited: the pitch line then shows thin and grey, with nothing to grab.
    bool pitchInBackground();
    /// The colour of the pitch line, ties included.
    NVGcolor pitchLineColor();
    /// Every note's pitch curve, drawn at the pitch it plays, with its points while the Bend tool is on or the
    /// note is selected.
    void drawBends(NVGcontext* vg);
    /// The pitch name of a note a curve line runs through: drawn after the line, so it can still be read.
    struct LineLabel {
        draw::TextStyle style;
        rack::math::Vec at;
        std::string text;
    };
    std::vector<LineLabel> labelsOverLines; // refilled by drawNotes each frame
    /// A tie as the grid draws it (docs/design/TIES_VOICES.md): where its joint dot and glide handles are.
    struct TieMark {
        NoteId tied;
        bool broken = false; // nothing to continue: an open dot at the note's start
        bool samePitch = false;
        bool glides = false; // the pitch moves along a line, not a jump
        bool shown = false;  // one of its notes is selected: its handles show and can be dragged
        ties::Glide glide;
        double leaves = 0, lands = 0; // the pitch on each side of the joint, with the notes' own curves
        rack::math::Vec joint, start, end, middle;
    };
    /// The ties of the shown notes, in view coordinates.
    std::vector<TieMark> tieMarks();
    /// The tie part under pos. With `anyTie`, same-pitch and broken ties count too (for the right-click menu).
    std::optional<std::pair<NoteId, noteGestures::GlideGrab>> tieAt(rack::math::Vec pos, bool anyTie = false);
    /// Every tie: a dot on the joint and the jump or glide line; a selected glide shows its two end handles and a
    /// hollow middle one (which bends it) instead of the dot.
    void drawTies(NVGcontext* vg);
    void openTieMenu(NoteId tied);

    // ---- Curves on the notes (NoteGridCurves.cpp, docs/design/CURVES.md step 4) ----

    /// The curve drawn on every note, or none (none on drum lanes).
    std::optional<expr::Curve> curveOnNotes();
    /// How tall the curve's whole range draws, in px (Pitch: its 96 semitones in rows).
    float curveSpanPx(expr::Curve curve);
    /// Where the grid draws curve values on a note: from its row's middle (where it rests), one scale for every note.
    CurveY noteCurveY(expr::Curve curve);
    /// The value, 0..1 of the curve's span, at height y on note `n`.
    float unitAt(const Note& n, expr::Curve curve, double y);
    /// The note a stroke or an erase at (tick, y) works on: of the notes `reach` allows that sound at tick, the one
    /// whose curve is under the pointer (the nearest row at or below it, since a curve rises from its row; Pitch:
    /// the nearest row); between notes, the nearest in time. Null when `reach` allows no note.
    const Note* noteForCurve(const edits::NoteList& notes, double tick, double y, const edits::IdSet& reach,
                             expr::Curve curve);
    /// The notes a Draw or Erase stroke that starts at pos works on: the picked ones, or, where none of them is under
    /// pos, the note that is, which gets picked. So a stroke on a faded note never does nothing.
    edits::IdSet strokeReach(rack::math::Vec pos, expr::Curve curve);
    /// The curve point, arch handle or line under pos, on any note.
    BendHit noteCurveHit(rack::math::Vec pos);
    /// The box around the curve of the note under pos (nearest by row), with the grip that sets the curve's height.
    /// While drawing it shows the curve's whole range instead, so it is clear how high a stroke can go.
    struct RangeBox {
        rack::math::Rect rect; // empty without one
        float reach = 0;       // from the note's line to the side with the grip, as a share of the range; up is above 0
        bool whole = false;
    };
    RangeBox rangeBoxAt(rack::math::Vec pos);
    /// The handles while the curve is edited: the box around the part, a live shape's box with its chips, and the
    /// height grip on the hovered note.
    struct CurveHandles {
        ShapeHandles shape;
        rack::math::Rect grip;
        float reach = 0; // see RangeBox
    };
    CurveHandles curveHandles();
    /// The note at `pos` that a click goes on to while a shape on picked notes shows its handles; else none.
    NoteId nextNoteAt(rack::math::Vec pos);
    /// A press while the curve is edited (or on a faint curve line, which switches to it). Sets `handled` when the
    /// press belongs to the curve, even with no drag.
    std::unique_ptr<DragGesture> noteCurveGesture(rack::math::Vec pos, int button, Modifiers mods, bool& handled);
    /// A right-click while a curve is edited: the curve tools, for the note under the pointer. True when it was that.
    bool noteCurveClick(rack::math::Vec pos, int button, Modifiers mods);
    CursorShape noteCurveCursor(rack::math::Vec pos, Modifiers mods);
    /// The curve on every note: bold with its points while edited, faint otherwise.
    void drawNoteCurves(NVGcontext* vg);
    /// The edited curve while the curves have the mouse: a strong line over the whole length of every note, filled
    /// down to where it rests. Fades in and out with `curveFocus`.
    void drawCurveLines(NVGcontext* vg);
    float curveFocus = 0; // 0: the notes stand out, 1: the curves do
    /// The picked part, a live shape's handles and the height grip.
    void drawCurveHandles(NVGcontext* vg);
    /// Notes being recorded into this clip right now.
    void drawTakeNotes(NVGcontext* vg);
    void drawTransformFrame(NVGcontext* vg);
    void drawHoverGuide(NVGcontext* vg);
    /// A faint band along the row of each key held on a live input, so you see where the note you play would go.
    void drawInputRows(NVGcontext* vg);
    void drawEmptyState(NVGcontext* vg);

    PianoRollView& owner;
    CachedLayer* layer;
    std::vector<Ghost> ghosts;
    // The pitches the shown playhead plays the clip's notes at (render::heardPitches), for the keys it lights, and
    // what they were worked out for: the song revision, clip, playhead and pass.
    std::vector<int> moved;
    std::tuple<uint64_t, uint64_t, uint64_t, int64_t> movedFor{~uint64_t(0), 0, 0, 0};
    // Worked out in step(): see headsNow and readingNow.
    void updateHeads();
    bool playheadsOn = false;
    std::vector<HeadNow> heads;
    std::vector<ReadNow> reading;
    // Where each note's Motion moves it now (render::motionMoveLive), and the notes moved now: drawn see-through where
    // they are written.
    std::vector<render::MotionMove> motionCurrent;
    std::set<uint64_t> motionNow;
    /// The song tick where `n` of `clip` plays in `pass`: in the launched clip, the timeline clip under the song, or
    /// else the first timeline clip that plays it. Where a Motion's lanes and modulators are read for that note.
    double noteSongTick(const Track& track, const Clip& clip, const Note& n, int pass, double songTick, double elapsed,
                        bool launched) const;
    std::vector<std::pair<rack::math::Rect, ClipId>> layerChips;
    rack::math::Rect layerClose;
    NoteId hovered;
    rack::math::Vec hoverPos;
    bool hovering = false;
};

} // namespace tessera
