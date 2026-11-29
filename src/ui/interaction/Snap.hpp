#pragma once

#include "../../model/Meter.hpp"
#include "../../model/Types.hpp"

#include <string>
#include <vector>

/// Snapping for every editor (EDITOR_UX §4.4). No Rack dependency, so it is unit tested.
namespace tessera {

enum class GridDivision : int { Bar, Half, Quarter, Eighth, Sixteenth, ThirtySecond, SixtyFourth };
/// Triplet is a tuplet of 3 kept apart: it has its own shortcut and saved songs name it.
enum class GridFeel : int { Straight, Triplet, Dotted, Tuplet };

constexpr int kMinTuplet = 3, kMaxTuplet = 32;

struct SnapSetting {
    bool enabled = true;
    bool adaptive = true; // the grid follows the zoom; `division` is used when this is off
    GridDivision division = GridDivision::Sixteenth;
    GridFeel feel = GridFeel::Straight;
    int tuplet = 5;      // with GridFeel::Tuplet: this many steps in the time of tupletSpace(tuplet) straight ones
    bool events = false; // also snap to other notes' starts and ends (magnetic)

    bool operator==(const SnapSetting& o) const {
        return enabled == o.enabled && adaptive == o.adaptive && division == o.division && feel == o.feel &&
               tuplet == o.tuplet && events == o.events;
    }
};

/// The straight steps a tuplet of `n` fills, as written music counts it: the largest power of two below n (3 in the
/// time of 2, 5 and 7 in the time of 4, 9 and 11 in the time of 8).
int tupletSpace(int n);
/// Whether `n` makes a tuplet grid: 3 to 32 and not a power of two (4 in the time of 2 is just a finer straight grid).
bool validTuplet(int n);

/// Ticks of one grid step for a fixed division and feel. Not rounded: a 1/16 grid of 7 is 137.14 ticks.
double divisionTicks(GridDivision division, GridFeel feel, TimeSig ts, int tuplet = 3);

/// The snap step at the current zoom, or 0 when snapping is off. Tuplets of 7 and 11 don't divide a beat into whole
/// ticks, so the step is a fraction and each grid line is rounded on its own (gridLine): the error never grows past
/// half a tick, and the lines meet the beats exactly.
double snapStep(const SnapSetting& snap, double pxPerTick, TimeSig ts);

/// Grid line `k` of a grid with steps of `step` ticks, counted from the song's start.
Tick gridLine(int64_t k, double step);

/// The nearest grid line (unchanged but rounded when step is 0).
Tick snapPosition(double tick, double step);

/// The last grid line at or before `tick` (where a click places a new note), or `tick` rounded down when step is 0.
Tick gridLineBefore(double tick, double step);

/// The first grid line after `tick` (tick + 1 when step is 0). A new note one step long ends here, so notes drawn
/// one after another on a tuplet grid meet exactly.
Tick nextGridLine(Tick tick, double step);

/// The move offset for a note that started at `start` and was dragged by `delta`. The start lands on the grid,
/// also for a note that started off it, but never moves against the drag: an off-grid note stays put until
/// the pointer is past the middle of the way to the next grid line.
Tick snapMoveDelta(Tick start, double delta, double step);

/// Magnetic snap: the nearest of `targets` within `tolerance` ticks, else the grid.
Tick snapToEvents(double tick, const std::vector<Tick>& targets, double tolerance, double step);

/// The grid of a timeline whose time signature can change (the song's): each stretch of one signature has the snap
/// step of that signature, counted from where the stretch starts, and every change is a line. With one signature it is
/// the plain grid above.
class TimeGrid {
  public:
    TimeGrid() = default;
    TimeGrid(const SnapSetting& snap, double pxPerTick, Meter meter);
    /// The step at `tick`, or 0 with snapping off.
    double stepAt(double tick) const;
    /// The step at the song's start: for code that wants one number (nudges, paint steps).
    double step() const { return stepAt(0); }
    bool on() const { return setting.enabled; }
    Tick snap(double tick) const;
    Tick lineBefore(double tick) const;
    Tick nextLine(Tick tick) const;
    /// As snapMoveDelta.
    Tick moveDelta(Tick start, double delta) const;
    const Meter& meter() const { return bars; }

  private:
    /// Where the stretch around `tick` counts its lines from, and where it ends.
    void stretch(double tick, double& origin, double& end, double& step) const;
    SnapSetting setting;
    double pxPerTick = 1;
    Meter bars;
};

// Ctrl/Cmd+1..4: narrower and wider grid, triplet on/off, snap on/off.
SnapSetting narrower(SnapSetting s);
SnapSetting wider(SnapSetting s);
SnapSetting toggledTriplet(SnapSetting s);
SnapSetting toggledSnap(SnapSetting s);

/// "1/16", "1/8T", "1/16 7:4", "Adaptive", "Adaptive 5:4", "Off".
std::string snapLabel(const SnapSetting& s);
/// A fixed grid's name: "1/16", "1/8T", "1/4.", "1/16 7:4".
std::string divisionLabel(GridDivision division, GridFeel feel, int tuplet = 3);
/// A tuplet's ratio: "5:4", "7:4", "9:8".
std::string tupletLabel(int n);

} // namespace tessera
