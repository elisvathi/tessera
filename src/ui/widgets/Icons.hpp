#pragma once

/// Tessera's line icons: SVG path data on a 20 x 20 grid, drawn with draw::linePaths. One icon means one thing
/// wherever it shows (docs/DECISIONS.md §221).
namespace tessera::icons {

// Curve tools
constexpr const char* kSelect = "M5 3L5 16L8.5 12.5L11 17.5L13 16.6L10.6 11.6L15 11.6Z";
constexpr const char* kDraw = "M4 16L5 12L13 4L16 7L8 15Z|M11.5 5.5L14.5 8.5";
constexpr const char* kLine = "M4.5 15.5L15.5 4.5|O4 16 1.9|O16 4 1.9";
constexpr const char* kErase = "M8 17L3.5 12.5L11 5L16.5 10.5L10 17Z|M7.2 8.8L12.7 14.3|M10 17L17 17";
constexpr const char* kWobble = "M2 10Q4.25 4 6.5 10T11 10T15.5 10T18 8";
constexpr const char* kRamp = "M3 15L7 15L13 5L17 5";
constexpr const char* kSwell = "M2 15C7 15 7 4.5 10 4.5C13 4.5 13 15 18 15";
constexpr const char* kSteps = "M3 15L6.5 15L6.5 11.5L10 11.5L10 8L13.5 8L13.5 4.5L17 4.5";
constexpr const char* kJitter = "M2 11L4.5 7L7 13L9.5 5.5L12 12.5L14.5 8L18 10";
constexpr const char* kSmooth = "M2 13L5 7L8 13L11 7|M11 10C13 10 14 10 18 10";
constexpr const char* kSimplify = "M3 14L10 6L17 14|O3 14 1.9|O10 6 1.9|O17 14 1.9";
constexpr const char* kQuantize = "M4 3.5L4 16.5|M10 3.5L10 16.5|M16 3.5L16 16.5|O10 8 1.9|O16 12 1.9";
constexpr const char* kReverse = "M3 7L17 7|M13.5 3.5L17 7L13.5 10.5|M17 13L3 13|M6.5 9.5L3 13L6.5 16.5";
constexpr const char* kInvert = "M7 3L7 17|M3.5 6.5L7 3L10.5 6.5|M13 17L13 3|M9.5 13.5L13 17L16.5 13.5";
constexpr const char* kHold = "M3 14L9 14L9 6L17 6|O9 14 1.9";
constexpr const char* kStraight = "M3 14L17 6|O3 14 1.9";
constexpr const char* kCurved = "M3 14C10 14 10 6 17 6|O3 14 1.9";
constexpr const char* kCopy = "M7 7h9v9h-9z|M4 13V4h9";
constexpr const char* kPaste = "M6 4h8v13h-8z|M8 3h4v3h-4z|M8.5 10h3|M8.5 13h3";
constexpr const char* kClear = "M5 5L15 15|M15 5L5 15";

// The piano roll's lower lane
constexpr const char* kNotes = "M7 14.5L7 4.5L15.5 3L15.5 13|O5.1 14.6 2.2|O13.6 13.1 2.2";
constexpr const char* kNoteValues = "M4 17L4 9|M10 17L10 5|M16 17L16 11|O4 7.5 1.8|O10 3.8 1.8|O16 9.5 1.8";
constexpr const char* kAutomation = "M3 15L8 7L12 12L17 4|O8 7 1.7|O12 12 1.7";
constexpr const char* kTurnKnob = "M14.5 10C14.5 12.5 12.5 14.5 10 14.5C7.5 14.5 5.5 12.5 5.5 10C5.5 7.5 7.5 5.5 10 "
                                  "5.5C12.5 5.5 14.5 7.5 14.5 10Z|M10 10L10 6.5|M2.5 5L2.5 2.5L5 2.5|M15 2.5L17.5 2.5"
                                  "L17.5 5|M17.5 15L17.5 17.5L15 17.5|M5 17.5L2.5 17.5L2.5 15";
constexpr const char* kMidi = "M18 10C18 14.4 14.4 18 10 18C5.6 18 2 14.4 2 10C2 5.6 5.6 2 10 2C14.4 2 18 5.6 18 10Z"
                              "|O5.4 10.6 1.1|O6.8 7 1.1|O10 5.5 1.1|O13.2 7 1.1|O14.6 10.6 1.1";
constexpr const char* kJack = "M6 3L14 3L18 10L14 17L6 17L2 10Z|M13.4 10C13.4 11.9 11.9 13.4 10 13.4C8.1 13.4 6.6 "
                              "11.9 6.6 10C6.6 8.1 8.1 6.6 10 6.6C11.9 6.6 13.4 8.1 13.4 10Z";
constexpr const char* kRecord = "O10 10 5.5";
constexpr const char* kMore = "O4.5 10 1.5|O10 10 1.5|O15.5 10 1.5";

} // namespace tessera::icons
