#pragma once

#include "../model/ArrangementEdits.hpp"
#include "../model/AudioRegions.hpp"
#include "../model/AutomationEdits.hpp"
#include "../model/Chord.hpp"
#include "../model/CurveEdits.hpp"
#include "../model/ExpressionEdits.hpp"
#include "../model/LiveShapes.hpp"
#include "../model/NoteEdits.hpp"
#include "../model/Render.hpp"
#include "../model/ScaleRef.hpp"
#include "../model/Types.hpp"
#include "interaction/Axes.hpp"
#include "interaction/InspectorFocus.hpp"
#include "interaction/Navigation.hpp"
#include "interaction/Snap.hpp"

#include <array>
#include <jansson.h>

#include <map>
#include <optional>
#include <set>

namespace tessera {

enum class Pane { Top, Detail, Mixer };

/// Where an editor is shown: the full-window overlay, or inside the widened Tessera panel.
enum class Surface { Overlay, Panel };

/// Ghost notes in the piano roll (EDITOR_UX §4.1): other notes drawn faintly behind the clip being edited.
enum class GhostSource { None, Track, AllTracks, OtherClips };

/// The per-note lanes the piano roll's lower pane can show (EDITOR_UX §4.6).
/// The track's note curves follow, by slot (docs/DECISIONS.md §212).
enum class NoteLane {
    Velocity,
    Release,
    Chance,
    VelocitySpread,
    Repeats,
    Micro,
    Pitch,
    Timbre,
    Pressure,
    Curve1,
    Curve2,
    Curve3,
    Curve4,
    Curve5,
    Curve6,
    Curve7,
    Curve8
};
/// The lower lane of note curve slot `slot`, and the slot a lane shows (-1 for the others).
inline NoteLane curveLane(int slot) { return NoteLane(int(NoteLane::Curve1) + slot); }
inline int curveSlotOf(NoteLane lane) {
    return int(lane) >= int(NoteLane::Curve1) ? int(lane) - int(NoteLane::Curve1) : -1;
}

/// Note editing tools (EDITOR_UX §4.2-4.3). The zoom tool is a hold key (Z), not a selectable tool.
enum class Tool : int { Pointer, Draw, Paint, Erase, Slice, Mute, Velocity };

/// The selected notes and the clip they belong to. Not saved: a selection lasts for the session.
struct NoteSelection {
    ClipId clip;
    edits::IdSet notes;

    bool empty() const { return notes.empty(); }
    bool contains(NoteId id) const { return notes.count(id) > 0; }
    bool operator==(const NoteSelection& o) const { return clip == o.clip && notes == o.notes; }
};

/// The lane being edited, its selected points (indices into its points) and the part of it picked with Select
/// (docs/design/CURVES.md). While a lane is set, its editor's tool strip is the curve toolbox. Not saved.
struct AutoSelection {
    LaneOwner owner;
    AutomationId lane;
    autoEdits::Selection points;
    curveEdits::Part part; // empty: none picked

