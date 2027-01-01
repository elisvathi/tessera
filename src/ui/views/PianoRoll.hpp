#pragma once

#include "../Theme.hpp"
#include "../widgets/EditTools.hpp"

#include "../../model/ExpressionEdits.hpp"
#include "../../model/NoteEdits.hpp"
#include "../../model/NoteFields.hpp"
#include "../../model/Scale.hpp"
#include "../editing/LivePlay.hpp"
#include "../editing/NoteTarget.hpp"
#include "EditorPane.hpp"
#include "Ruler.hpp"
#include "Sources.hpp"
#include "TimelineView.hpp"

#include <functional>
#include <optional>

namespace tessera {

class NoteGrid;
class PianoKeyboard;
class DrumLaneHeaders;
class LaneStrip;
class Splitter;
class NoteValueLane;
class ExpressionLane;
class ClipLaneView;
class TimeMapView;
class CurveView;
class ToolButton;
class CurveToolbox;
class LaneBar;
class AudioEditor;
class AudioHeader;

/// The detail pane: the piano roll for the selected track's clip (EDITOR_UX §4). On a drum track it is the drum
/// editor (EDITOR_UX §5): lane headers stand in for the keys, one row per lane in the lanes' order.
///
/// It owns what the grid, keyboard and velocity lane share: the axes, the live preview of a running gesture,
/// and the editing API that gestures and keyboard commands use (selection, commit, audition, snap).
class PianoRollView : public EditorPane, public NoteTarget {
  public:
    explicit PianoRollView(EditorContext& ctx);

    /// Room kept free at the left end of the header, for the pane's Notes · Devices · Mixer switch.
    float headerLeft = 0;

    bool handleAction(Action action) override;
    /// Remembers whether a press at `pos` landed in the curve pane, so Delete acts on its points and not on the notes.
    void notePress(rack::math::Vec pos);
    void layout() override;
    /// The saved height of what the lower lane shows now: the lane itself, a Curve modulator or a drum hit's curve.
    double& lowerLaneSetting();
    /// The height the lower lane asks for: as last dragged, or its default.
    float lowerLaneHeight();
    /// The mouse is on the divider above the lower lane, or drags it: the pointer shows it can move.
    bool laneDividerActive() const;
    /// The divider above the lower lane was dragged to y.
    void dragLowerLane(float y);
    /// The lower lane's height on its way between its usual one and the taller one for a drum hit's curve.
    float hitCurveGlide(float lane);
    /// The taller lane leaves less room for the rows: scrolls the hit's row into view, and back when it is left.
    void keepHitRowInView();
    void step() override;
    void draw(const DrawArgs& args) override;

