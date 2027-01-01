#pragma once

#include <optional>
#include <string>
#include <vector>

/// The editor's keymap (EDITOR_UX §7) as one table. Key handling, tooltips and the help overlay all read
/// it, so a binding is written exactly once. Designed so user remapping can replace the table later.
namespace tessera {

enum class Action {
    // Transport
    PlayStop,
    Stop,
    PlayFromMouse,
    Record,
    CaptureMidi,
    DeleteTime,
    InsertSilence,
    ToggleLoop,
    LoopToSelection,
    ToggleFollow,
    Fill,
    // Tools
    ToolPointer,
    ToolDraw,
    ToolPaint,
    ToolErase,
    ToolSlice,
    ToolMute,
    ToolVelocity,
    ToolZoom,
    ToolRange,
    StepInput,
    KeyboardPlay,
    ToggleAudition,
    // Edit
    Undo,
    Redo,
    Cut,
    Copy,
    Paste,
    PasteAtMouse,
    PasteAtOriginalTime,
    Duplicate,
    Delete,
    DeleteClosingGap,
    ToggleTakes,
    SelectAll,
    SelectNone,
    SelectInvert,
    Split,
    Glue,
    Tie,
    MakeUnique,
    Bounce,
    Quantize,
    QuantizeDialog,
    TransposeUp,
    TransposeDown,
    OctaveUp,
    OctaveDown,
    NudgeLeft,
    NudgeRight,
    NudgeFineLeft,
    NudgeFineRight,
    NudgeBarLeft,
    NudgeBarRight,
    LengthShorter,
    LengthLonger,
    VelocityUp,
    VelocityDown,
    VelocityUpFine,
    VelocityDownFine,
    CycleLeft,
    CycleRight,
    CycleUp,
    CycleDown,
    TransformBox,
    // The curve being edited (widgets/CurveToolbox)
    CurveWobble,
    CurveRamp,
    CurveSwell,
    CurveSteps,
    CurveJitter,
    CurveFade,
    CurveSmooth,
    CurveSimplify,
    CurveReverse,
    CurveInvert,
    // View
    ZoomToFit,
    ZoomToSelection,
    ZoomIn,
    ZoomOut,
    ZoomBack,
    ZoomForward,
    GoToStart,
    GoToEnd,
    PageLeft,
    PageRight,
    FitAllTracks,
    GridNarrower,
    GridWider,
    GridTriplet,
    SnapToggle,
    ScaleFold,
    ToggleInspector,
    SwitchPane,
    MaximizePane,
    WidenClips, // shows the clips (F2); the name is kept for saved key maps
    ShowTimeline,
    ShowNotes,
    ToggleClipAutomation,
    ToggleNoteCurves,
    ToggleDevices,
    ToggleMixer, // shows the mixer (F5); the name is kept for saved key maps
    ToggleDrumView,
    FindAnything,
    FullEditor,
    // The clips panel
    LaunchClip,
    ClipLeft,
    ClipRight,
    ClipUp,
    ClipDown,
    // Tracks
    AddInstrumentTrack,
    AddDrumTrack,
    GroupTracks,
    NextTrack,
    PreviousTrack,
    MuteTracks,
    SoloTracks,
    MutePlayhead,
    AddMarker,
    ResetTrackHeights,
    CollapseTracks,
    // General
    Help,
    ExportMidi,
    ExportAudio,
    ImportAudio,
    Close,
    Count
};

/// Modifier bits. kCtrl means Cmd on macOS.
enum : int { kModShift = 1, kModCtrl = 2, kModAlt = 4 };

/// Where a binding applies, and also the place the keys go now. Pane-scoped bindings let the two panes reuse a chord.
/// The clips panel is a part of the top pane: there its own keys come first, then the top pane's, then the rest.
enum class Scope { Everywhere, TopPane, DetailPane, Clips };

/// True when a binding with this scope works in `place`.
bool worksIn(Scope binding, Scope place);

struct KeyChord {
    int key = 0;    // GLFW key code for keys without a printable name (Space, arrows, F-keys, ...)
    std::string ch; // lowercase key name for printable keys ("d", "[", "="); empty when `key` is used
    int mods = 0;
    bool hold = false; // acts while held (momentary tool), as opposed to on press

    bool operator==(const KeyChord& o) const { return key == o.key && ch == o.ch && mods == o.mods; }
};

struct ActionInfo {
    Action action;
    const char* group;
    const char* label;
    std::vector<KeyChord> chords;
    Scope scope = Scope::Everywhere;
};

const std::vector<ActionInfo>& actionTable();
const ActionInfo& actionInfo(Action action);

/// A key press as the editor sees it. `name` is Rack's keyName (layout-correct for printable keys).
struct KeyInput {
    int key;
    std::string name;
    int mods;
};

/// The action bound to a key press in the given place (pressed, not held, bindings). The narrowest scope wins.
std::optional<Action> findAction(const KeyInput& input, Scope place);

/// A key Rack keeps while the full editor is open (saving, the patch, full screen). No action may use one.
struct RackKey {
    KeyChord chord;
    const char* what;
};
const std::vector<RackKey>& rackKeys();
/// True when a key press is one of Rack's own.
bool isRackKey(const KeyInput& input);

/// Two actions one chord could mean in the same place, or an action on a key Rack keeps (`second` empty).
struct KeyConflict {
    KeyChord chord;
    Action first;
    std::optional<Action> second;
};
/// Every chord with two meanings. A test keeps this list to the few that are meant, so a new shortcut can't quietly
/// take another one's key.
std::vector<KeyConflict> keyConflicts();

/// Whether holding the key down does the action again and again. Views, the transport, the curve tools and the
/// actions that go back when pressed again act once per press: held, they would flicker back and forth.
bool repeatsWhileHeld(Action action);

/// Whether an action is one of the curve toolbox's: it goes to the curve being edited, wherever in the pane that is.
bool isCurveAction(Action action);

/// "Ctrl+Shift+Z", or "⌘⇧Z" on macOS. Empty when the action has no binding.
std::string shortcutLabel(Action action);
/// "Loop  (L)": a tooltip with the action's shortcut, or just `text` when it has none.
std::string withShortcut(const std::string& text, Action action);
std::string chordLabel(const KeyChord& chord);
/// The chord's key alone, without the keys held down with it: "Z", "Delete".
std::string keyLabel(const KeyChord& chord);
/// What one modifier bit is called on this computer: "Ctrl", or "⌘" on macOS.
std::string modifierName(int bit);

} // namespace tessera
