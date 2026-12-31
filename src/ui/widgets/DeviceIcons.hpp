#pragma once

/// The device strip's line icons, on the same 20 x 20 grid as Icons.hpp and drawn with draw::linePaths: one for each
/// device, modulator and setting, and one for each choice of a setting that is picked by its icon (docs/DECISIONS.md
/// §266).
namespace tessera::icons::dev {

inline constexpr const char* kPower = "M10 3V9|M6 5.5C4.01 7.18 3.28 9.92 4.18 12.37C5.07 14.81 7.4 16.44 10 "
                                      "16.44C12.6 16.44 14.93 14.81 15.82 12.37C16.72 9.92 15.99 7.18 14 5.5";
inline constexpr const char* kBack = "M12.5 5L7 10L12.5 15";
inline constexpr const char* kWave = "M2 10C4.5 2 7.5 2 10 10C12.5 18 15.5 18 18 10";
inline constexpr const char* kMap = "M5 15L15 5|M8 5H15V12";
inline constexpr const char* kCvOut =
    "M10 4C6.69 4 4 6.69 4 10C4 13.31 6.69 16 10 16C13.31 16 16 13.31 16 10C16 6.69 13.31 4 10 4Z|O10 10 2";
inline constexpr const char* kTriangle = "M2 10L6 4L14 16L18 10";
inline constexpr const char* kSawUp = "M3 16L16 4V16";
inline constexpr const char* kSawDown = "M4 16V4L17 16";
inline constexpr const char* kSquare = "M3 10V5H10V15H17V10";
inline constexpr const char* kSampleHold = "M2 12H6V5H10V15H14V8H18";
inline constexpr const char* kSmoothRandom =
    "M2 12C3.5 12 3.5 8 5.5 8C7.5 8 8 16.5 10.5 16.5C13 16.5 12 3 14 3C16 3 16 10 18 10";
inline constexpr const char* kTempo = "M7.8 3H12.2L15 17H5Z|M10 13L15.5 5.5";
inline constexpr const char* kPhase = "M5 3V17|M5 10C7 4 9 4 11 10C13 16 15 16 17 10";
inline constexpr const char* kUpAndDown = "M10 3V11|M6 7H14|M6 16H14";
inline constexpr const char* kUp = "M10 16V4|M5.5 8.5L10 4L14.5 8.5";
inline constexpr const char* kDown = "M10 4V16|M5.5 11.5L10 16L14.5 11.5";
inline constexpr const char* kFree =
    "M10 10C8 6.5 3 6.5 3 10C3 13.5 8 13.5 10 10C12 6.5 17 6.5 17 10C17 13.5 12 13.5 10 10";
inline constexpr const char* kEachBar = "M4 3V17|M8.5 5L16.5 10L8.5 15Z";
inline constexpr const char* kNote = "O6.8 15 2.6|M9.2 15V3.5C10 7 14.5 7 14.5 11";
inline constexpr const char* kRate = "M10 3.5C6.41 3.5 3.5 6.41 3.5 10C3.5 13.59 6.41 16.5 10 16.5C13.59 16.5 16.5 "
                                     "13.59 16.5 10C16.5 6.41 13.59 3.5 10 3.5Z|M10 6V10L13 12";
inline constexpr const char* kLength = "M3 5V15|M17 5V15|M6 10H14";
inline constexpr const char* kSmooth = "M2 14H6C10 14 9 6 13 6H18";
inline constexpr const char* kCount = "M4 16V10|M8 16V6|M12 16V12|M16 16V4";
inline constexpr const char* kRises = "M3 16L17 4V16Z";
inline constexpr const char* kFalls = "M3 4L17 16H3Z";
inline constexpr const char* kStays = "M3 15L9 6H17";
inline constexpr const char* kAgain =
    "M4 9C4 6 6 5 8 5H16|M13 2.5L16 5L13 7.5|M16 11C16 14 14 15 12 15H4|M7 12.5L4 15L7 17.5";
inline constexpr const char* kBend = "M3 16C12 16 16 12 17 4";
inline constexpr const char* kAttack = "M2 16L9 4V16";
inline constexpr const char* kDecay = "M3 4L10 13H17";
inline constexpr const char* kSustain = "M3 8H17|M3 16H17";
inline constexpr const char* kRelease = "M3 5H8L17 16";
inline constexpr const char* kKnob =
    "M10 4C6.69 4 4 6.69 4 10C4 13.31 6.69 16 10 16C13.31 16 16 13.31 16 10C16 6.69 13.31 4 10 4Z|M10 10L14 6";
inline constexpr const char* kFollows = "M3 14C6 14 6 6 10 6C14 6 14 11 17 11|O17 11 1.8";
inline constexpr const char* kForward = "M3 10H16|M11.5 5.5L16 10L11.5 14.5";
inline constexpr const char* kBackward = "M17 10H4|M8.5 5.5L4 10L8.5 14.5";
inline constexpr const char* kPingPong = "M3 10H17|M6.5 6.5L3 10L6.5 13.5|M13.5 6.5L17 10L13.5 13.5";
inline constexpr const char* kFreeze = "M7 4V16|M13 4V16";
inline constexpr const char* kPitch = "M10 3V17|M6.5 6.5L10 3L13.5 6.5|M6.5 13.5L10 17L13.5 13.5";
inline constexpr const char* kOctave = "M4 4H16|M4 16H16|M10 7V13";
inline constexpr const char* kKeySteps = "M3 16H7V12H11V8H15V4H17";
inline constexpr const char* kKey = "M7.5 3L6 17|M14 3L12.5 17|M3.5 7.5H17|M3 12.5H16.5";
inline constexpr const char* kVelocity = "M5 16V11|O5 9.5 1.7|M10 16V7|O10 5.5 1.7|M15 16V12|O15 10.5 1.7";
inline constexpr const char* kLowest = "M3 16H17|M10 3V12|M6.5 9L10 12.5L13.5 9";
inline constexpr const char* kHighest = "M3 4H17|M10 17V8|M6.5 11L10 7.5L13.5 11";
inline constexpr const char* kDice = "M4 4H16V16H4Z|O7.3 7.3 1.2|O10 10 1.2|O12.7 12.7 1.2";
inline constexpr const char* kNearest = "M3 10H17|M10 2V7|M7.5 5L10 7.5L12.5 5|M10 18V13|M7.5 15L10 12.5L12.5 15";
inline constexpr const char* kLeftOut = "M5 5L15 15|M15 5L5 15";
inline constexpr const char* kLegato = "M3 13H9V7H17";
inline constexpr const char* kScaled = "M4 6L12 14|M12 6L4 14|M16 5V15";
inline constexpr const char* kOverlap = "M3 7H12|M8 13H17";
inline constexpr const char* kInversion = "M4 15H12|M4 10H12|M16 16V5|M13.5 7.5L16 5L18.5 7.5";
inline constexpr const char* kClose = "M4 7H16|M4 10H16|M4 13H16";
inline constexpr const char* kOpen = "M4 3H16|M4 10H16|M4 17H16";
inline constexpr const char* kDropTwo = "M4 4H16|M4 7H16|M4 16H16";
inline constexpr const char* kStrum = "M4 15H8|M7 10H11|M10 5H14|M16 4V16";
inline constexpr const char* kSwing = "M4 4V16|M11 4V16|M16 7V16";
inline constexpr const char* kAccent = "M4 5L16 10L4 15";
inline constexpr const char* kLatch = "M6 9V6.5C6 4.29 7.79 2.5 10 2.5C12.21 2.5 14 4.29 14 6.5V9|M4.5 9H15.5V17H4.5Z";
inline constexpr const char* kFade = "M4 16V4|M8.5 16V8|M13 16V11|M17 16V14";
inline constexpr const char* kRepeats = "M4 5V15|M9 5V15|M14 5V15";
inline constexpr const char* kGrid = "M3 4V16|M10 7V16|M17 4V16|M6.5 11V16|M13.5 11V16";
inline constexpr const char* kLowNote = "M4 16H16|M4 11H10";
inline constexpr const char* kHighNote = "M4 4H16|M10 9H16";
inline constexpr const char* kEvery = "O4 10 2|M8.7 10H11|O16 10 2";
inline constexpr const char* kChannel = "M10 3C6.13 3 3 6.13 3 10C3 13.87 6.13 17 10 17C13.87 17 17 13.87 17 10C17 "
                                        "6.13 13.87 3 10 3Z|O6.5 10 1.1|O10 6.5 1.1|O13.5 10 1.1";
inline constexpr const char* kSpeed = "M3.2 14.5C1.73 11.35 2.62 7.61 5.35 5.45C8.08 3.3 11.92 3.3 14.65 5.45C17.38 "
                                      "7.61 18.27 11.35 16.8 14.5|M10 11.5L13.5 7|O10 11.5 1.5";
inline constexpr const char* kOver = "M3 4V16|M17 4V16|M6 10H14|M8 7.8L5.8 10L8 12.2|M12 7.8L14.2 10L12 12.2";
inline constexpr const char* kOffset = "M5 4V6|M5 9V11|M5 14V16|M15 4V16|M8 10H12";
inline constexpr const char* kPart = "M7 4H3V16H7|M13 4H17V16H13";
inline constexpr const char* kShuffle = "M3 6H6L14 14H17|M3 14H6L14 6H17|M15 4L17 6L15 8|M15 12L17 14L15 16";
inline constexpr const char* kVoices = "M4 15H16|M4 10H16|M4 5H16";
inline constexpr const char* kPen = "M4 16L5 12.5L13.5 4L16 6.5L7.5 15Z|M11.8 5.7L14.3 8.2";
inline constexpr const char* kReset = "M5 6C6.95 3.61 10.3 2.92 13.03 4.34C15.76 5.75 17.13 8.89 16.3 11.86C15.47 "
                                      "14.82 12.67 16.8 9.6 16.59C6.53 16.38 4.02 14.05 3.6 11|M4.5 2.5V6.5H8.5";
inline constexpr const char* kPlayheads = "M5 5H9L7 8Z|M7 8V17|M12 5H16L14 8Z|M14 8V17";
inline constexpr const char* kMotion = "M2 14C5 14 5 6 9 6C13 6 12 13 17 11|M14 8L17.5 11L14 14";
inline constexpr const char* kTranspose = "M3 13H9V17H3Z|M14 16V4|M11 7L14 4L17 7";
inline constexpr const char* kChord = "O4 10 1.6|M9 5H17|M9 10H17|M9 15H17";
inline constexpr const char* kArpeggiator = "M2 16H6|M6 12H10|M10 8H14|M14 4H18";
inline constexpr const char* kFilter = "M3 4H17L12 11V17L8 15V11Z";
inline constexpr const char* kHumanize = "O4 9 1.6|O10 12 1.6|O16 7 1.6|M4 3V17|M10 3V17|M16 3V17";
inline constexpr const char* kEnvelope = "M2 16L6 4L10 10H14L18 16";
inline constexpr const char* kCurve = "M3 15C8 15 7 5 11 5C15 5 14 12 17 12|O3 15 1.6|O17 12 1.6";

/// The Arpeggiator's orders, in the order of its Pattern choices: most draw the notes they play.
inline constexpr const char* kOrders[] = {
    "M3 15.5L7.7 11.8L12.3 8.2L17 4.5",                                   // Up
    "M3 4.5L7.7 8.2L12.3 11.8L17 15.5",                                   // Down
    "M3 15.5L5.8 11.8L8.6 8.2L11.4 4.5L14.2 8.2L17 11.8",                 // Up-down
    "M3 15.5L5 11.8L7 8.2L9 4.5L11 4.5L13 8.2L15 11.8L17 15.5",           // Up & down
    "M3 4.5L5.8 8.2L8.6 11.8L11.4 15.5L14.2 11.8L17 8.2",                 // Down-up
    "M3 4.5L5 8.2L7 11.8L9 15.5L11 15.5L13 11.8L15 8.2L17 4.5",           // Down & up
    "M3 15.5L6.5 4.5L10 12.8L13.5 7.3L17 10",                             // Converge
    "M3 10L6.5 12.8L10 7.3L13.5 15.5L17 4.5",                             // Diverge
    "M3 15.5L5 4.5L7 12.8L9 7.3L11 10L13 7.3L15 12.8L17 4.5",             // Converge & diverge
    "M3 15.5L5.8 11.8L8.6 15.5L11.4 8.2L14.2 15.5L17 4.5",                // Thumb up
    "M3 15.5L5 11.8L7 15.5L9 8.2L11 15.5L13 4.5L15 15.5L17 8.2",          // Thumb up-down
    "M3 15.5L5.8 4.5L8.6 11.8L11.4 4.5L14.2 8.2L17 4.5",                  // Pinky up
    "M3 15.5L5 4.5L7 11.8L9 4.5L11 8.2L13 4.5L15 11.8L17 4.5",            // Pinky up-down
    "M3 12H6|M7 6H10|M11 14H14|M15 8H18",                                 // As played
    "M4 4H16V16H4Z|O7.3 7.3 1.2|O10 10 1.2|O12.7 12.7 1.2",               // Random
    "M4 4H16V16H4Z|O7.3 12.7 1.5|O12.7 7.3 1.5",                          // Random other
    "M4 4H16V16H4Z|O10 10 1.7",                                           // Random once
    "M3 6H6L14 14H17|M3 14H6L14 6H17|M15 4L17 6L15 8|M15 12L17 14L15 16", // Shuffle
    "M3 13H6V9H9V13H12V6H15V10H18",                                       // Walk
    "M4 4H8V8H4Z|M12 4H16V8H12Z|M4 12H8V16H4Z|M12 12H16V16H12Z",          // Pattern
    "M4 5H16|M4 10H16|M4 15H16",                                          // Chord
};
/// A playhead's step orders after "In order": the hops it makes.
inline constexpr const char* kStepOrders[] = {
    "M3 14L17 6L6 14L14 6",   // Outside in
    "M9 14L6 6L14 14L3 6",    // Inside out
    "M3 14L10 6L6.5 14L14 6", // Odd then even
    "M7 14L16 6L3 14L11 6",   // Shuffle
};

} // namespace tessera::icons::dev