    TimeViewport viewport;
    PitchAxis pitch;
    ClipSource source;
    /// One of the clip's lanes, or a curve on the notes, is being edited: the header's tools become the curve toolbox.
    bool editingCurve();
    /// One of the clip's lanes is being edited (not a curve on the notes).
    bool editingLaneCurve();
    /// The curve drawn on every note (docs/design/CURVES.md step 4), or none.
    std::optional<expr::Curve> notesCurve();
    /// The curve tools and handles are in the lower lane: the last press on the curve was there.
    bool curveToolsInLane();
    /// That curve is being edited: the tool strip is its toolbox, and the grid's tools draw and pick on it.
    bool editingNoteCurve();
    /// Shows `curve` on every note and switches the tool strip to its toolbox. If the lower pane shows a curve, it
    /// shows this one too.
    void editNoteCurve(expr::Curve curve);
    /// N: from the notes to the curves on them (the last one edited, else Pitch), and back.
    void toggleNoteCurves();
    /// The menu of curves to edit on the notes: Pitch, Timbre, Pressure, the track's note curves, and Add note curve;
    /// for a note curve, its name, range and channel too.
    void openNoteCurveMenu();
    /// The right-click menu of a curve on the notes: the curve tools, then `deletePoint` when there is a point under
    /// the pointer. `under` is the note there, or an invalid ID; `at` the clip tick.
    void openCurveTools(NoteId under, Tick at, std::function<void()> deletePoint = nullptr,
                        std::function<void()> addPoint = nullptr);
    /// What the lower lane can show of the notes, in order: values, expression, then the track's note curves.
    std::vector<NoteLane> lowerNoteLanes();
    /// "Velocity", "Timbre", or a note curve's own name.
    std::string lowerLaneName(NoteLane lane);
    /// The last press was in the Curve modulator's pane.
    bool curvePaneFocus = false;
    /// Notes whose velocity tag stays visible: the ones a velocity drag is changing.
    edits::IdSet velocityShown;
    /// Curve points picked in the grid (while Pitch is edited on the notes): dragging one moves them all,
    /// Delete deletes them. They belong to `pointsCurve`. Not saved.
    expr::Curve pointsCurve = expr::Curve::Pitch;
    /// The last press was in the lower curve lane, so Delete acts on points picked there.
    bool curveLaneFocus = false;
    std::vector<expr::PointRef> curvePoints;
    /// Drum tracks: the lane (by its note) last clicked, whose hits the velocity lane edits. -1 for every lane.
    /// Session only.
    int focusPitch = -1;
    bool pointPicked(NoteId note, expr::Curve curve, const ExprPoint& p) const;
    /// Whether the point shows as picked: it is, or it is in the picked part.
    bool pointLit(const Note& note, expr::Curve curve, const ExprPoint& p);
    /// Picks one curve point and lets go of a picked part. `toggle` (Shift) keeps the others, those in the part too,
    /// and takes the point out when it is one of them.
    void pickCurvePoint(const expr::PointRef& point, expr::Curve curve, bool toggle);
    /// Picks these points of one note's curve, by index.
    void pickCurvePoints(const Note& note, expr::Curve curve, const autoEdits::Selection& picked);
    /// Picks the points `after` has and `before` hasn't, just added, unless they are in a picked part already.
    void pickAddedPoint(const edits::NoteList& before, const edits::NoteList& after, expr::Curve curve);
    /// The picked points that still are on the notes' curve; none while a part is picked, which goes first.
    std::vector<expr::PointRef> pickedCurvePoints();
    /// Lets go of points picked on a curve (Esc). False when there were none.
    bool letGoOfPoints();
    /// The toolbox's actions on the notes' curve: on the picked points, else what noteCurveActions reach.
    void changeNoteCurve(curveEdits::Change change);
    void copyNoteCurve();
    void pasteNoteCurve();
    void placeNoteShape(curveEdits::ShapeKind kind);
    /// Turns two or more picked points into a picked part on just their notes, for a shape. False without them.
    bool partFromPoints();
    /// The stretches of this note's line the toolbox button under the mouse would change.
    std::vector<curveEdits::Part> hoveredReach(const Note& note, expr::Curve curve);

    EditorContext& context() { return ctx; }

    // ---- What is being edited ----

    /// The track whose clip is shown (the selected track), or nullptr.
    const Track* track();
    /// The colour of the shown clip's notes and curves: the clip's own when it has one, else its track's.
    uint32_t noteColor();
    /// The selected track is a drum track shown as lanes (not on the keys): lane rows, lane headers and hits drawn
    /// as steps.
    bool drumMode();
    /// The selected drum track's lane that plays `pitchValue`, or nullptr.
    const DrumLane* laneOf(int pitchValue);
    /// The clip being edited, or nullptr when the track has none.
    const Clip* clip() override;
    ClipId clipId() const { return source.clip; }
    TimeSig timeSig() { return source.timeSig(); }

    /// The notes to draw: the running gesture's preview, or the clip's notes.
    const edits::NoteList& notes() override;
    /// The clip's notes as committed, for gestures to start from. While the pitch curve is edited, each tie's glide is
    /// written as curve points in them, so the line that is drawn is the line that is edited (ties::oneLine).
    const edits::NoteList& committedNotes() override;
    /// notes() with each tie's glide written as curve points: the pitch every note really plays, in the same order.
    const edits::NoteList& pitchLines();
    /// notes() with the glides still on their ties, for the ties' handles.
    const edits::NoteList& tiedNotes();
    void setPreview(edits::NoteList notes) override;
    void clearPreview() override { preview.reset(); }

    // ---- Selection ----

    /// The selected notes of this clip (empty when the selection belongs to another clip).
    edits::IdSet selectedIds() override;
    void select(edits::IdSet ids) override;
    bool isSelected(NoteId id) override;

    // ---- Editing ----

