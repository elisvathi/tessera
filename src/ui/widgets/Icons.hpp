#pragma once

/// Tessera's line icons: SVG path data on a 20 x 20 grid, drawn with draw::linePaths. One icon means one thing
/// wherever it shows (docs/DECISIONS.md §221).
namespace tessera::icons {

// Curve tools
inline constexpr const char* kSelect = "M5 3L5 16L8.5 12.5L11 17.5L13 16.6L10.6 11.6L15 11.6Z";
inline constexpr const char* kDraw = "M4 16L5 12L13 4L16 7L8 15Z|M11.5 5.5L14.5 8.5";
inline constexpr const char* kLine = "M4.5 15.5L15.5 4.5|O4 16 1.9|O16 4 1.9";
inline constexpr const char* kErase = "M8 17L3.5 12.5L11 5L16.5 10.5L10 17Z|M7.2 8.8L12.7 14.3|M10 17L17 17";
inline constexpr const char* kWobble = "M2 10Q4.25 4 6.5 10T11 10T15.5 10T18 8";
inline constexpr const char* kRamp = "M3 15L7 15L13 5L17 5";
inline constexpr const char* kRampDown = "M3 5L7 5L13 15L17 15";
inline constexpr const char* kSwell = "M2 15C7 15 7 4.5 10 4.5C13 4.5 13 15 18 15";
inline constexpr const char* kSteps = "M3 15L6.5 15L6.5 11.5L10 11.5L10 8L13.5 8L13.5 4.5L17 4.5";
inline constexpr const char* kFade = "M2 15L7 5L13 5L18 15M2 15L18 15";
inline constexpr const char* kJitter = "M2 11L4.5 7L7 13L9.5 5.5L12 12.5L14.5 8L18 10";
inline constexpr const char* kSmooth = "M2 13L5 7L8 13L11 7|M11 10C13 10 14 10 18 10";
inline constexpr const char* kSimplify = "M3 14L10 6L17 14|O3 14 1.9|O10 6 1.9|O17 14 1.9";
inline constexpr const char* kQuantize = "M4 3.5L4 16.5|M10 3.5L10 16.5|M16 3.5L16 16.5|O10 8 1.9|O16 12 1.9";
inline constexpr const char* kReverse = "M3 7L17 7|M13.5 3.5L17 7L13.5 10.5|M17 13L3 13|M6.5 9.5L3 13L6.5 16.5";
inline constexpr const char* kInvert = "M7 3L7 17|M3.5 6.5L7 3L10.5 6.5|M13 17L13 3|M9.5 13.5L13 17L16.5 13.5";
inline constexpr const char* kHold = "M3 14L9 14L9 6L17 6|O9 14 1.9";
inline constexpr const char* kStraight = "M3 14L17 6|O3 14 1.9";
inline constexpr const char* kCurved = "M3 14C10 14 10 6 17 6|O3 14 1.9";
inline constexpr const char* kCopy = "M7 7h9v9h-9z|M4 13V4h9";
inline constexpr const char* kPaste = "M6 4h8v13h-8z|M8 3h4v3h-4z|M8.5 10h3|M8.5 13h3";
inline constexpr const char* kClear = "M5 5L15 15|M15 5L5 15";

// The piano roll's lower lane
inline constexpr const char* kNotes = "M7 14.5L7 4.5L15.5 3L15.5 13|O5.1 14.6 2.2|O13.6 13.1 2.2";
inline constexpr const char* kNoteValues = "M4 17L4 9|M10 17L10 5|M16 17L16 11|O4 7.5 1.8|O10 3.8 1.8|O16 9.5 1.8";
inline constexpr const char* kAutomation = "M3 15L8 7L12 12L17 4|O8 7 1.7|O12 12 1.7";
inline constexpr const char* kTurnKnob =
    "M14.5 10C14.5 12.5 12.5 14.5 10 14.5C7.5 14.5 5.5 12.5 5.5 10C5.5 7.5 7.5 5.5 10 "
    "5.5C12.5 5.5 14.5 7.5 14.5 10Z|M10 10L10 6.5|M2.5 5L2.5 2.5L5 2.5|M15 2.5L17.5 2.5"
    "L17.5 5|M17.5 15L17.5 17.5L15 17.5|M5 17.5L2.5 17.5L2.5 15";
inline constexpr const char* kMidi =
    "M18 10C18 14.4 14.4 18 10 18C5.6 18 2 14.4 2 10C2 5.6 5.6 2 10 2C14.4 2 18 5.6 18 10Z"
    "|O5.4 10.6 1.1|O6.8 7 1.1|O10 5.5 1.1|O13.2 7 1.1|O14.6 10.6 1.1";
inline constexpr const char* kJack =
    "M6 3L14 3L18 10L14 17L6 17L2 10Z|M13.4 10C13.4 11.9 11.9 13.4 10 13.4C8.1 13.4 6.6 "
    "11.9 6.6 10C6.6 8.1 8.1 6.6 10 6.6C11.9 6.6 13.4 8.1 13.4 10Z";
inline constexpr const char* kRecord = "O10 10 5.5";
inline constexpr const char* kMore = "O4.5 10 1.5|O10 10 1.5|O15.5 10 1.5";

// Commands, in menus and the Inspector
inline constexpr const char* kLaunch = "M6 4L16 10L6 16Z";
inline constexpr const char* kRename = "M10 4L10 16|M7.5 4L12.5 4|M7.5 16L12.5 16";
inline constexpr const char* kColour = "M10 3C13 7 15 9 15 12C15 15 12.8 17 10 17C7.2 17 5 15 5 12C5 9 7 7 10 3Z";
inline constexpr const char* kDuplicate = "M7 7h9v9h-9z|M4 13V4h9";
inline constexpr const char* kLoop =
    "M4 9C4 6 6 5 8 5L16 5|M13 2.5L16 5L13 7.5|M16 11C16 14 14 15 12 15L4 15|M7 12.5L4 15L7 17.5";
inline constexpr const char* kLaunchQuantize =
    "M16.5 10C16.5 13.59 13.59 16.5 10 16.5C6.41 16.5 3.5 13.59 3.5 10C3.5 6.41 6.41 3.5 10 3.5C13.59 3.5"
    " 16.5 6.41 16.5 10Z|M10 6L10 10L13 12";
inline constexpr const char* kNext = "M4 5L4 15|M8 10L16.5 10|M13 6.5L16.5 10L13 13.5";
inline constexpr const char* kKey = "M8 3.5L6.5 16.5|M13.5 3.5L12 16.5|M4 7.8L16.5 7.8|M3.5 12.2L16 12.2";
inline constexpr const char* kDevices = "M2.5 6L8.5 6L8.5 14L2.5 14Z|M11.5 6L17.5 6L17.5 14L11.5 14Z|M8.5 10L11.5 10";
inline constexpr const char* kPlace = "M3 4L17 4|M10 7L10 13.5|M7 10.5L10 13.5L13 10.5|M3 16.5L17 16.5";
inline constexpr const char* kBounce = "M10 4L16.5 4L16.5 16L10 16|M3 10L12 10|M9 7L12 10L9 13";
inline constexpr const char* kFile = "M5 3L12 3L15 6L15 17L5 17Z|M12 3L12 6L15 6";
inline constexpr const char* kFolder = "M2.5 16L2.5 4.5L8 4.5L10 7L17.5 7L17.5 16Z";
inline constexpr const char* kSave = "M3.5 3.5L14 3.5L16.5 6L16.5 16.5L3.5 16.5Z|M6.5 3.5L6.5 7.5L12.5 7.5L12.5 "
                                     "3.5|M6.5 16.5L6.5 11.5L13.5 11.5L13.5 16.5";
inline constexpr const char* kImport = "M10 2.5L10 11.5|M6.5 8L10 11.5L13.5 8|M3 12L3 16.5L17 16.5L17 12";
inline constexpr const char* kExport = "M10 11.5L10 2.5|M6.5 6L10 2.5L13.5 6|M3 12L3 16.5L17 16.5L17 12";
inline constexpr const char* kVoices = "M3 14.5L9 14.5|M7 10L13 10|M11 5.5L17 5.5";
inline constexpr const char* kInput =
    "M3 10L10 10|M7 7L10 10L7 13|M17.5 10C17.5 11.66 16.16 13 14.5 13C12.84 13 11.5 11.66 11.5 10C11.5 8."
    "34 12.84 7 14.5 7C16.16 7 17.5 8.34 17.5 10Z";
inline constexpr const char* kRecording =
    "M16.5 10C16.5 13.59 13.59 16.5 10 16.5C6.41 16.5 3.5 13.59 3.5 10C3.5 6.41 6.41 3.5 10 3.5C13.59 3.5"
    " 16.5 6.41 16.5 10Z|O10 10 3";
inline constexpr const char* kLanes = "M3 4L17 4L17 8L3 8Z|M6 11.5L17 11.5|M6 15.5L17 15.5|M3 11.5L3 15.5";
inline constexpr const char* kOutput =
    "M6 3L14 3L18 10L14 17L6 17L2 10Z|M13.4 10C13.4 11.88 11.88 13.4 10 13.4C8.12 13.4 6.6 11.88 6.6 10C6"
    ".6 8.12 8.12 6.6 10 6.6C11.88 6.6 13.4 8.12 13.4 10Z";
inline constexpr const char* kSend = "M4 16C4 9 8 7 16 7|M12.5 3.5L16 7L12.5 10.5";
inline constexpr const char* kGroup = "M6 4L4 4L4 16L6 16|M9 6L16 6|M9 10L16 10|M9 14L16 14";
inline constexpr const char* kUndo = "M7 4L3.5 7.5L7 11|M3.5 7.5L12 7.5C18 7.5 18 15.5 12 15.5L8 15.5";
inline constexpr const char* kRedo = "M13 4L16.5 7.5L13 11|M16.5 7.5L8 7.5C2 7.5 2 15.5 8 15.5L12 15.5";
inline constexpr const char* kAdd = "M10 4L10 16|M4 10L16 10";
inline constexpr const char* kFind =
    "M13.5 8.5C13.5 11.26 11.26 13.5 8.5 13.5C5.74 13.5 3.5 11.26 3.5 8.5C3.5 5.74 5.74 3.5 8.5 3.5C11.26"
    " 3.5 13.5 5.74 13.5 8.5Z|M12.3 12.3L17 17";
inline constexpr const char* kMixer = "M5 3L5 17|M10 3L10 17|M15 3L15 17|M3 12L7 12|M8 6L12 6|M13 10L17 10";
inline constexpr const char* kClips =
    "M3 4L9 4L9 9L3 9Z|M11 4L17 4L17 9L11 9Z|M3 11L9 11L9 16L3 16Z|M11 11L17 11L17 16L11 16Z";
inline constexpr const char* kTimeline = "M3 4L11 4L11 7L3 7Z|M8 8.5L17 8.5L17 11.5L8 11.5Z|M3 13L9 13L9 16L3 16Z";
inline constexpr const char* kSwing = "M3 5L3 15|M9.5 5L9.5 15|M12.5 5L12.5 15|M17 5L17 15";
inline constexpr const char* kSnap =
    "M4 4L4 10C4 18 16 18 16 10L16 4L12 4L12 10C12 13 8 13 8 10L8 4Z|M4 7.3L8 7.3|M12 7.3L16 7.3";
inline constexpr const char* kView = "M2.5 10C5 5.5 15 5.5 17.5 10C15 14.5 5 14.5 2.5 10Z|O10 10 2.1";
inline constexpr const char* kTempo = "M7.8 3L12.2 3L15 17L5 17Z|M10 13L15.5 5.5";
inline constexpr const char* kChange = "M4 16L12 8|M14 3L14 7|M12 5L16 5|M16.5 9.5L16.5 12.5|M15 11L18 11";
inline constexpr const char* kInspector = "M3 4L17 4L17 16L3 16Z|M12 4L12 16";
inline constexpr const char* kTogether = "M3 4L13 4L13 8L3 8Z|M7 12L17 12L17 16L7 16Z|M10 8L10 12";
inline constexpr const char* kHelp =
    "M17 10C17 13.87 13.87 17 10 17C6.13 17 3 13.87 3 10C3 6.13 6.13 3 10 3C13.87 3 17 6.13 17 10Z|M8 8C8"
    " 5.5 12 5.5 12 8C12 9.8 10 9.6 10 11.5|O10 14 0.9";
inline constexpr const char* kDrum = "M3 7C3 3.8 17 3.8 17 7C17 10.2 3 10.2 3 7Z|M3 7L3 13C3 16.8 17 16.8 17 13L17 7";
inline constexpr const char* kAudio = "M3 8.5L3 11.5|M6.5 5.5L6.5 14.5|M10 3L10 17|M13.5 6.5L13.5 13.5|M17 8.5L17 11.5";
inline constexpr const char* kFullSize = "M12 3L17 3L17 8|M17 3L11.5 8.5|M8 17L3 17L3 12|M3 17L8.5 11.5";
// Two notes as the piano roll draws them. Not kNotes, which is the pane's own button right beside it.
inline constexpr const char* kNoteBlocks = "M2.5 11.5H8.5V15H2.5Z|M10.5 5H17.5V8.5H10.5Z";
inline constexpr const char* kNoteCurve = "M3 15L17 15|M3 12C6 3 8 3 10 9S14 14 17 6";
inline constexpr const char* kPianoKeys =
    "M3 4L17 4L17 16L3 16Z|M7.7 11L7.7 16|M12.3 11L12.3 16|M6.4 4L6.4 11L9 11L9 4|"
    "M11 4L11 11L13.6 11L13.6 4";
inline constexpr const char* kStepRows = "M3 4.5L6 4.5L6 7.5L3 7.5Z|M10 4.5L13 4.5L13 7.5L10 7.5Z|"
                                         "M6.5 12.5L9.5 12.5L9.5 15.5L6.5 15.5Z|M14 12.5L17 12.5L17 15.5L14 15.5Z";
inline constexpr const char* kDelete =
    "M4 6L16 6|M8 6L8 3.5L12 3.5L12 6|M5.5 6L6.5 16.5L13.5 16.5L14.5 6|M8.6 9L8.6 13.5|M11.4 9L11.4 13.5";
inline constexpr const char* kEdit = "M4 16L5 12L13 4L16 7L8 15Z|M11.5 5.5L14.5 8.5";
inline constexpr const char* kMute = "M3 8L6 8L10 4.5L10 15.5L6 12L3 12Z|M13 8L17 12|M17 8L13 12";
inline constexpr const char* kVolume =
    "M3 8L6 8L10 4.5L10 15.5L6 12L3 12Z|M13 7.5C14.5 9 14.5 11 13 12.5|M15.3 5.5C18 8 18 12 15.3 14.5";
inline constexpr const char* kPan = "M3 10L17 10|M6 7L3 10L6 13|M14 7L17 10L14 13|O10 10 1.9";
inline constexpr const char* kPower = "M6.6 5.4C1.8 8.4 3.4 16.6 10 16.6C16.6 16.6 18.2 8.4 13.4 5.4|M10 2.8L10 9.6";
inline constexpr const char* kStop = "M5.5 5.5L14.5 5.5L14.5 14.5L5.5 14.5Z";
inline constexpr const char* kLength =
    "M3 5L3 15|M17 5L17 15|M5.5 10L14.5 10|M8 7.5L5.5 10L8 12.5|M12 7.5L14.5 10L12 12.5";
inline constexpr const char* kDice = "M4 4L16 4L16 16L4 16Z|O7.3 7.3 1.2|O10 10 1.2|O12.7 12.7 1.2";
inline constexpr const char* kRange = "M10 3L10 17|M7 6L10 3L13 6|M7 14L10 17L13 14";
inline constexpr const char* kMarker = "M5 17L5 3L15 3L12.5 6.5L15 10L5 10";
inline constexpr const char* kSplit = "M10 3L10 17|M7 10L3 10|M5 8L3 10L5 12|M13 10L17 10|M15 8L17 10L15 12";
inline constexpr const char* kJoin = "M10 3L10 17|M3 10L7 10|M5 8L7 10L5 12|M17 10L13 10|M15 8L13 10L15 12";
inline constexpr const char* kReset =
    "M5 6.5C8 3 14 3.5 16 8C17.5 12 14.5 16.5 10 16.5C7 16.5 5 15 4 12.5|M4.5 3L4.5 7L8.5 7";
inline constexpr const char* kTime =
    "M16.5 10C16.5 13.6 13.6 16.5 10 16.5C6.4 16.5 3.5 13.6 3.5 10C3.5 6.4 6.4 3.5 10 3.5C13.6 3.5 16.5 6"
    ".4 16.5 10Z|M10 6L10 10L13 12";
inline constexpr const char* kPosition = "M3 4L3 16|M6 10L16 10|M13 7L16 10L13 13";
inline constexpr const char* kMotion = "M3 13C6 13 6 6 9 6C12 6 12 13 15 13|M13 10.5L15.5 13L13 15.5";
inline constexpr const char* kLink = "M8 12L12 8|M9 6L11 4C14 1.5 18.5 6 16 9L14 11|M11 14L9 16C6 18.5 1.5 14 4 11L6 9";
inline constexpr const char* kSettings = "M3 6L17 6|M3 14L17 14|O7 6 2.2|O13 14 2.2";
inline constexpr const char* kCheck = "M4 10.5L8.5 15L16 5.5";
inline constexpr const char* kInto = "M7.5 5.5L12 10L7.5 14.5";
inline constexpr const char* kOpen = "M5.5 7.5L10 12L14.5 7.5";
inline constexpr const char* kUp = "M10 16L10 4|M5 9L10 4L15 9";
inline constexpr const char* kDown = "M10 4L10 16|M5 11L10 16L15 11";
inline constexpr const char* kLeft = "M16 10L4 10|M9 5L4 10L9 15";
inline constexpr const char* kRight = "M4 10L16 10|M11 5L16 10L11 15";
inline constexpr const char* kCut =
    "M6 3.5L13 14|M14 3.5L7 14|M7.5 15.5C7.5 18 3.5 18 3.5 15.5C3.5 13 7.5 13 7.5 15.5Z|"
    "M16.5 15.5C16.5 18 12.5 18 12.5 15.5C12.5 13 16.5 13 16.5 15.5Z";
inline constexpr const char* kPitch = "M7 16L7 4|M3.5 7.5L7 4L10.5 7.5|M12 16L17 16|M12 11L17 11|M12 6L17 6";
inline constexpr const char* kSelectAll = "M4 7L4 4L7 4|M13 4L16 4L16 7|M16 13L16 16L13 16|M7 16L4 16L4 13|"
                                          "M7.5 7.5L12.5 7.5L12.5 12.5L7.5 12.5Z";
inline constexpr const char* kUngroup = "M6 4L4 4L4 7|M4 13L4 16L6 16|M9 6L16 6|M9 14L16 14|M7 10L16 10";
inline constexpr const char* kUnlink =
    "M9 6L11 4C14 1.5 18.5 6 16 9L14 11|M11 14L9 16C6 18.5 1.5 14 4 11L6 9|M5 4L6.5 5.5|"
    "M14.5 14.5L16 16";

} // namespace tessera::icons
