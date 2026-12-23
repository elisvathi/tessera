#pragma once

#include "../../model/Song.hpp"
#include "../Theme.hpp"
#include "../widgets/HoverTooltip.hpp"
#include "../widgets/MeterField.hpp"
#include "TimelineView.hpp"
#include <cmath>

#include <functional>
#include <optional>

#include <memory>
#include <string>
#include <vector>

namespace tessera {

/// What a ruler shows and edits. The arranger's ruler works on the song; the piano roll's on its clip.
class TimelineSource {
  public:
    virtual ~TimelineSource() = default;

    virtual TimeSig timeSig() = 0;
    /// The bars this timeline counts: the song's has time signature changes, a clip's has its one signature.
    virtual Meter meter() { return Meter(timeSig()); }
    /// Whether time signature changes are placed on this ruler.
    virtual bool hasMeterChanges() { return false; }
    /// Sets the song's own time signature and its changes, as one undo step.
    virtual void setMeter(TimeSig first, std::vector<MeterChange> changes, const std::string& undoName) {}
    /// The overview minimap spans [0, contentEnd).
    virtual double contentEnd() = 0;

    virtual Tick loopStart() = 0;
    virtual Tick loopEnd() = 0;
    virtual bool loopOn() = 0;
    /// True when something else sets the loop (a drum clip's lane cycle): it shows, but can't be dragged or set.
    virtual bool loopLocked() { return false; }
    /// Records one undo step.
    virtual void setLoop(Tick start, Tick end) = 0;
    virtual void toggleLoop() = 0;

    /// The playhead in this timeline's time, or NaN when there is none to show.
    virtual double playhead() = 0;
    virtual bool canSeek() { return false; }
    /// While playing, a seek waits for its beat (DECISIONS §150).
    virtual void seek(double tick, bool play) {}
    /// Tells the user why a click can't move the playhead here.
    virtual void explainNoSeek() {}
    /// Where a seek waiting for its beat will land, in this timeline's time; NaN when none waits.
    virtual double pendingSeek() { return NAN; }

    virtual bool hasMarkers() { return false; }
    virtual std::vector<Marker> markers() { return {}; }
    /// Replaces all markers as one undo step.
    virtual void setMarkers(std::vector<Marker> markers, const std::string& undoName) {}
    virtual MarkerId newMarkerId() { return MarkerId(); }

    /// Where the timeline clip this view was opened from stops, in this timeline's time with the loop's repeats
    /// counted (the piano roll opened from the arranger); NaN when there is none.
    virtual double instanceEnd() { return NAN; }
    /// Where that timeline clip starts playing, in the same time.
    virtual double instanceStart() { return NAN; }
    /// Shows `end` while the marker is dragged; NaN stops showing it.
    virtual void previewInstanceEnd(double end) {}
    /// Makes the timeline clip end at `end`, as one undo step.
    virtual void setInstanceEnd(double end) {}

    /// A playhead's segment (docs/design/PLAYHEADS.md §12): the part of the clip it plays, where in it it starts, and
    /// its colour. The selected playhead's shows as a bar with handles and its name; the others as thin lines.
    struct PlayheadSegment {
        uint64_t id;       // PlayheadId value
        double start, end; // on the piano roll, which is a canvas: anywhere from its start, past the clip's end too
        int color;
        bool selected;
        std::string name;
    };
    virtual std::vector<PlayheadSegment> playheadSegments() { return {}; }
    /// Moves a playhead's segment to [start, end) (already snapped), as one undo step.
    virtual void setPlayheadSegment(uint64_t id, double start, double end) {}
    /// A right-click on a playhead's segment: curves and lanes that move it in time, back to the clip's loop.
    virtual void openPlayheadSegmentMenu(uint64_t id) {}
};

/// The strip above a timeline: markers row, loop strip, time labels and the overview minimap (EDITOR_UX §3).
class Ruler : public InteractiveView {
  public:
    Ruler(EditorContext& ctx, TimeViewport& viewport, TimelineSource& source)
        : InteractiveView(ctx), viewport(viewport), source(source) {}

    /// Height for the given source: the markers row only appears when the source has markers.
    static float heightFor(TimelineSource& source, Surface surface);

    /// The rows' heights, thinner in the in-panel editor. A row the source has nothing for is 0.
    struct Strips {
        float segments, markers, loop, time, overview;
        float total() const { return segments + markers + loop + time + overview; }
    };
    static Strips stripsFor(TimelineSource& source, Surface surface);
    /// The height it takes with `most` to spend. In a pane too short for every row, the overview goes first, then the
    /// playhead segments, the loop and the markers; the bar numbers always stay.
    float fitHeight(float most);

    /// Grid step for snapping at the current zoom.
    Tick snapStep();
    /// `tick` on the nearest line the zoom shows, bar lines following the time signature changes; as is when `free`.
    double snapped(double tick, bool free);

  protected:
    void drawView(const DrawArgs& args) override;
    std::unique_ptr<DragGesture> startGesture(rack::math::Vec pos, int button, Modifiers mods) override;
    void click(rack::math::Vec pos, int button, Modifiers mods) override;
    void doubleClick(rack::math::Vec pos, Modifiers mods) override;
    CursorShape hoverCursor(rack::math::Vec pos, Modifiers mods) override;
    void wheel(rack::math::Vec pos, rack::math::Vec delta, Modifiers mods) override;
    /// Dragging the loop past either edge scrolls the view, so a loop can grow beyond what is on screen.
    void autoScroll(double dx, double dy) override;
    void step() override;
    void onLeave(const LeaveEvent& e) override;