    /// Records `before` -> `after` as one undo step named `name`. Only the notes that differ are stored.
    /// The Tie key: ties the selected notes, or unties them (keeping their glides) when they all are tied.
    void toggleTie();
    void commit(const std::string& name, const edits::NoteList& before, const edits::NoteList& after,
                std::optional<edits::IdSet> selectAfter = std::nullopt) override;
    /// The grid step for snapping at the current zoom (0 when snapping is off).
    double snapStep();
    /// The step a hit drawn on the row of `pitchValue` snaps to: with adaptive snap on a drum track, the lane's own
    /// step (a lane in 1/8 triplets draws triplets at any zoom); otherwise snapStep().
    double drawStep(int pitchValue);
    NoteId newNoteId();
    /// The channel new notes get: the selected notes' channel when they share one (so after setting a selection
    /// to channel 2, drawing goes on in channel 2), else the channel of the last note touched.
    uint8_t drawChannel();
    /// Plays a short preview of a note on the track's outputs (when audition is on).
    void audition(int pitchValue, float velocity);
    /// Holds a note (keyboard click) until auditionOff().
    void auditionOn(int pitchValue, float velocity);
    void auditionOff(int pitchValue);

    // ---- Key and scale tools (DESIGN.md §13) ----

    /// The key the clip is edited in: its own, or the song's. Chromatic when there is none.
    Scale scale();
    /// A real key (not chromatic) on an instrument track: drum notes are lanes, so keys never touch them.
    bool keyActive();
    bool highlightKey();
    bool snapToKey();
    /// Whether a key held on a live input (MIDI, REC CV, the computer keyboard) plays `pitch` here: as it came in
    /// on a drum track, where it picks the lane, else as the song's key may have snapped it.
    bool inputHeld(int pitch);
    /// Moves a pitch by grid rows (positive = down): key steps with scale snap (unless `chromatic`), shown rows
    /// when folded, else semitones.
    int stepPitch(int pitchValue, int rows, bool chromatic);
    edits::NoteList stepPitches(const edits::NoteList& notes, const edits::IdSet& ids, int rows, bool chromatic);
    /// The pitch a new note pointed at `pitchValue` gets: the nearest key note with scale snap (unless
    /// `chromatic`).
    int placePitch(int pitchValue, bool chromatic);
    /// The pitches Draw creates at `root`: the chord stamp's chord, or just the root.
    std::vector<int> stampPitches(int root);

    /// The expression curve the lower pane edits, if it shows one (the grid then draws it inside each note).
    std::optional<expr::Curve> shownCurve();
    /// Pitch is being edited on the notes: a press on a bend line adds and drags bend points instead of moving notes.
    bool bendMode();
    /// A pitch curve is open for editing, on the notes or in the lower pane.
    bool editsPitchLine();
    /// Drum lanes with the lower pane on Pitch, Timbre or Pressure: hits take one value each, shown as stems (and
    /// in the cells), so this is the field they edit. Nothing otherwise.
    std::optional<fields::Field> drumValueField();
    /// The hit whose curve the lower pane is zoomed onto, or none. Only valid while that hit is in the shown clip.
    NoteId curveFocus();
    /// Zooms the lower pane onto one hit's curve (`note` valid), or goes back to the stems.
    void focusCurve(NoteId note);
    /// How many semitones up and down the lower pane's pitch shows, for curves and hit values alike. Session only.
    float pitchWindow = 12;
    /// The menu of pitch windows (±2 to ±48 semitones).
    void openPitchWindowMenu();

    /// Creates an empty clip on the selected track (the "double-click to create" empty state): while the timeline
    /// plays, at the bar of song tick `at`, the time the empty view shows.
    void createClip(double at);
    /// The shown clip is an audio clip: the audio editor takes the notes' place under the same header (§6.4).
    bool audioMode();

  private:
    void applyZoomLimits();
    /// True when at least one note of the shown clip is on screen; a clip with no notes counts as in view.
    /// Used on open, so a saved scroll never leaves the clip looking empty.
    bool anyNoteInView();
    /// What the lower lane shows; `withNoteLanes` false lists only the clip's automation lanes (the last tab).
    void openLowerMenu(bool withNoteLanes = true);
    /// Folds the pitch axis to the key's rows when fold is on; a drum track always shows its lanes.
    void updateRows();
    void drawHeader(NVGcontext* vg);
    /// The View menu's items: ghost notes, note badges, hearing notes, follow.
    void appendViewItems(rack::ui::Menu* menu);
    /// Places the header's chips and buttons.
    void layoutToolbar(float header);
    bool editAction(Action action);
    /// Applies a keyboard edit to the selection (or the whole clip for select-type actions).
    void editSelection(const std::string& name,
                       const std::function<edits::NoteList(const edits::NoteList&, const edits::IdSet&)>& change);
    void copySelection(bool cut);
    void paste(bool atMouse);
    /// Pastes the copied notes where they were in time (Ctrl/Cmd+Alt+V).
    void pasteAtOriginalTime();
    void cycleSelection(Action action);