    bool empty() const { return points.empty(); }
    bool on(LaneOwner o, AutomationId l) const { return owner == o && lane == l; }
};

/// The kinds of curve a curve toolbox works on: a lane, the curve on the notes, or the lower pane's own curve.
enum class CurveTarget { Lane, Notes, Canvas };

/// The toolbox button under the mouse: the curve it works on shows which of its lines the button would change.
struct CurveReachHint {
    const void* from = nullptr; // the toolbox that set it, null for none
    double at = -1;             // when: it says so again every frame, so nothing stays lit after it is gone
    CurveTarget target = CurveTarget::Lane;
    curveEdits::Change change = curveEdits::Change::Smooth;
};

/// The curve edited on the notes in the piano roll (docs/design/CURVES.md step 4). It is drawn on every note, and
/// while `editing` the tool strip is its toolbox. The notes an edit reaches are the selected notes, or every note
/// when none is selected.
struct NoteCurvePick {
    std::optional<expr::Curve> curve;
    bool editing = false;
    TrackId track; // the piano roll's track and clip, kept up to date by the piano roll
    ClipId clip;
    curveEdits::Part part; // a picked part of time across the clip
    edits::IdSet partNotes; // not empty: the part is the span of a shape put on these picked notes, and goes with them
    Tool noteTool = Tool::Pointer; // the note tool to go back to: the curves have their own
};

/// What Delete, Ctrl/Cmd+D and Ctrl/Cmd+A act on in the song pane: clips after a click in the lanes, tracks after a
/// click in the headers, the clip launcher's slot after a click there, and so on.
enum class SongTarget { Clips, Tracks, Automation, Range, Slots };

/// The slot the clips panel's keys act on. It holds while `clip` is still the open clip; picking a clip some other
/// way moves it (see clipActions::slotCursor). Session only.
struct SlotCursor {
    TrackId track;
    int scene = 0;
    ClipId clip;         // the open clip when the slot was picked
    bool reveal = false; // scroll it into view, once
};

/// The views with a key of their own (docs/DECISIONS.md §224).
enum class EditorView { Clips, Timeline, Notes, Devices, Mixer };
constexpr int kEditorViews = 5;

/// What the editor showed and where the keys went, to go back to it when a view's key is pressed again.
struct ViewLayout {
    Pane focus = Pane::Detail;
    std::optional<Pane> maximized;
    bool clipsWide = false, mixerOpen = false, deviceStrip = false;
    uint64_t stripOpenedFor = 0;
    SongTarget songTarget = SongTarget::Tracks;
};

/// How the lower pane showed a clip when it was left: its zoom, scroll and lane. Opening the clip again brings them
/// back.
struct ClipView {
    TimeAxis::State time{0, 0};
    PitchAxis::State pitch{0, 0};
    double pitchHeight = 0;  // how tall the notes were: another height centres on the same rows
    bool automation = false; // the lower lane showed the clip's automation, else `lane`
    NoteLane lane = NoteLane::Velocity;
    // Not saved with the patch: a patch always opens on its notes.
    std::optional<expr::Curve> curve; // the curve on the notes
    bool curves = false;              // the notes were in curve mode
    bool curvesInLane = false;        // with its toolbox on the lower lane
};

/// A time range across tracks in the arranger (EDITOR_UX §6.4).
struct ArrangerRange {
    Tick from = 0, to = 0;
    std::vector<TrackId> tracks;

    bool empty() const { return to <= from || tracks.empty(); }
    bool covers(TrackId id) const { return std::find(tracks.begin(), tracks.end(), id) != tracks.end(); }
};

/// Layout and view settings of one editor surface. The overlay and the panel each keep their own, so
/// sizing one window's panes never moves the other. Everything else is shared (EditorState).
/// EditorState's lowerLane value for the playheads' time map (docs/design/PLAYHEADS.md §3.3); no lane ID is this.
constexpr uint64_t kTimeMapLane = ~uint64_t(0);
/// EditorState's lowerLane value for a Curve modulator's shape (EditorState::curveModulator).
constexpr uint64_t kCurveLane = ~uint64_t(0) - 1;
/// EditorState's lowerLane value for the clip's automation: what EditorState::clipControl picks, whether or not the
/// shown clip has a lane for it yet (docs/DECISIONS.md §221).
constexpr uint64_t kClipAutomationLane = ~uint64_t(0) - 2;

struct ViewState {
    float headerWidth = 190;        // track header column, px at 100% scale
    float launcherPanelWidth = 233; // px: the clips beside the timeline, three scenes by default
    float mixerHeight = 260;        // px when open
    double launcherScrollX = 0;     // px across the track columns
    double launcherScrollY = 0;     // px down the scenes
    // The piano roll's lower lane, px as last dragged; 0 = the default. Curves drawn in detail have their own.
    double lowerLaneHeight = 0; // note values, note curves, clip automation
    double curveHeight = 0;     // a Curve modulator
    double hitCurveHeight = 0;  // zoomed onto a drum hit's curve

    /// Forgets the clips panel scroll, which belongs to one song. The pane layout stays.
    void forgetSong();

    /// Starting layout for the in-panel editor, which is only 380 px tall at 100% rack zoom.
    static ViewState compact() {
        ViewState v;
        v.headerWidth = 168;        // room for the transport, the tools and the song's grid and key icons
        v.launcherPanelWidth = 160; // two scenes: the panel editor is small and the timeline needs room
        return v;
    }
};

/// Editor settings kept by the Tessera module, so they survive closing the editor and are saved in the patch
/// under "ui". UI thread only.
/// The key picker's choice while it is open: the piano roll shows it before it is applied.
struct KeyPreview {
    bool active = false;
    ScaleRef song;                   // the song key
    ClipId clip;                     // the clip whose own key is being picked, if any
    std::optional<ScaleRef> clipKey; // that clip's key; empty = it follows the song
};

struct EditorState {
    static constexpr int kPanelMinHp = 30; // the controls alone (24 before MAIN, DECISIONS §103)
    static constexpr int kPanelEditorMinHp = 48;
    static constexpr int kPanelMaxHp = 160;

