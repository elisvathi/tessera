#pragma once

#include "../Theme.hpp"
#include "../interaction/TrackRows.hpp"
#include "../widgets/EditTools.hpp"
#include "../widgets/PaintedButton.hpp"
#include "EditorPane.hpp"
#include "Ruler.hpp"
#include "Sources.hpp"
#include "TimelineView.hpp"
#include "TrackHeaders.hpp"

namespace tessera {

class CachedLayer;
class ArrangerLanes;
class ToolButton;
class LaneStrip;
class LauncherPanel;

/// The top pane, the song (EDITOR_UX §6): track headers, the clips (LauncherPanel) and the timeline (ruler and one
/// lane per row with the clips placed on it), side by side. Rows are tracks and group headers (TrackRows); folded
/// groups hide their tracks. The section that plays (the PLAYS switch) is framed; the other one steps back.
class ArrangerView : public EditorPane {
  public:
    explicit ArrangerView(EditorContext& ctx);

    bool handleAction(Action action) override;
    void layout() override;
    void step() override;
    void draw(const DrawArgs& args) override;
    rack::math::Rect keyFrame() const override;

    TimeViewport viewport;
    TrackAxis tracks; // one entry per row
    ArrangerSource source;
    std::vector<TrackRow> rows; // rebuilt every frame from the song and the folded groups
    MixRowsSpec mix;            // the tracks' parts and open mix folds the rows were built with
    static constexpr double kMixRowHeight = 24;

    static constexpr double kGroupRowHeight = 26;
    static constexpr double kAddLaneRowHeight = 24;
    static constexpr double kMinStackRow = 28; // a track with stacked clips grows so each sub-row keeps this

    /// Stores the track rows' heights (after a vertical zoom) in the view state.
    void writeHeights();
    /// Alt+wheel: scales the track and lane heights, keeping the spot under `y` (lanes' y) under the mouse.
    void zoomTracksAt(double y, double factor);
    /// The heights rows were given this frame, to tell a user's resize from the growth stacked clips cause.
    std::vector<double> syncedHeights;

    ArrangerLanes* lanesView() { return lanes; }
    /// The launcher panel, or nullptr while it is hidden.
    LauncherPanel* panelView();

    /// The tick under the mouse, or NaN when the mouse isn't over the lanes.
    double tickUnderMouse();

    /// The track lane being edited (a press in it or on its name), or none.
    AutomationId editedLane() const;

    /// Room the in-panel editor keeps at the corner's left for its transport buttons.
    float cornerInset = 0;
    /// Whether the timeline is folded to its tab (the clips widened past the room): the in-panel editor then stacks
    /// its full-editor button under the pane's maximise, on the tab.
    bool timelineFolded() const;
    /// Whether the clips are widened and show more scenes than beside the timeline (F2).
    bool clipsWidened() const { return widened; }
    /// The pane's maximise button, in this view's coordinates.
    rack::math::Rect maximizeRect() const;
    /// Every track and lane row at its default height, or the heights before the last reset (Alt+F).
    void resetTrackHeights();
    /// Closes the rows under every track, or opens the ones closed last (Alt+C).
    void collapseTracks();
    /// The corner's top row of tools, in this view's coordinates: the in-panel editor lines its transport up with it.
    rack::math::Rect cornerTopRow() const;

  private:
    void syncFromState();
    void saveToState();
    void applyZoomLimits();
    /// Scrolls the selected track's row into view when the selection changes.
    void revealSelectedTrack();
    /// The corner above the track headers: the tool switch, then the clips' launch quantize and stop all when
    /// there is room (otherwise the tool caret's menu holds them).
    void layoutCorner(float rulerHeight);
    /// The tool caret's menu after the tools: Range, the timeline's settings, and the clips' when the corner has
    /// no room for them.
    void appendSongMenu(rack::ui::Menu* menu);
    /// Runs `change` on the rows' heights or folds, then scrolls so the track at the top of the view is still there.
    void changeRows(const std::function<void()>& change);
    /// Gives the lane being edited its strip, or takes it back. No row changes its height or its place for it.
    void openLaneStrip();
    /// Places the strip against its lane, over the rows, once the rows are laid out.
    void layoutLaneStrip();
    /// The row of a track lane, or -1.
    int laneRow(AutomationId lane) const;
    void drawPlayingSection(NVGcontext* vg);
    /// The tab that stands for the folded clips in a narrow song pane, and the RIPPLE tag.
    void drawCornerLabels(NVGcontext* vg);

    TrackHeaders* headers;
    ToolSwitch toolSwitch;
    LaneStrip* laneStrip;       // the curve toolbox, on top of the lane being edited
    ToolButton* quantizeButton; // "Launch 1 bar": launch quantize, and recording the clips into the timeline
    ToolButton* stopAllButton;
    // The corner's second row: the song pane's own grid, and the song's key.
    ToolButton* snapButton;
    ToolButton* keyButton;
    PaintedButton* edgeTab;     // on the clips' right edge: › widens them across the song pane, ‹ narrows (F2)
    PaintedButton* timelineTab; // the whole timeline strip while the clips are widened past it: brings it back
    /// Paints the folded timeline tab: an arrow back and the word TIMELINE.
    void drawTimelineTab(NVGcontext* vg, rack::math::Vec size, bool hot);
    ToolButton* foldTab; // a narrow pane folds the clips while the timeline plays; this opens and closes them
    ToolButton* maximizeButton; // only in the in-panel editor
    class CornerGround;
    CornerGround* cornerGround;
    float rippleTagX = -1; // where the RIPPLE tag goes, or -1 when there is no room
    Ruler* ruler;
    ArrangerLanes* lanes;
    LauncherPanel* panel;
    bool restored = false;
    double lastStep = 0;
    TrackId revealedTrack;
    ScrollGlide rowGlide; // brings a track selected by key into view
    bool widened = false;
    static constexpr float kStrip = 24; // the curve toolbox's height
    AutomationId stripLane;             // the lane the strip belongs to now
};

} // namespace tessera