    PianoKeyboard* keys;
    DrumLaneHeaders* lanes; // shown instead of the keys on drum tracks
    Ruler* ruler;
    NoteGrid* grid;
    NoteValueLane* values;
    ExpressionLane* expression;
    ClipLaneView* clipLane;
    TimeMapView* timeMap;
    CurveView* curveView;
    LaneBar* laneBar;        // above the lower lane: what it shows
    ToolButton* lowerButton; // the lower lane's label, which picks what it shows: a note value, a curve, automation
    ToolButton* clipChip;    // "BASS · Verse · 8 bars ▾": the clip's menu (rename, length, loop, files)
    ToolSwitch tools;
    CurveToolbox* curveTools;     // in place of the note tools while a clip lane or a curve on the notes is edited
    CurveToolbox* noteCurveTools; // the same, for the curve on the notes, with the curve's name to pick another
    // What the mouse works on: the notes, or the curves on them. In the same place in both modes.
    std::pair<ToolButton*, ToolButton*> noteSwitch;
    float statusLeft = 0;                 // where the header's grey text starts
    std::optional<NoteLane> lastNoteLane; // to see the lower pane pick a curve (none until the first frame)
    ToolButton* snapButton;
    ToolButton* keyButton; // the key, with its highlight, snap and fold switches under the picker
    ToolButton* kitButton; // drum tracks, where the key button is: kit presets and lanes
    std::pair<ToolButton*, ToolButton*> drumSwitch; // drum tracks: lanes / keys
    ToolButton* notesButton;                        // the transforms menu
    ToolButton* viewButton;                         // ghost notes, note badges, hearing notes, follow
    ToolButton* overflowButton;                     // a narrow header: Notes and View in one "⋯"
    ToolButton* hearButton;                         // hear notes while editing: on screen, since it is switched often
    ToolButton* maximizeButton;
    AudioEditor* audioEditor;
    std::shared_ptr<AudioHeader> audioHeader;
    float toolbarLeft = 0;

    StepInput stepper;
    bool stepWasOn = false;
    ClipId pointsClip;               // the clip curvePoints were picked in
    Tool pointsTool = Tool::Pointer; // and the tool

    std::optional<edits::NoteList> preview;
    /// The clip's notes with their glides as curves, worked out again when the song or the clip changes.
    const edits::NoteList& committedLines(const Clip& clip);
    edits::NoteList lineNotes, previewLines;
    ClipId lineClip;
    uint64_t lineRevision = 0;
    bool restored = false;
    ClipId shownClip;
    /// Takes down how the shown clip's view and lane are now, for the next time it opens.
    void rememberClipView();
    /// Opens the shown clip as it was left. Returns false for a clip not opened before, or when its notes have moved
    /// out of that view.
    bool recallClipView();
    /// The lower lane as of the last frame: when an action opens a clip together with a lane, that lane wins over the
    /// one the clip was left with.
    bool laneAsked = false;
    uint64_t lowerLaneSeen = 0;
    NoteLane noteLaneSeen = NoteLane::Velocity;
    bool shownDrum = false;
    double lastStep = 0;
    Splitter* laneDivider;
    // The curve toolbox right above the lower lane, while a curve is edited there: the clip lane's, the notes' curve's.
    LaneStrip *clipLaneStrip, *noteCurveStrip;
    float stripHeight = 0; // px the one shown takes, 0 with neither
    bool hitCurveOpen = false;
    float laneHeight = 0, glideFrom = 0; // px, see hitCurveGlide
    double glideStart = -1;
    float gridHeightSettled = 0; // the notes' height once the glide is over
    NoteId rowsFor;              // the hit whose row was brought into view
    ClipId rowsClip;
    PitchAxis::State rowsBefore{0, 0}; // the rows as they were before that

    friend class NoteGrid;
    friend class ExpressionLane;
    friend class NoteValueLane;
    friend class DrumLaneHeaders;
};

/// "C4", "F#2": MIDI note names with C4 = 60.
std::string pitchName(int pitch);
/// The curve a lower lane shows; nothing for the note values (Velocity, Chance...).
std::optional<expr::Curve> curveOf(NoteLane lane);
bool isBlackKey(int pitch);

} // namespace tessera