    // Shared by both surfaces: what you work on follows you.
    TrackId selectedTrack;               // the track the piano roll shows
    ClipId selectedClip;                 // the clip it shows, when that clip is on the selected track
    std::vector<TrackId> selectedTracks; // header multi-selection, session only
    FollowMode follow = FollowMode::Page;

    // Shared by both surfaces: what is open follows you too. Only zoom, scroll and sizes differ (ViewState).
    bool deviceStrip = true; // the selected track's devices show above its notes (docs/DEVICES.md §1.1)
    bool drumLanes = true;   // drum tracks show lanes and step cells (G switches to the keys)
    bool mixerOpen = false;  // the notes pane shows the mixer
    uint64_t lowerLane = 0;  // the piano roll's lower pane: 0 = a note lane, else a clip lane
    /// What the clip automation view shows, by what it moves: opening another clip shows the same thing there. Only
    /// what it plays, its name and its settings matter. Session only.
    std::optional<AutomationEnvelope> clipControl;
    std::optional<PendingLane> pendingLane;
    /// Shows `like` (a lane of the track or of any clip) in the clip automation view.
    void showClipControl(const AutomationEnvelope& like) {
        clipControl = like;
        lowerLane = kClipAutomationLane;
    }
    NoteLane noteLane = NoteLane::Velocity;
    // The panes.
    float topFraction = 0.45f; // share of the height above the splitter
    bool inspectorOpen = true;
    InspectorFocus inspector; // which tab it shows, and its folded sections
    Pane focus = Pane::Detail;
    std::optional<Pane> maximized;
    bool clipsWide = false; // performing: the clips take the width, the timeline folds to a strip (F2)
    /// Where each view's key goes back to when it is pressed again, by EditorView. Session only.
    std::array<std::optional<ViewLayout>, kEditorViews> viewBack;
    /// What the editor shows now, and the reverse.
    ViewLayout layout() const {
        return {focus, maximized, clipsWide, mixerOpen, deviceStrip, stripOpenedFor, songTarget};
    }
    void restoreLayout(const ViewLayout& l);
    // Where the views are. One editor drives them (EditorContext::drivesView); the other copies. A zero zoom means
    // "not set yet": the view fits its content the first time it opens.
    TimeAxis::State arranger{0, 0};
    TimeAxis::State detail{0, 0};
    PitchAxis::State pitch{0, 0};
    double pitchViewHeight = 0; // how tall the driving editor's notes view is: the other centres on the same rows
    double trackScroll = 0;
    std::map<uint64_t, ClipView> clipViews; // how each clip was left, by ClipId value
    static constexpr size_t kMaxClipViews = 512;
    /// Remembers how `clip` shows now.
    void rememberClipView(ClipId clip, const ClipView& view);
    /// How tall each curve's whole range draws on the notes, in rows (the height grip), by track and curve: a pan of
    /// ±5 V and a 1 V detune ask for different heights. Only the ones changed are held.
    std::map<std::pair<uint64_t, int>, float> noteCurveRows;
    static constexpr float kCurveRows = 3, kMinCurveRows = 1, kMaxCurveRows = 24;
    float curveRowsOf(TrackId track, expr::Curve curve) const;
    void setCurveRows(TrackId track, expr::Curve curve, float rows);
    TimeAxis::State curveTime{0, 0};         // the curve pane's zoom and scroll, session only
    uint64_t curveTimeFor = 0;               // the ModulatorId `curveTime` belongs to
    std::map<uint64_t, double> trackHeights; // by TrackId value
    std::map<uint64_t, double> laneHeights;  // by AutomationId value
    std::set<uint64_t> foldedInputs;         // the master's input strips folded in the mixer, session only
    std::set<uint64_t> foldedMixerGroups;    // groups whose tracks' strips are folded in the mixer, session only
    std::set<uint64_t> foldedGroups;         // by GroupId value
    // The Master row showing its lanes, by TrackId value. Tracks open with openMix (§201); a track ID here comes from
    // a patch saved before, and moves to openMix the first time the rows are laid out.
    std::set<uint64_t> openAutomation;
    // Open folds of the rows under tracks (docs/DECISIONS.md §197, §201): (TrackId value, part key), key 0 = the
    // track's own arrow (its lanes, parts, sends and what it receives), shared by the track headers and the mixer.
    // Everything starts folded.
    std::set<std::pair<uint64_t, uint64_t>> openMix;
    /// Opens the rows under a track so one of its lanes shows: the track's arrow, and the arrow of `part` (a
    /// SendFrom key) when the lane belongs to a part. The master's lanes have their own fold.
    void showLaneRows(uint64_t track, bool master, uint64_t part = 0) {
        if (master) {
            openAutomation.insert(track);
            return;
        }
        openMix.insert({track, 0});
        if (part != 0)
            openMix.insert({track, part});
    }
    static constexpr double kDefaultTrackHeight = 32; // for tracks never resized: one line of 30 px slots (§188)
    /// How tall a track's row is: what it was dragged to, else the default.
    double trackHeight(TrackId id) const {
        auto it = trackHeights.find(id.value);
        return it == trackHeights.end() ? kDefaultTrackHeight : it->second;
    }
    static constexpr double kDefaultLaneHeight = 44; // for lanes never resized: the name, then its chips and value
    /// How tall an automation lane's row is.
    double laneHeight(AutomationId id) const {
        auto it = laneHeights.find(id.value);
        return it == laneHeights.end() ? kDefaultLaneHeight : it->second;
    }
    /// Whether a track or lane row has a height of its own.
    bool hasRowHeights() const { return !trackHeights.empty() || !laneHeights.empty(); }
    /// Gives every track and lane row its default height. With nothing to reset, brings back the heights the last
    /// reset took away.
    void toggleRowHeights();
    /// Whether the rows under any track, or the Master, are open.
    bool hasOpenTracks() const { return !openMix.empty() || !openAutomation.empty(); }
    /// Closes the rows under every track and the Master. With none open, opens the ones closed last. Groups stay.
    void toggleOpenTracks();
    /// What the two above took away, to go back to. Session only.
    struct RowsBefore {
        std::map<uint64_t, double> trackHeights, laneHeights;
        std::set<uint64_t> openAutomation;
        std::set<std::pair<uint64_t, uint64_t>> openMix;
    } rowsBefore;
    // The device strip, session only: IDs, so nothing points into the song across frames.
    uint64_t openModulator = 0; // ModulatorId whose settings are open beside its section
    // The strip's modulator sections (docs/DECISIONS.md §163, §167): open, or folded to a rail. SONG and TRACK start
    // folded. A device shows its own modulators once its wave button is pressed (`deviceModsOpen`).
    bool songModsOpen = false, trackModsOpen = false;
    bool songModsOpenNarrow = false, trackModsOpenNarrow = false; // the same in a narrow strip
    std::map<uint64_t, bool> deviceModsOpen;                      // saved with the patch, like `foldedDevices`
    std::set<uint64_t> foldedDevices; // folded to their title row, by DeviceId value (docs/DECISIONS.md §196)
    // What is selected in the strip, to copy, paste, duplicate or delete (docs/DECISIONS.md §163): cards (DeviceIds),
    // modulator rows (ModulatorIds) and whole sections (the strip's section keys).
    std::vector<uint64_t> stripDevices, stripModulators, stripSections;
    bool stripSelected() const { return !stripDevices.empty() || !stripModulators.empty() || !stripSections.empty(); }
    uint64_t selectedDevice = 0;   // DeviceId of the selected card (Delete removes it)
    uint64_t stripOpenedFor = 0;   // TrackId whose empty device strip was opened by hand
    uint64_t selectedPlayhead = 0; // PlayheadId shown on the Playheads card, the ruler and the lower pane
    uint64_t curveModulator = 0;   // the Curve modulator the lower pane shows. Session only.
    TrackId curveOpenedOn;         // the track selected when the curve pane opened

