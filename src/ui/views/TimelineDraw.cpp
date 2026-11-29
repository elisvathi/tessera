#include "TimelineDraw.hpp"

#include "../interaction/Snap.hpp"

#include "../../model/Swing.hpp"

#include "../Theme.hpp"

#include <cmath>

namespace tessera::timeline {

void drawGrid(NVGcontext* vg, const TimeAxis& axis, TimeSig ts, float height, double snap, float swing, Tick swingStep) {
    constexpr double kMinSnapLinePx = 4;
    const theme::Palette& c = theme::colors();
    double line = double(gridSpacing(axis.pxPerTick(), ts).line);
    if (snap > 0 && snap * axis.pxPerTick() >= kMinSnapLinePx)
        line = snap;
    // Each line is placed by its number, so a tuplet grid's fractional step never drifts off the beats.
    int64_t first = int64_t(std::floor(axis.left() / line));

    // One path per strength keeps the draw calls to three, whatever the zoom.
    const NVGcolor colors[3] = {c.line0, c.line1, c.line2};
    for (int strength = 0; strength < 3; strength++) {
        nvgBeginPath(vg);
        for (int64_t k = first;; k++) {
            Tick t = gridLine(k, line);
            if (double(t) > axis.right())
                break;
            if (int(lineStrength(t, ts)) != strength)
                continue;
            double at = strength == 0 ? swung(double(t), swing, swingStep) : double(t);
            float x = std::round(float(axis.tickToX(at))) + 0.5f;
            nvgMoveTo(vg, x, 0);
            nvgLineTo(vg, x, height);
        }
        nvgStrokeColor(vg, colors[strength]);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
}

void drawGrid(NVGcontext* vg, const TimeAxis& axis, const TimeGrid& grid, float height) {
    constexpr double kMinSnapLinePx = 4;
    const Meter& meter = grid.meter();
    const theme::Palette& c = theme::colors();
    const NVGcolor colors[3] = {c.line0, c.line1, c.line2};
    double left = axis.left(), right = axis.right();
    for (int strength = 0; strength < 3; strength++) {
        nvgBeginPath(vg);
        for (const Meter::Section& s : meter.all()) {
            double origin = double(std::max<Tick>(s.start, 0));
            double end = s.end == Meter::kNever ? INFINITY : double(s.end);
            if (end < left || origin > right)
                continue;
            double line = double(gridSpacing(axis.pxPerTick(), s.sig).line);
            double snap = grid.stepAt(origin);
            if (snap > 0 && snap * axis.pxPerTick() >= kMinSnapLinePx)
                line = snap;
            int64_t first = std::max<int64_t>(0, int64_t(std::floor((left - origin) / line)));
            for (int64_t k = first;; k++) {
                double t = origin + double(gridLine(k, line));
                if (t > right || t >= end)
                    break;
                Tick at = Tick(t);
                int is = meter.isBarLine(at) ? 2 : meter.isBeatLine(at) ? 1 : 0;
                if (is != strength)
                    continue;
                float x = std::round(float(axis.tickToX(t))) + 0.5f;
                nvgMoveTo(vg, x, 0);
                nvgLineTo(vg, x, height);
            }
        }
        nvgStrokeColor(vg, colors[strength]);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
}

void drawPlayhead(NVGcontext* vg, float x, float height, bool cap) {
    drawPlayhead(vg, x, height, cap, theme::colors().accent);
}

void drawPlayhead(NVGcontext* vg, float x, float height, bool cap, NVGcolor color) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, x, 0);
    nvgLineTo(vg, x, height);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.5f);
    nvgStroke(vg);
    if (cap) {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x - 5, 0);
        nvgLineTo(vg, x + 5, 0);
        nvgLineTo(vg, x, 6);
        nvgClosePath(vg);
        nvgFillColor(vg, color);
        nvgFill(vg);
    }
}

std::string positionLabel(Tick tick, Tick labelStep, const Meter& meter) {
    BarBeatTick bbt = meter.barBeatTick(tick);
    TimeSig ts = meter.at(tick);
    std::string s = std::to_string(bbt.bar);
    if (labelStep < ticksPerBar(ts))
        s += "." + std::to_string(bbt.beat);
    if (labelStep < ticksPerBeat(ts))
        s += "." + std::to_string(bbt.tick / (kPpq / 4) + 1);
    return s;
}

std::string positionText(double tick, const Meter& meter) {
    BarBeatTick bbt = meter.barBeatTick(Tick(std::floor(tick)));
    return std::to_string(bbt.bar) + "." + std::to_string(bbt.beat) + "." + std::to_string(bbt.tick / (kPpq / 4) + 1);
}

void drawOffscreenArrow(NVGcontext* vg, bool right, float width, float y) {
    const theme::Palette& c = theme::colors();
    float x = right ? width - 4 : 4;
    float d = right ? -1.f : 1.f;
    nvgBeginPath(vg);
    nvgMoveTo(vg, x, y);
    nvgLineTo(vg, x + d * 9, y - 6);
    nvgLineTo(vg, x + d * 9, y + 6);
    nvgClosePath(vg);
    nvgFillColor(vg, c.accent);
    nvgFill(vg);
}

} // namespace tessera::timeline
