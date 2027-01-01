#include "Shortcuts.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cassert>

namespace tessera {

namespace {

KeyChord K(int key, int mods = 0) { return {key, "", mods, false}; }
KeyChord C(const char* ch, int mods = 0) { return {0, ch, mods, false}; }
KeyChord Hold(KeyChord c) {
    c.hold = true;
    return c;
}

constexpr int S = kModShift;
constexpr int Ctl = kModCtrl;
constexpr int A = kModAlt;

std::vector<ActionInfo> buildTable() {
    using Ac = Action;
    using Sc = Scope;
    // Conflicts in EDITOR_UX §7 are resolved here; see docs/DECISIONS.md §12.
    return {
        {Ac::PlayStop, "Transport", "Play / stop", {K(GLFW_KEY_SPACE)}},
        {Ac::Stop, "Transport", "Stop (again: back to the start)", {K(GLFW_KEY_ENTER), K(GLFW_KEY_KP_ENTER)}},
        {Ac::PlayFromMouse, "Transport", "Play from mouse / selection start", {K(GLFW_KEY_SPACE, S)}},
        {Ac::Record, "Transport", "Record (right-click the button for settings)", {C("r")}},
        {Ac::CaptureMidi, "Transport", "Capture what was just played as a clip", {C("r", Ctl | S)}},
        {Ac::ToggleLoop, "Transport", "Loop on / off", {C("l")}},
        {Ac::LoopToSelection, "Transport", "Set loop to selection", {C("l", Ctl)}},
        {Ac::ToggleFollow, "Transport", "Follow playhead", {C("f", Ctl)}},
        {Ac::Fill, "Transport", "Fill (hold)", {Hold(K(GLFW_KEY_F1))}},

        // One key per view; the same key again goes back to where you were (docs/DECISIONS.md §224).
        {Ac::WidenClips, "Views", "Clips (again: go back)", {K(GLFW_KEY_F2)}},
        {Ac::ShowTimeline, "Views", "Timeline (again: go back)", {K(GLFW_KEY_F6)}},
        {Ac::ShowNotes, "Views", "Notes (again: go back)", {K(GLFW_KEY_F3)}},
        {Ac::ToggleDevices, "Views", "Devices (again: go back)", {K(GLFW_KEY_F4)}},
        {Ac::ToggleMixer, "Views", "Mixer (again: go back)", {K(GLFW_KEY_F5)}},
        {Ac::ToggleClipAutomation, "Views", "Clip automation, or the note values", {C("a")}},
        {Ac::ToggleNoteCurves, "Views", "Note curves (again: the notes)", {C("n")}, Sc::DetailPane},
        {Ac::ToggleInspector, "Views", "Inspector", {C("i")}},
        {Ac::SwitchPane, "Views", "Next pane", {K(GLFW_KEY_TAB)}},
        {Ac::MaximizePane, "Views", "Full size", {K(GLFW_KEY_TAB, S)}},
        {Ac::FindAnything, "Views", "Find a clip, track, command or device", {C("p", Ctl)}},
        {Ac::FullEditor, "Views", "Full editor (again: close)", {K(GLFW_KEY_ENTER, Ctl)}},

        {Ac::LaunchClip, "Clips", "Launch the selected clip", {K(GLFW_KEY_ENTER)}, Sc::Clips},
        {Ac::ClipLeft, "Clips", "Select the clip on the left", {K(GLFW_KEY_LEFT)}, Sc::Clips},
        {Ac::ClipRight, "Clips", "Select the clip on the right", {K(GLFW_KEY_RIGHT)}, Sc::Clips},
        {Ac::ClipUp, "Clips", "Select the clip above", {K(GLFW_KEY_UP)}, Sc::Clips},
        {Ac::ClipDown, "Clips", "Select the clip below", {K(GLFW_KEY_DOWN)}, Sc::Clips},

        {Ac::ToolPointer, "Tools", "Pointer", {C("s"), C("v")}},
        {Ac::ToolDraw, "Tools", "Draw", {C("d"), C("b")}},
        {Ac::ToolPaint, "Tools", "Paint", {C("p")}},
        {Ac::ToolErase, "Tools", "Erase", {C("e")}},
        {Ac::ToolSlice, "Tools", "Slice", {C("c")}},
        {Ac::ToolMute, "Tools", "Mute", {C("t")}},
        {Ac::ToolVelocity, "Tools", "Velocity", {C("y")}},
        {Ac::ToolZoom, "Tools", "Zoom (hold)", {Hold(C("z"))}},
        {Ac::ToolRange, "Tools", "Range", {C("r", A)}, Sc::TopPane},
        {Ac::StepInput, "Tools", "Step input", {C("r", Ctl)}},
        {Ac::KeyboardPlay, "Tools", "Keyboard play", {C("k", Ctl)}},
        {Ac::ToggleAudition, "Tools", "Hear notes while editing", {C("a", A)}},

        {Ac::Undo, "Edit", "Undo", {C("z", Ctl)}},
        {Ac::Redo, "Edit", "Redo", {C("z", Ctl | S), C("y", Ctl)}},
        {Ac::Cut, "Edit", "Cut", {C("x", Ctl)}},
        {Ac::Copy, "Edit", "Copy", {C("c", Ctl)}},
        {Ac::Paste, "Edit", "Paste", {C("v", Ctl)}},
        {Ac::PasteAtMouse, "Edit", "Paste at mouse", {C("v", Ctl | S)}},
        {Ac::PasteAtOriginalTime, "Edit", "Paste notes at original time", {C("v", Ctl | A)}},
        {Ac::Duplicate, "Edit", "Duplicate", {C("d", Ctl)}},
        {Ac::Delete, "Edit", "Delete", {K(GLFW_KEY_DELETE), K(GLFW_KEY_BACKSPACE)}},
        {Ac::DeleteClosingGap,
         "Edit",
         "Delete parts of a clip and close the gap",
         {K(GLFW_KEY_DELETE, S)},
         Sc::DetailPane},
        {Ac::DeleteTime, "Edit", "Delete time (the range closes up)", {K(GLFW_KEY_DELETE, Ctl | S)}, Sc::TopPane},
        {Ac::InsertSilence, "Edit", "Insert silence (as long as the range)", {C("i", Ctl | S)}, Sc::TopPane},
        {Ac::ToggleTakes, "Views", "Show or hide an audio clip's takes", {C("t", A)}, Sc::DetailPane},
        {Ac::SelectAll, "Edit", "Select all", {C("a", Ctl)}},
        {Ac::SelectNone, "Edit", "Select none", {C("a", Ctl | S)}},
        {Ac::SelectInvert, "Edit", "Invert selection", {C("i", Ctl)}},
        {Ac::Split, "Edit", "Split", {C("e", Ctl)}},
        {Ac::Glue, "Edit", "Glue", {C("j", Ctl)}},
        {Ac::Tie,
         "Notes and clips",
         "Tie notes: the next one plays on with no new gate (again: untie, keeping the glide)",
         {C("j")},
         Sc::DetailPane},
        {Ac::MakeUnique, "Edit", "Make unique", {C("u", Ctl)}},
        {Ac::Bounce, "Edit", "Bounce the selected track to a new track", {C("b", Ctl)}},
        {Ac::Quantize, "Notes and clips", "Quantize", {C("q")}},
        {Ac::QuantizeDialog, "Notes and clips", "Quantize…", {C("q", S)}},
        {Ac::TransposeUp,
         "Notes and clips",
         "Transpose up (a key step with scale snap); on a device setting, its next value",
         {K(GLFW_KEY_UP)}},
        {Ac::TransposeDown,
         "Notes and clips",
         "Transpose down (a key step with scale snap); on a device setting, its value before",
         {K(GLFW_KEY_DOWN)}},
        {Ac::OctaveUp, "Notes and clips", "Octave up", {K(GLFW_KEY_UP, S)}},
        {Ac::OctaveDown, "Notes and clips", "Octave down", {K(GLFW_KEY_DOWN, S)}},
        {Ac::NudgeLeft, "Notes and clips", "Nudge left", {K(GLFW_KEY_LEFT)}},
        {Ac::NudgeRight, "Notes and clips", "Nudge right", {K(GLFW_KEY_RIGHT)}},
        {Ac::NudgeFineLeft, "Notes and clips", "Nudge left (fine)", {K(GLFW_KEY_LEFT, Ctl | A)}},
        {Ac::NudgeFineRight, "Notes and clips", "Nudge right (fine)", {K(GLFW_KEY_RIGHT, Ctl | A)}},
        {Ac::NudgeBarLeft, "Notes and clips", "Nudge left one bar", {K(GLFW_KEY_LEFT, S)}},
        {Ac::NudgeBarRight, "Notes and clips", "Nudge right one bar", {K(GLFW_KEY_RIGHT, S)}},
        {Ac::LengthShorter, "Notes and clips", "Shorter by one grid step", {K(GLFW_KEY_LEFT, S | A)}},
        {Ac::LengthLonger, "Notes and clips", "Longer by one grid step", {K(GLFW_KEY_RIGHT, S | A)}},
        {Ac::VelocityUp, "Notes and clips", "Velocity +5%", {K(GLFW_KEY_UP, Ctl | A)}},
        {Ac::VelocityDown, "Notes and clips", "Velocity −5%", {K(GLFW_KEY_DOWN, Ctl | A)}},
        {Ac::VelocityUpFine, "Notes and clips", "Velocity +1%", {K(GLFW_KEY_UP, Ctl | A | S)}},
        {Ac::VelocityDownFine, "Notes and clips", "Velocity −1%", {K(GLFW_KEY_DOWN, Ctl | A | S)}},
        {Ac::CycleLeft, "Notes and clips", "Select previous note", {K(GLFW_KEY_LEFT, A)}},
        {Ac::CycleRight, "Notes and clips", "Select next note", {K(GLFW_KEY_RIGHT, A)}},
        {Ac::CycleUp, "Notes and clips", "Select note above", {K(GLFW_KEY_UP, A)}},
        {Ac::CycleDown, "Notes and clips", "Select note below", {K(GLFW_KEY_DOWN, A)}},
        {Ac::TransformBox, "Notes and clips", "Transform box", {C("t", Ctl | S)}, Sc::DetailPane},

        // The digits follow the curve toolbox from left to right. By key code: some keyboards type them with Shift.
        {Ac::CurveWobble, "Curves", "Wobble", {K(GLFW_KEY_1)}},
        {Ac::CurveRamp, "Curves", "Ramp", {K(GLFW_KEY_2)}},
        {Ac::CurveSwell, "Curves", "Swell", {K(GLFW_KEY_3)}},
        {Ac::CurveSteps, "Curves", "Steps", {K(GLFW_KEY_4)}},
        {Ac::CurveJitter, "Curves", "Jitter", {K(GLFW_KEY_5)}},
        {Ac::CurveFade, "Curves", "Fade", {K(GLFW_KEY_6)}},
        {Ac::CurveSmooth, "Curves", "Smooth", {K(GLFW_KEY_7)}},
        {Ac::CurveSimplify, "Curves", "Simplify", {K(GLFW_KEY_8)}},
        {Ac::CurveReverse, "Curves", "Reverse", {K(GLFW_KEY_9)}},
        {Ac::CurveInvert, "Curves", "Invert", {K(GLFW_KEY_0)}},

        {Ac::ZoomToFit, "Zoom and grid", "Zoom to fit", {C("f")}},
        {Ac::ZoomToSelection, "Zoom and grid", "Zoom to selection", {C("z")}},
        {Ac::ZoomIn, "Zoom and grid", "Zoom in", {C("="), C("=", S), K(GLFW_KEY_KP_ADD)}},
        {Ac::ZoomOut, "Zoom and grid", "Zoom out", {C("-"), K(GLFW_KEY_KP_SUBTRACT)}},
        {Ac::ZoomBack, "Zoom and grid", "Previous zoom", {C("[", Ctl)}},
        {Ac::ZoomForward, "Zoom and grid", "Next zoom", {C("]", Ctl)}},
        {Ac::GoToStart, "Zoom and grid", "Go to start", {K(GLFW_KEY_HOME)}},
        {Ac::GoToEnd, "Zoom and grid", "Go to end", {K(GLFW_KEY_END)}},
        {Ac::PageLeft, "Zoom and grid", "Scroll one screen left", {K(GLFW_KEY_PAGE_UP)}},
        {Ac::PageRight, "Zoom and grid", "Scroll one screen right", {K(GLFW_KEY_PAGE_DOWN)}},
        {Ac::FitAllTracks, "Zoom and grid", "Fit all tracks", {C("f", S)}, Sc::TopPane},
        {Ac::GridNarrower, "Zoom and grid", "Narrower grid", {C("1", Ctl)}},
        {Ac::GridWider, "Zoom and grid", "Wider grid", {C("2", Ctl)}},
        {Ac::GridTriplet, "Zoom and grid", "Triplet grid", {C("3", Ctl)}},
        {Ac::SnapToggle, "Zoom and grid", "Snap on / off", {C("4", Ctl)}},
        {Ac::ScaleFold, "Views", "Scale fold (only rows of the key)", {C("f", Ctl | S)}, Sc::DetailPane},
        {Ac::ToggleDrumView, "Views", "Drum lanes / keys", {C("g")}, Sc::DetailPane},

        {Ac::AddInstrumentTrack, "Tracks", "Add instrument track", {C("t", Ctl)}},
        {Ac::AddDrumTrack, "Tracks", "Add drum track", {C("t", Ctl | S)}, Sc::TopPane},
        {Ac::GroupTracks, "Tracks", "Group selected tracks", {C("g", Ctl)}, Sc::TopPane},
        {Ac::NextTrack, "Tracks", "Select next track", {K(GLFW_KEY_DOWN, Ctl)}},
        {Ac::PreviousTrack, "Tracks", "Select previous track", {K(GLFW_KEY_UP, Ctl)}},
        {Ac::MuteTracks, "Tracks", "Mute selected tracks", {C("m")}},
        {Ac::SoloTracks, "Tracks", "Solo selected tracks", {C("s", A)}},
        {Ac::MutePlayhead, "Tracks", "Turn the shown playhead off or on", {C("m", S)}, Sc::DetailPane},
        {Ac::AddMarker, "Tracks", "Add marker", {C("m", Ctl)}},
        {Ac::ResetTrackHeights, "Tracks", "Reset track heights (again: go back)", {C("f", A)}},
        {Ac::CollapseTracks, "Tracks", "Collapse all tracks (again: go back)", {C("c", A)}},

        {Ac::Help, "General", "Shortcut help", {C("/", S)}},
        {Ac::ExportMidi, "General", "Export MIDI…", {C("e", Ctl | S)}},
        {Ac::ExportAudio, "General", "Export audio…", {C("e", Ctl | A)}},
        {Ac::ImportAudio, "General", "Import audio…", {C("o", Ctl | S)}},
        {Ac::Close, "General", "Close editor", {K(GLFW_KEY_ESCAPE)}},
    };
}

bool matches(const KeyChord& chord, const KeyInput& in) {
    if (chord.hold || chord.mods != in.mods)
        return false;
    return chord.ch.empty() ? (chord.key != 0 && chord.key == in.key) : chord.ch == in.name;
}

std::string keyName(const KeyChord& c) {
    if (!c.ch.empty()) {
        std::string s = c.ch;
        for (char& ch : s)
            ch = char(toupper(static_cast<unsigned char>(ch)));
        return s;
    }
    if (c.key >= GLFW_KEY_0 && c.key <= GLFW_KEY_9)
        return std::string(1, char('0' + c.key - GLFW_KEY_0));
    switch (c.key) {
    case GLFW_KEY_SPACE:
        return "Space";
    case GLFW_KEY_ENTER:
        return "Enter";
    case GLFW_KEY_KP_ENTER:
        return "Num Enter";
    case GLFW_KEY_DELETE:
        return "Delete";
    case GLFW_KEY_BACKSPACE:
        return "Backspace";
    case GLFW_KEY_UP:
        return "↑";
    case GLFW_KEY_DOWN:
        return "↓";
    case GLFW_KEY_LEFT:
        return "←";
    case GLFW_KEY_RIGHT:
        return "→";
    case GLFW_KEY_HOME:
        return "Home";
    case GLFW_KEY_END:
        return "End";
    case GLFW_KEY_PAGE_UP:
        return "Page Up";
    case GLFW_KEY_PAGE_DOWN:
        return "Page Down";
    case GLFW_KEY_TAB:
        return "Tab";
    case GLFW_KEY_ESCAPE:
        return "Esc";
    case GLFW_KEY_KP_ADD:
        return "Num +";
    case GLFW_KEY_KP_SUBTRACT:
        return "Num −";
    case GLFW_KEY_F1:
        return "F1";
    case GLFW_KEY_F2:
        return "F2";
    case GLFW_KEY_F3:
        return "F3";
    case GLFW_KEY_F4:
        return "F4";
    case GLFW_KEY_F5:
        return "F5";
    case GLFW_KEY_F6:
        return "F6";
    case GLFW_KEY_F11:
        return "F11";
    default:
        return "?";
    }
}

} // namespace

const std::vector<ActionInfo>& actionTable() {
    static const std::vector<ActionInfo> table = buildTable();
    return table;
}

const ActionInfo& actionInfo(Action action) {
    for (const ActionInfo& info : actionTable())
        if (info.action == action)
            return info;
    assert(false && "action missing from the table");
    return actionTable().front();
}

bool worksIn(Scope binding, Scope place) {
    return binding == Scope::Everywhere || binding == place || (binding == Scope::TopPane && place == Scope::Clips);
}

std::optional<Action> findAction(const KeyInput& input, Scope place) {
    // Narrowest first: Enter launches a clip in the clips panel, and stops everywhere else.
    for (Scope scope : {Scope::Clips, Scope::DetailPane, Scope::TopPane, Scope::Everywhere}) {
        if (!worksIn(scope, place))
            continue;
        for (const ActionInfo& info : actionTable()) {
            if (info.scope != scope)
                continue;
            for (const KeyChord& chord : info.chords)
                if (matches(chord, input))
                    return info.action;
        }
    }
    return std::nullopt;
}

bool repeatsWhileHeld(Action action) {
    std::string group = actionInfo(action).group;
    return group != "Views" && group != "Transport" && group != "General" && group != "Curves" &&
           action != Action::LaunchClip && action != Action::ResetTrackHeights && action != Action::CollapseTracks;
}

bool isCurveAction(Action action) { return std::string(actionInfo(action).group) == "Curves"; }

const std::vector<RackKey>& rackKeys() {
    static const std::vector<RackKey> keys = {
        {K(GLFW_KEY_F11), "Full screen"}, {C("s", Ctl), "Save the patch"}, {C("s", Ctl | S), "Save the patch as"},
        {C("o", Ctl), "Open a patch"},    {C("n", Ctl), "New patch"},      {C("q", Ctl), "Quit Rack"},
    };
    return keys;
}

bool isRackKey(const KeyInput& input) {
    return std::any_of(rackKeys().begin(), rackKeys().end(), [&](const RackKey& k) { return matches(k.chord, input); });
}

std::vector<KeyConflict> keyConflicts() {
    std::vector<KeyConflict> out;
    const std::vector<ActionInfo>& table = actionTable();
    auto together = [](Scope a, Scope b) { return worksIn(a, b) || worksIn(b, a); };
    for (size_t i = 0; i < table.size(); i++)
        for (size_t k = 0; k < table[i].chords.size(); k++) {
            const KeyChord& chord = table[i].chords[k];
            for (const RackKey& r : rackKeys())
                if (r.chord == chord)
                    out.push_back({chord, table[i].action, std::nullopt});
            for (size_t j = i; j < table.size(); j++)
                for (size_t l = j == i ? k + 1 : 0; l < table[j].chords.size(); l++)
                    if (table[j].chords[l] == chord && together(table[i].scope, table[j].scope))
                        out.push_back({chord, table[i].action, table[j].action});
        }
    return out;
}

std::string modifierName(int bit) {
#ifdef ARCH_MAC
    return bit == kModCtrl ? "⌘" : bit == kModAlt ? "⌥" : "⇧";
#else
    return bit == kModCtrl ? "Ctrl" : bit == kModAlt ? "Alt" : "Shift";
#endif
}

std::string keyLabel(const KeyChord& c) { return keyName(c); }

std::string chordLabel(const KeyChord& c) {
#ifdef ARCH_MAC
    const char* between = "";
#else
    const char* between = "+";
#endif
    std::string s;
    for (int bit : {kModCtrl, kModAlt, kModShift})
        if (c.mods & bit)
            s += modifierName(bit) + between;
    return s + keyName(c);
}

std::string shortcutLabel(Action action) {
    const ActionInfo& info = actionInfo(action);
    return info.chords.empty() ? "" : chordLabel(info.chords.front());
}

std::string withShortcut(const std::string& text, Action action) {
    std::string key = shortcutLabel(action);
    return key.empty() ? text : text + "  (" + key + ")";
}

} // namespace tessera
