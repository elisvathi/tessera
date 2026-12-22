#pragma once

#include "LiveShapes.hpp"

#include <array>
#include <jansson.h>
#include <optional>

namespace tessera {

/// How the user last set each of the toolbox's shapes, so the next one starts that way. Only what was set by hand is
/// held: the rest keeps the starting values, which depend on the length of the part. The notes' pitch, their other
/// curves, and lanes each have their own: a slow sweep on a lane must not slow down the next vibrato. Kept with the
/// plugin's settings, for every patch.
class ShapeMemory {
  public:
    /// What a drag of a live shape's handle sets.
    enum class Setting { Depth, Rate, Fades, Direction };

    /// Takes over one setting of a live shape the user has just changed.
    void remember(const LiveCurveShape& live, Setting setting);
    /// Gives a newly placed shape the remembered settings, fitted to its part.
    void apply(LiveCurveShape& live) const;
    /// Gives a live shape changed to another kind that kind's speed and direction; its depth and fades stay as they
    /// are.
    void applyOwn(LiveCurveShape& live) const;

    json_t* toJson() const;
    /// Reads what toJson wrote; anything missing or out of range counts as not set.
    static ShapeMemory fromJson(const json_t* j);

  private:
    struct Settings {
        std::optional<float> depth; // share of the range
        std::optional<double> rate; // per beat; for Steps, how many across the part
        bool falling = false;
        bool tenths = false;        // the speed was set to a part of a cycle, so it isn't rounded to whole ones
        std::optional<std::pair<double, double>> fades; // in and out, as shares of the part
    };
    static constexpr int kPlaces = 3; // Pitch, the other note curves, lanes and the Curve modulator
    static constexpr int kKinds = curveEdits::kShapeKinds;

    /// The settings that go with a live shape's kind and where it sits.
    size_t indexOf(const LiveCurveShape& live) const;

    std::array<Settings, size_t(kPlaces* kKinds)> all;
};

/// The one memory all Tesseras share. UI thread only.
ShapeMemory& shapeMemory();

} // namespace tessera
