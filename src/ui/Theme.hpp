#pragma once

#include <rack.hpp>

#include <string>

#include <cstdint>
#include <memory>

/// Every color, size and font used by Tessera's UI. Views never hard-code these values.
namespace tessera::theme {

struct Palette {
    NVGcolor bg0;    // canvas: grids, timeline, slots
    NVGcolor bg1;    // surface: panels, headers, toolbars
    NVGcolor bg2;    // raised controls, hover
    NVGcolor line0;  // sub-grid lines
    NVGcolor line1;  // beat lines
    NVGcolor line2;  // bar lines
    NVGcolor text0;  // primary text
    NVGcolor text1;  // secondary text
    NVGcolor text2;  // disabled, hints
    NVGcolor accent; // focus, selection, primary actions
    NVGcolor record;
    NVGcolor play;
    NVGcolor queue;
    NVGcolor select; // selection outlines and rubber bands
    NVGcolor ground; // behind the panes
    NVGcolor ink;    // text and marks on an accent or state fill
    NVGcolor onTile; // text and marks on a track-coloured note, clip or slot
    bool dark;
};

/// The editor's colour schemes. Follow Rack uses Plaster with light panels and Slate with dark ones.
enum class Scheme {
    FollowRack,
    Plaster,
    Sand,
    Slate,
    Gruvbox,
    Nord,
    Catppuccin,
    OneDark,
    Monokai,
    Carbon,
    TokyoNight,
    RosePine,
    Kanagawa
};
constexpr Scheme kSchemes[] = {Scheme::FollowRack, Scheme::Plaster, Scheme::Sand,       Scheme::Slate,
                               Scheme::Carbon,     Scheme::Gruvbox, Scheme::Nord,       Scheme::Catppuccin,
                               Scheme::OneDark,    Scheme::Monokai, Scheme::TokyoNight, Scheme::RosePine,
                               Scheme::Kanagawa};

Scheme scheme();
void setScheme(Scheme s);
const char* schemeName(Scheme s);
/// The name the plugin settings store, so adding or removing a scheme never changes what a saved choice means.
const char* schemeId(Scheme s);
/// The scheme saved as `id`; Follow Rack for an unknown one.
Scheme schemeFromId(const std::string& id);

/// The editor's palette, from the chosen scheme.
const Palette& colors();
/// Module panels: the chosen scheme, so with Follow Rack they follow Rack's "prefer dark panels" setting like
/// every other module, and with a scheme picked they wear it.
const Palette& panelColors();
/// Module displays: a dark screen in every scheme.
const Palette& screenColors();
/// Changes whenever any palette above resolves differently, so cached drawings know to redraw.
uint64_t generation();

/// The piano roll's keys: ivory and ebony, a little softer on dark schemes so they don't glare.
struct KeyColors {
    NVGcolor ivory;      // white key top
    NVGcolor ivoryShade; // white key back end and front lip
    NVGcolor gap;        // between white keys
    NVGcolor ebony;      // black key top
    NVGcolor ebonyDeep;  // black key back end
    NVGcolor gloss;      // black key front edge
    NVGcolor label;      // C names on white keys
    NVGcolor labelSoft;  // other names on white keys
};
const KeyColors& keyColors();

/// The device strip's blocks and pictures (docs/DEVICES.md §1.1), made from the editor's palette so they follow every
/// scheme. A picture draws notes going in as `ghost` outlines and notes coming out in its block's colour.
struct DeviceColors {
    NVGcolor ground;    // behind the blocks
    NVGcolor card;      // a block
    NVGcolor cardEdge;  // its outline
    NVGcolor mods;      // the modulators' part of a block, and the song's and track's modulators
    NVGcolor modsEdge;  // the lines between its columns
    NVGcolor modsRow;   // a hovered row in them
    NVGcolor screen;    // a picture's background
    NVGcolor tag;       // a cell
    NVGcolor tagHover;  // a hovered cell
    NVGcolor tagEdge;   // the outline of a small button
    NVGcolor idle;      // the icon of a cell that does nothing now, or of a switch that is off
    NVGcolor ghost;     // notes going in
    NVGcolor ghostDash; // notes left out (drawn dashed)
    NVGcolor base;      // the time line under a picture
    NVGcolor tick;      // small marks on it
    NVGcolor guide;     // grey arrows, crosses and stems
    NVGcolor key;       // a piano key that is out of the key
    NVGcolor keyBlack;
    NVGcolor stepUp;   // a Pattern step moved up (octaves, semitones)
    NVGcolor stepDown; // and down
};
const DeviceColors& deviceColors();

/// "Colour scheme" items: one check item per scheme.
void appendSchemeMenu(rack::ui::Menu* menu);

/// A track or clip colour as stored in the song, tuned for the editor's scheme: deeper on light ones.
/// Stands in for a track's colour where there is no track.
constexpr uint32_t kNoTrackColor = 0x9AA1AB;
NVGcolor track(uint32_t color, float alpha = 1.f);
/// The master's colour where a track would show its own: its lane, its Track Out screen.
constexpr uint32_t kMasterColor = 0xC9CED6;

NVGcolor rgb(uint32_t hex, float alpha = 1.f);

/// `base` sunk a little: darker rows and lanes. `strength` is for dark schemes; light ones need far less.
NVGcolor recessed(const Palette& p, NVGcolor base, float strength);

/// Each modulator's colour: its rows, its rings on the knobs it moves, its mapping highlight. Picked from a set
/// that stays clear of the accent and of each other, by modulator ID so it never changes.
NVGcolor modulatorColor(uint64_t modulatorId);
/// A take's colour in the audio editor, by its place among the clip's takes (-1 is the clip's own).
inline NVGcolor takeColor(int take) { return modulatorColor(uint64_t(take + 2)); }
/// A playhead's colour, by its colour index (docs/design/PLAYHEADS.md §3.2): its chip, its line over the notes.
NVGcolor playheadColor(int index);

/// The "Own" mark of a clip with its own devices: light on a dark backing in every scheme, so it reads on any clip
/// colour. Lit: a light pill with dark ink; unlit: a dark pill ringed in light.
struct OwnMarkColors {
    NVGcolor lit;
    NVGcolor litInk;
    NVGcolor unlit;
    NVGcolor unlitInk;
    NVGcolor edge;
};
const OwnMarkColors& ownMarkColors();

namespace fonts {
std::shared_ptr<rack::window::Font> ui();
std::shared_ptr<rack::window::Font> uiStrong();
std::shared_ptr<rack::window::Font> mono();
} // namespace fonts

/// Sizes in px at 100% scale.
namespace metrics {
constexpr float kSpacing = 4;
constexpr float kRadiusControl = 4;
constexpr float kRadiusItem = 3; // notes and clips
// Ties in the piano roll (docs/design/TIES_VOICES.md): the joint dot, glide handles, the line and a same-pitch arc
constexpr float kTieDot = 3.5f;
constexpr float kTieHandle = 3;
constexpr float kTieLine = 2;
constexpr float kTieArc = 6;
// Clip control in the launcher (DECISIONS §179): the grid controller's window, and a learned slot's dot
constexpr float kControlWindowLine = 1.5f;
constexpr float kLearnedMark = 2.5f;
// A key held on a live input: its outline on the keyboard and drum lanes, and the faint band along its grid row
constexpr float kInputMarkWidth = 1.5f;
constexpr float kInputRowAlpha = 0.08f;

constexpr float kTextUi = 11;
constexpr float kTextHeader = 12;
constexpr float kTextRuler = 10;

// Editor layout
constexpr float kTransportHeight = 40;
constexpr float kMarkerRow = 14;
constexpr float kLoopStrip = 12;
constexpr float kPlayheadMarkWidth = 12; // a clip tile's stripe per playhead, when playheads play it
constexpr float kPlayheadMarkHeight = 3;
// An audio clip's gain is a line across its timeline body, from this tall: drawn when off 0 dB, faint on hover at 0 dB
// (just under the title). The mouse catches it this far above or below.
constexpr float kLevelLineMinBody = 10;
constexpr float kLevelLineHit = 3;
constexpr float kOwnMarkWidth = 16; // the device-card mark of a clip with its own devices
constexpr float kOwnMarkHeight = 12;
constexpr float kOwnMarkSmallWidth = 12; // its small form, on a slot too narrow for the card beside the name
constexpr float kOwnMarkSmallHeight = 9;
constexpr float kOwnMarkCardRoom = 100; // the slot body from which the card fits beside the name
// A clip's next action on its slot (DECISIONS §184): a small tag with the action's icon and its count ("2/4" while it
// plays) while the name keeps kNextMarkNameRoom; on a narrower slot the icon alone, bare, while the name keeps
// kNextMarkBareNameRoom; then nothing.
constexpr float kNextMarkIcon = 9;
constexpr float kNextMarkBareNameRoom = 18;
constexpr float kNextMarkPad = 3;
constexpr float kNextMarkHeight = 14;
constexpr float kNextMarkNameRoom = 36;
constexpr float kNextMarkStroke = 1.3f;
constexpr float kNextMarkFill = 0.14f;        // the tag's tint over the clip colour
constexpr float kNextMarkFillPlaying = 0.24f; // stronger while the clip counts
constexpr float kNextMarkHeldAlpha = 0.45f;   // its icon and count while next actions are held
// A track's "back to timeline" button in the clips panel (DECISIONS §185): its icon, faint while the track already
// plays the timeline.
constexpr float kBackIcon = 11;
constexpr float kBackIdleAlpha = 0.35f;
constexpr float kPartlyOutline = 1.3f; // the panel's TIMELINE while some tracks play launched clips instead
// The clips panel is a grid (DECISIONS §188): a slot fills its track's row, cells kSlotGap apart. Its launch button
// is a strip down its whole left side (§191), square in a short slot and at most kSlotLaunchWidth wide. From
// kSlotNameRowFrom tall the name gets a row kSlotNameRow high and the notes fill the room under it; shorter slots
// keep everything on one line.
constexpr float kSlotGap = 1;
constexpr float kSlotLaunchWidth = 32;
constexpr float kSlotNameRow = 22;
constexpr float kSlotNameRowFrom = 52; // a usual (32 px) track's slots stay one line
// A clip its playheads play draws one band per playhead instead of its notes, a block wherever the playhead is over a
// note, sampled every kPlayheadPathStep pixels: with lines between the bands from kPlayheadBand tall each, thin bands
// down to kPlayheadThinBand, and below that every playhead's blocks laid over the whole clip.
constexpr float kPlayheadBand = 7;
constexpr float kPlayheadThinBand = 3;
constexpr float kPlayheadPathStep = 2;
constexpr float kSegmentGrip = 6;         // the solid grips at the ends of the selected playhead's segment
constexpr float kLevelLineMinHeight = 40; // shorter rows have no room for the second line
constexpr float kFromLineHeight = 14;     // the line under a track's name saying where its notes come from
/// How tall a track row must be for that line: under the name, or under the level line when it has one.
constexpr float kRowFromMinHeight(bool levelLine) {
    return levelLine ? kLevelLineMinHeight + kFromLineHeight : 30 + kFromLineHeight;
}
constexpr float kSegmentRow = 16; // the piano roll ruler's row of playhead segments, when the track has playheads
constexpr float kBranchCap = 3;   // the coloured cap on a device in a playhead's own chain
constexpr float kTimeRuler = 20;
constexpr float kOverview = 8;
// The in-panel editor's thinner ruler strips: a module is only 380 px tall.
constexpr float kMarkerRowPanel = 11;
constexpr float kLoopStripPanel = 9;
constexpr float kTimeRulerPanel = 14;
constexpr float kOverviewPanel = 4;
constexpr float kSplitter = 6;       // hit area; the drawn line is 1 px
constexpr float kFoldedPaneBar = 22; // what a pane folds to while the other is maximised: its switch (DECISIONS §190)
constexpr float kEdgeHit = 6;        // resize hot zone at item edges
constexpr float kKeyboardWidth = 56;
// A drum track's lane headers stand in for the keys: name, output, mute and solo need the room.
constexpr float kDrumHeaderWidth = 168;
constexpr float kDrumHeaderWidthPanel = 124;
constexpr float kDrumMinRow = 22; // lanes open at least this tall, so the names stay readable
constexpr float kDrumMinRowPanel = 16;
constexpr float kDrumCellInset = 1.5f; // the gap around each step cell, so steps read one by one
constexpr float kDrumMinCell = 5;      // narrower steps draw as beat bands instead of cells
constexpr float kInspectorWidth = 240;
constexpr float kInspectorTabs = 38;    // the Note, Clip and Track tabs across its top
constexpr float kInspectorHeader = 50;  // what the tab shows: its name, and where it is
constexpr float kInspectorSection = 30; // a section's title row
constexpr float kInspectorRow = 25;     // one setting
constexpr float kInspectorControl = 20; // the control in it
constexpr float kInspectorLabel = 92;   // the names' column; the controls take the rest
constexpr float kInspectorText = 12;
constexpr float kInspectorTitle = 14;
constexpr float kBarIcon = 14; // every icon in the full editor's top bar: no bigger than those in the panes
constexpr float kPaneHeader = 26;
constexpr float kReadoutOffset = 16; // readout pill distance from the cursor

// Module panels (panel px; 1 mm ≈ 2.95 px)
constexpr float kPanelLabel = 7.5f;
constexpr float kPanelLabelSpacing = 0.6f; // letter spacing for uppercase labels
constexpr float kPanelTitle = 12;
constexpr float kPanelDisplayRadius = 3;
constexpr float kPanelPlateRadius = 4;
constexpr float kPanelGroupTitlePad = 3;       // room on each side of a group box's title, cut into its top edge
constexpr float kPanelLabelAboveJackMm = 6.4f; // label baseline offset above a jack's center
constexpr float kDisplaySmall = 9;
constexpr float kDisplayLarge = 22;
constexpr float kStatusBar = 3; // colored strip at the top of an output display

// The device strip (docs/DEVICES.md §1.1, DECISIONS §266): blocks, each a title row over one or more pictures, each
// picture with a joined row of cells exactly as wide as it.
constexpr float kDeviceCardHeader = 23;
constexpr float kDeviceTile = 50;     // a picture's height
constexpr float kDeviceTagTop = 2;    // from a picture to its cells
constexpr float kDeviceTag = 23;      // a cell's height
constexpr float kDeviceValueRow = 31; // the cells with the room above and below them
constexpr float kDeviceUnit = 34;     // a cell one unit wide, with the gap after it
constexpr float kDeviceTagGap = 2;    // between two cells
constexpr float kDeviceBodyPad = 6;   // a block's sides
constexpr float kDeviceTileGap = 9;   // between two pictures
constexpr float kDeviceCardRadius = 4;
constexpr float kDeviceTagRadius = 3;
constexpr float kDeviceCellIcon = 14;
constexpr float kDeviceTagText = 11;
constexpr float kDeviceCaptionText = 10.5f;
constexpr float kDeviceTileText = 9.5f; // a picture's name, in its corner
constexpr float kDeviceButton = 19;     // the buttons in a block's title row
constexpr float kDeviceInsert = 18;     // the + between two blocks
constexpr float kDeviceInsertTall = 34;
constexpr float kDeviceEnd = 28;    // the + after the last block
constexpr float kDeviceLink = 10;   // from the Playheads block to its playhead's own devices
constexpr float kDeviceSpine = 20;  // a playhead frame's side, with "<Name> only" written up it
constexpr float kDeviceSlot = 24;   // an empty playhead frame
constexpr float kDeviceList = 128;  // a list of modulators
constexpr float kDeviceMoves = 184; // the column of what a modulator moves
constexpr float kDeviceRow = 25;    // a row in either
constexpr float kDeviceColumnPad = 8;
/// A cell's width, `units` wide: 32, 66, 100, 134.
constexpr float deviceCell(int units) { return float(units) * kDeviceUnit - kDeviceTagGap; }

// Audio clips (docs/design/AUDIO_MIXER.md §6.1)
constexpr float kAudioHandle = 7;          // fade handles and curve dots, as drawn
constexpr float kAudioHandleHit = 12;      // their hit area
constexpr float kAudioHandleMinBody = 16;  // bodies shorter than this hide the handles (the inspector has them)
constexpr float kAudioHandleMinWidth = 40; // and so do narrower clips
constexpr float kAudioHandleTopZone = 10;  // the top of the body belongs to the fade handles, not the edges
constexpr float kWaveformAlpha = 0.85f;    // the waveform over a clip body
constexpr float kHatchSpacing = 6;         // the stripes of a clip whose file is missing
// The box around a picked part of a curve, and the chips above it (docs/design/CURVES.md): Scale, and a live shape's
// strength, speed, Keep and Discard; its fade dots sit on the box's top edge.
constexpr float kCurveBoxPad = 8;    // from the curve to its box, so the points at its edges stay free to grab
constexpr float kCurveBoxHandle = 7; // the squares
constexpr float kCurveBoxHit = 6;
constexpr float kCurveChipHeight = 19;
constexpr float kCurveChipGap = 4;
constexpr float kCurveChipIcon = 13;
constexpr float kScaleChip = 58;
constexpr float kDepthChip = 74;
constexpr float kRateChip = 44;
constexpr float kKeepChip = 56;
constexpr float kDiscardChip = 70;
constexpr float kFadeDot = 5;
constexpr float kFadeDotHit = 9;
constexpr float kLaneBar = 28; // the bar above the piano roll's lower lane, and the notes' least height with it
constexpr float kMinGridUnderBar = 72;
constexpr float kReachLine = 2.5f; // the lines a hovered curve button would change
constexpr float kReachGlow = 8;    // and the soft light around them
constexpr float kLaneStrip = 28;  // the curve toolbox's strip on the track lane being edited
constexpr float kPartEdgeHit = 5; // how near a picked part's edge a press grabs it
// Menus (DECISIONS §222)
constexpr float kMenuText = 13;
constexpr float kMenuSmallText = 12;
constexpr float kMenuRow = 25;
constexpr float kMenuTitleRow = 28;
constexpr float kMenuPadX = 12;
constexpr float kMenuPadY = 5;
constexpr float kMenuIcon = 18;
constexpr float kMenuIconGap = 9;
constexpr float kMenuGap = 28;  // the least room between a name and what stands on its right
constexpr float kMenuMark = 18; // a tick or arrow at the right end
constexpr float kMenuMeter = 40;
constexpr float kMenuWrap = 300; // longer explanations wrap
constexpr float kMenuMinWidth = 170;
constexpr float kMenuRadius = 6;
// Curves on the notes in the piano roll (docs/design/CURVES.md step 4): the fade between notes and
// curves, and the grip on the hovered note's range box (EditorState::kCurveRows holds the heights).
constexpr float kNoteCurveFade = 0.14f;       // seconds from notes to curves
constexpr float kNoteCurveBed = 0.2f;         // how strong a note is under its curve
constexpr float kNoteCurveBedOut = 0.09f;     // and a note the edit doesn't reach
constexpr float kNoteCurveOther = 0.35f;      // the pitch line while another curve is edited
// Points on every curve. At rest they are beads hardly wider than the line, in its colour, so a curve reads as one
// clean line; near the pointer they open into rings to grab. The one under the pointer and the picked ones are filled.
constexpr float kCurveLine = 1.75f; // the edited curve
constexpr float kCurveBead = 2;
constexpr float kCurveBeadCrowded = 1.1f;
constexpr float kCurveRing = 3.25f;
constexpr float kCurvePointHot = 4;
constexpr float kCurvePointPicked = 3.5f;
constexpr float kCurveCrowd = 3;              // px: points closer than this, one after another, are not drawn
constexpr float kCurveCrowdGrab = 8;          // px: and closer than this, a sideways drag picks a part, not a point
constexpr float kCurveBeadRoom = 0.2f;        // a bead's most, of the gap to the nearest point
constexpr float kCurveRingRoom = 0.36f;       // and a ring's
constexpr float kCurveNear = 20;              // px from the pointer within which the rings are open
constexpr float kCurveFar = 70;               // and beyond which there are only beads
constexpr float kCurveBend = 2.5f;            // the hollow handle that bends a segment, shown near the pointer
constexpr float kNoteCurveGrip = 14;          // width of the grip bar
constexpr float kNoteCurveGripHit = 6;        // px around it that grab it
constexpr float kNoteCurveGripRoom = 12;      // between the curve and the grip, so both can be grabbed
constexpr float kNoteCurvePointMinWidth = 10; // a narrower note hides its points (the line still shows)
} // namespace metrics

} // namespace tessera::theme
