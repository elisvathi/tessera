#pragma once

#include <optional>
#include <rack.hpp>
#include <vector>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

/// Small NanoVG helpers shared by all views.
namespace tessera::draw {

struct TextStyle {
    std::shared_ptr<rack::window::Font> font;
    float size;
    NVGcolor color;
    int align = NVG_ALIGN_LEFT | NVG_ALIGN_BASELINE;
    float letterSpacing = 0;
};

/// Draws text if the font is loaded. Returns false when it isn't (e.g. before the window exists).
bool text(NVGcontext* vg, const TextStyle& style, float x, float y, const std::string& s);

/// Draws text wrapped to `width`, starting at the top-left (x, y).
bool textBox(NVGcontext* vg, const TextStyle& style, float x, float y, float width, const std::string& s);

/// Width of `s` in the given style (0 when the font isn't loaded).
float textWidth(NVGcontext* vg, const TextStyle& style, const std::string& s);

/// Shortens `s` with a trailing ellipsis until it fits `maxWidth` in the given style.
std::string ellipsize(NVGcontext* vg, const TextStyle& style, const std::string& s, float maxWidth);

/// A filled box; one with no width or height draws nothing.
void roundedRect(NVGcontext* vg, rack::math::Rect r, float radius, NVGcolor fill);
/// Wipes the invisible marks that shapes with no width leave behind, in Rack or any plugin: the next fill over them
/// would paint them as dots. The editor calls it before it draws (docs/DECISIONS.md §241).
void clearFillMarks(NVGcontext* vg, rack::math::Vec size);
/// Draws a line icon drawn on a 20 x 20 grid, scaled into `r`. `paths` is SVG path data (M L H V C Q T Z, and h v
/// relative), several paths split by '|', plus "O x y r" for a filled dot. The curve toolbox's icons use it.
void linePaths(NVGcontext* vg, const char* paths, rack::math::Rect r, NVGcolor color);
/// The points of a curve, the same in every editor: beads on the line that open into rings near the pointer. Add them
/// all, then draw; the beads of one colour cost one fill.
class CurvePoints {
  public:
    enum class Look { Plain, Picked, Hot };

    /// `mouse`: where the pointer is, or nothing when it is elsewhere. `inside` fills the rings.
    CurvePoints(NVGcontext* vg, std::optional<rack::math::Vec> mouse, NVGcolor inside);
    /// A point whose nearest neighbour is `room` px away along the line. `square`: it holds its value.
    void add(rack::math::Vec at, float room, NVGcolor color, Look look = Look::Plain, bool square = false);
    void draw();

  private:
    struct Point {
        rack::math::Vec at;
        float room, nearby; // nearby: 0 far from the pointer, 1 beside it
        NVGcolor color;
        Look look;
        bool square;
    };

    /// The px between points around point `i` when it stands in a crowd, as on a fast wobble; a huge number otherwise.
    /// Two points on one place (a step) and points of different notes are no crowd.
    float crowding(size_t i) const;
    /// Adds the point's outline, `radius` px wide, to the current path.
    void outline(const Point& p, float radius);

    NVGcontext* vg;
    std::optional<rack::math::Vec> mouse;
    NVGcolor inside;
    std::vector<Point> points;
};
/// The px from the point at `x` to the nearer of its neighbours at `before` and `after`.
inline float roomFor(float x, float before, float after) { return std::min(x - before, after - x); }
/// The point under the pointer: larger, with a dark edge. `square`: it holds its value.
void hotCurvePoint(NVGcontext* vg, rack::math::Vec at, NVGcolor color, NVGcolor edge, bool square);
/// The hollow handle that bends a curve's segment.
void bendHandle(NVGcontext* vg, rack::math::Vec at, NVGcolor color, NVGcolor inside);
/// A small knob of `size` px: an open ring, filled up to `value` (0..1).
void valueRing(NVGcontext* vg, rack::math::Vec at, float size, float value, NVGcolor ring, NVGcolor fill);
void roundedRectStroke(NVGcontext* vg, rack::math::Rect r, float radius, NVGcolor stroke, float width);

/// Samples a span from x0 to x1 for drawing a curve: calls plot(x, first) at its start, every `step` px, and its
/// end, but only over the part between `left` and `right` (a step of margin each side). Used for every curve drawn
/// across a note, which can be far wider than the screen when zoomed in. The loop counts its steps instead of
/// stepping until x reaches the end: Rack builds with unsafe float math, where that test can stay false forever
/// (a loop like that once filled the memory with line points and froze the computer).
template <typename Plot>
void sampleSpan(float x0, float x1, float left, float right, float step, Plot&& plot) {
    float from = std::max(x0, left - step), to = std::min(x1, right + step);
    if (!(to >= from) || !(step > 0)) // also false for NaN
        return;
    int steps = int(std::ceil((to - from) / step));
    plot(from, true);
    for (int i = 1; i <= steps; i++)
        plot(i == steps ? to : from + step * float(i), false);
}

/// The parts of a dice control (docs/DECISIONS.md §163): the dice button, then a two-part switch.
enum class DicePart { Roll, Fixed, New };
/// Draws one part of a dice control for a switch holding `variation` (negative: New): the dice, or a half of the
/// switch, lit when in use, the number half in `tint`.
/// `fixedLabel`, when set, replaces the number ("Yours" for a line edited by hand).
void dice(NVGcontext* vg, rack::math::Rect r, DicePart part, int32_t variation, bool hot, NVGcolor tint,
          const char* fixedLabel = nullptr);

} // namespace tessera::draw