    /// Closes the curve pane when another track was selected since it opened: a curve belongs to the track you opened
    /// it on.
    void closeCurveIfTrackChanged();

    float uiScale = 0; // overlay size; 0 = follow Rack's UI scale
    int panelHp = kPanelMinHp;

    // Editing, shared by both surfaces
    Tool tool = Tool::Pointer;
    SnapSetting snap;     // the notes, drums, audio and lower-pane editors
    SnapSetting songSnap; // the song pane: the timeline and its lanes
    /// The grid a pane edits with: the song pane has its own.
    SnapSetting& snapOf(Pane pane) { return pane == Pane::Top ? songSnap : snap; }
    Tick lastLength = kPpq / 4; // the Draw tool uses the length and velocity of the last note touched
    float lastVelocity = 0.8f;
    uint8_t lastChannel = 1;                 // ...and its channel
    bool audition = true;                    // play notes as they are drawn or moved
    regions::QuantizeSettings audioQuantize; // what Q does to audio: its grid, strength and loudest-hits threshold
    bool transformBox = true;                // show the stretch frame around multi-note selections
    bool noteBadges = true;                  // chance, repeats and conditions drawn on notes
    bool showSwing = true;                   // swing ticks on moved notes and swung grid lines in the piano roll
    GhostSource ghosts = GhostSource::None;
    std::vector<ClipId> layered;   // clips opened together (EDITOR_UX §4.9), session only
    render::Options exportOptions; // the MIDI export dialog's last settings
    TrackId ghostTrack;            // GhostSource::Track
    // Scale tools (DESIGN.md §13). They do nothing while the key is chromatic.
    bool scaleHighlight = true;   // tint scale rows, mark the root, flag notes outside the key
    bool scaleSnap = false;       // new and moved notes land on the key; Up/Down step through it
    bool scaleFold = false;       // only rows of the key are shown
    bool keyMovesNotes = true;    // a key change moves notes to the new key, same degrees
    KeyPreview keyPreview;        // session only
    ChordStamp chord;             // Draw places this chord
    NoteSelection selection;      // session only
    arrange::IdSet clipSelection; // arranger instances, session only
    // The timeline clips the last audio drop made. Their title bars show the big form ("92 BPM · 2 bars ·
    // Stretch") for as long as they are what is selected. Session only.
    arrange::IdSet freshAudio;
    AutoSelection autoSelection;                     // session only
    // Which editing the panes are in. Here, not in the views: the in-panel editor stays alive behind the full one,
    // and both must agree on what is being edited (docs/DECISIONS.md §220). Session only.
    SongTarget songTarget = SongTarget::Tracks;
    SlotCursor slotCursor;
    std::optional<std::pair<Tick, Tick>> revealSpan; // the timeline scrolls this into view, once
    bool clipLaneFocus = false;                      // the piano roll edits the clip lane in its lower pane
    CurveType pointKind = CurveType::Linear;         // for the first points of an empty curve: the kind chosen on one
    std::optional<curveEdits::ShapeKind> armedShape; // the next drag across a lane places this shape
    std::optional<LiveCurveShape> liveShape;         // a shape with handles, until Keep; session only
    CurveReachHint reachHint;           // the curve button under the mouse, whose lines light up; session only
    curveEdits::Part canvasPart;        // the part picked in the lower pane's curve editor (CurveCanvas); session only
    NoteCurvePick noteCurve;            // the curve on the piano roll's notes; session only
    bool lineTool = false;              // the curve toolbox's Line: Draw makes straight lines
    curveEdits::CurveShape copiedShape; // the curve toolbox's Copy shape, for any curve; session only
    ArrangerRange range;                // the arranger's time selection, session only
    // The drum hit whose curve the lower pane is zoomed onto (double-click its stem), session only. Esc goes back.
    ClipId curveFocusClip;
    NoteId curveFocusNote;
    bool rangeTool = false;             // drags in the arranger select time ranges
    bool ripple = false;                // edit mode: deleting closes gaps (EDITOR_UX §6.4)
    bool stackClips = true;             // overlapping clips on a track stack and play together
    bool automationFollowsClips = true; // moving or copying clips carries track automation
    // Playing notes into the editor (EDITOR_UX §4.2, §4.10). Session only.
    bool stepInput = false;    // played notes are written at the step cursor
    Tick stepCursor = 0;       // clip ticks
    bool keyboardPlay = false; // the computer keyboard plays notes
    int keyboardOctave = 0;    // octaves above or below C4
    float keyboardVelocity = 100.f / 127;

    ViewState overlay;
    ViewState panel = ViewState::compact();

    ViewState& view(Surface s) { return s == Surface::Overlay ? overlay : panel; }

    /// A new song starts clean: selections, the open clip, layered and ghost clips, the step cursor and both views'
    /// per-song state are forgotten. Preferences (tools, snap, scale switches, export settings, layout, the panel's
    /// width) stay.
    void forgetSong();

    json_t* toJson() const;
    /// Missing or bad fields keep their defaults. Reads the single-view layout of milestone 3 as the overlay.
    static EditorState fromJson(const json_t* j);
};

} // namespace tessera