  public:
    /// The playhead segment being dragged, if any, so the notes below can follow it.
    const std::optional<TimelineSource::PlayheadSegment>& draggedSegment() const { return segmentPreview; }

  private:
    enum class Zone { Segments, Markers, Loop, Time, Overview };
    Zone zoneAt(float y);
    /// The rows shown now, as `fitHeight` left them.
    Strips strips();
    float roomForRows = INFINITY;
    /// The playhead segments' row sits on top, when there are segments to show.
    float segmentsBottom() { return strips().segments; }
    float markersBottom() { return segmentsBottom() + strips().markers; }
    /// With playheads, they decide what plays and the clip's loop doesn't: its bar isn't drawn or dragged.
    bool loopByPlayheads() { return !source.playheadSegments().empty(); }
    /// The stretch between the markers around `at`: from the last marker at or before it (or the start) to the next
    /// one after it (or the end of the content).
    void sectionAround(Tick at, Tick& start, Tick& end);
    /// A right-click on the ruler away from a marker: play from here, add a marker, the loop and this section.
    void openRulerMenu(rack::math::Vec pos);
    float loopBottom() { return markersBottom() + strips().loop; }
    float timeBottom() { return loopBottom() + strips().time; }

    /// The marker whose flag is under x, or -1.
    int markerAt(const std::vector<Marker>& markers, float x);
    /// The length the overview strip maps onto its width: the song's content, or the visible range when the view
    /// shows more than that, so the overview is never more zoomed in than the view it sums up.
    double overviewEnd();
    /// The overview window: the visible range drawn on the whole-content strip.
    rack::math::Rect overviewWindow();
    double overviewTickAt(float x);

    void drawMarkers(NVGcontext* vg);
    /// Opens a field to type a new name for the marker `id`; Enter renames it as one undo step.
    void startMarkerRename(MarkerId id);
    /// The right-click menu of the marker `id`: Rename, Colour and Delete.
    void openMarkerMenu(MarkerId id);
    /// Changes the marker `id` with `change` as one undo step named `undoName`; does nothing if it is gone.
    void changeMarker(MarkerId id, const std::string& undoName,
                      const std::function<void(std::vector<Marker>&, size_t)>& change);
    void drawLoop(NVGcontext* vg);
    void drawPlayheadSegments(NVGcontext* vg);
    /// What a press at x on the loop strip grabs of the selected playhead's segment.
    enum class SegmentGrab { None, Start, End, Move };
    SegmentGrab segmentGrabAt(float x, TimelineSource::PlayheadSegment* segment);
    /// The handle at the end of the timeline clip this view was opened from (its right edge is the end).
    rack::math::Rect instanceTag();
    void drawTimeLabels(NVGcontext* vg);
    void drawOverview(NVGcontext* vg);

    /// A time signature chip on the song's ruler, where its bars start: one per change, and the song's own at the
    /// start while there are changes. Kept from the last draw, for clicks.
    struct MeterChip {
        int change; // index in the song's changes; -1 for the song's own
        Tick at;
        TimeSig sig;
        rack::math::Rect rect;
        float split; // x of the slash: the beats are left of it, the unit right
        MeterPart partAt(float x) const { return x < split ? MeterPart::Beats : MeterPart::Unit; }
    };
    std::vector<MeterChip> meterChips;
    /// The chip under `pos`, or null.
    const MeterChip* meterChipAt(rack::math::Vec pos) const;
    /// A chip's right-click menu: where it starts, and Remove for a change.
    void openMeterMenu(int change);
    /// Opens a field to type the signature from the bar line at or before `at` (0: the song's own); Enter sets it.
    void startMeterTyping(Tick at);
    /// Sets the signature from bar line `at` (0: the song's own), as one undo step.
    void setMeterAt(Tick at, TimeSig sig);
    /// The song's meter with the signature from bar line `at` set to `sig`.
    Meter withMeterAt(const Meter& meter, Tick at, TimeSig sig) const;

    TimeViewport& viewport;
    TimelineSource& source;

    // Live previews while a gesture runs; the source is only changed on release.
    std::optional<std::pair<Tick, Tick>> loopPreview;
    std::optional<TimelineSource::PlayheadSegment> segmentPreview; // a playhead segment being dragged
    std::optional<std::vector<Marker>> markersPreview;
    std::optional<Meter> meterPreview; // the time signatures while a chip is dragged
    // The chip number under the pointer, lit while hovered: the chip's `at` and which number.
    std::optional<std::pair<Tick, MeterPart>> meterHover;
    // Explains a locked loop while the pointer rests on it.
    HoverTooltip tip{""};
    enum class Tip { None, LockedLoop, Segment, Meter } tipOn = Tip::None; // which tooltip shows

    friend class LoopGesture;
    friend class PlayheadSegmentGesture;
    friend class InstanceEndGesture;
    friend class MarkerGesture;
    friend class MeterGesture;
    friend class OverviewGesture;
    friend class RulerTimeGesture;
};

} // namespace tessera
