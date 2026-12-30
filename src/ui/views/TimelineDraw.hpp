#pragma once

#include "../interaction/Axes.hpp"
#include "../interaction/Snap.hpp"

#include <rack.hpp>

#include <string>

/// Drawing shared by every view that shows time: grid lines, playhead, position labels.
namespace tessera::timeline {

/// Vertical grid lines over `height`, in three strengths (bar, beat, subdivision). With a `snap` step the lines
/// show that step, so they match where edits land; when its lines would be too dense the zoom picks them.
/// With `swing`, the lines between beats are drawn where swing moves notes on them (`swingStep` the swung grid).
void drawGrid(NVGcontext* vg, const TimeAxis& axis, TimeSig ts, float height, double snap = 0, float swing = 0,
              Tick swingStep = kPpq / 4);

/// The song timeline's grid: as above, each stretch of one time signature with its own bars and snap step.
void drawGrid(NVGcontext* vg, const TimeAxis& axis, const TimeGrid& grid, float height);

/// The playhead line, plus a small triangle cap when `cap` is set (rulers).
void drawPlayhead(NVGcontext* vg, float x, float height, bool cap = false);
/// The same in another colour, such as the queue colour for a jump waiting for its beat.
void drawPlayhead(NVGcontext* vg, float x, float height, bool cap, NVGcolor color);

/// "3.2" style position labels: bar.beat, with .16th added when the label step is finer than a beat.
std::string positionLabel(Tick tick, Tick labelStep, const Meter& meter);

/// "3.2.1" bar.beat.16th, 1-based, for readouts.
std::string positionText(double tick, const Meter& meter);

/// A short arrow at the left or right edge that shows where an off-screen playhead is.
void drawOffscreenArrow(NVGcontext* vg, bool right, float width, float y);

} // namespace tessera::timeline
