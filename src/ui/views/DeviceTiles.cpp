#include "DeviceTiles.hpp"

#include "../../model/DeviceTypes.hpp"
#include "../../model/Devices.hpp"
#include "../../model/Modulators.hpp"
#include "../../model/Playheads.hpp"
#include "../../model/Scale.hpp"
#include "../Theme.hpp"
#include "../widgets/DeviceIcons.hpp"
#include "../widgets/Draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <optional>
#include <vector>

namespace tessera::tiles {

using rack::math::Rect;
using rack::math::Vec;

namespace {

namespace ph = playheads::knob;
namespace dk = chain::knob;

// The pictures are drawn in a band this tall, standing on a line at kFloor; the picture's name takes the room above.
constexpr float kArtHeight = 50;
constexpr float kFloor = 44.5f;
constexpr float kSide = 6; // the room at each side
constexpr float kRnd[] = {0.13f, 0.71f, 0.42f, 0.88f, 0.27f, 0.63f, 0.05f, 0.94f, 0.51f, 0.36f,
                          0.79f, 0.18f, 0.67f, 0.31f, 0.84f, 0.46f, 0.22f, 0.58f, 0.09f, 0.75f};
/// A fixed "random" number for shape `i`, so a picture stays still.
float rnd(int i) { return kRnd[size_t(((i * 7) % 20 + 20) % 20)]; }

/// The pen a picture draws with: its block's colour and the strip's greys.
struct Pen {
    NVGcontext* vg;
    NVGcolor tint;
    const theme::DeviceColors& c;

    /// A solid note in the block's colour, or in `color`.
    void box(float x, float y, float w, float h, float opacity = 1, std::optional<NVGcolor> color = {}) const {
        w = std::max(2.f, w);
        h = std::max(1.5f, h);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x, y, w, h, std::min(1.5f, std::min(w, h) / 2));
        nvgFillColor(vg, nvgTransRGBAf(color ? *color : tint, std::clamp(opacity, 0.f, 1.f)));
        nvgFill(vg);
    }
    /// A note as it comes in: a grey outline.
    void ghost(float x, float y, float w, float h) const {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x + 0.5f, y + 0.5f, std::max(2.f, w - 1), std::max(2.f, h - 1), 1.5f);
        nvgStrokeColor(vg, c.idle);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
    }
    /// A straight line.
    void line(float x0, float y0, float x1, float y1, NVGcolor color, float width) const {
        nvgBeginPath(vg);
        nvgMoveTo(vg, x0, y0);
        nvgLineTo(vg, x1, y1);
        nvgStrokeColor(vg, color);
        nvgStrokeWidth(vg, width);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    }
    /// The line a picture stands on.
    void floor(float w) const { line(kSide, kFloor, w - kSide, kFloor, c.base, 1); }
    /// A line through points, solid.
    void path(const std::vector<Vec>& pts, NVGcolor color, float width = 1.8f) const {
        if (pts.empty())
            return;
        nvgBeginPath(vg);
        nvgMoveTo(vg, pts[0].x, pts[0].y);
        for (size_t i = 1; i < pts.size(); i++)
            nvgLineTo(vg, pts[i].x, pts[i].y);
        nvgStrokeColor(vg, color);
        nvgStrokeWidth(vg, width);
        nvgLineJoin(vg, NVG_ROUND);
        nvgLineCap(vg, NVG_ROUND);
        nvgStroke(vg);
    }
    /// Small dots every `gap` along a path.
    void dots(const std::vector<Vec>& pts, NVGcolor color, float gap = 4) const {
        nvgBeginPath(vg);
        float carry = 0;
        for (size_t i = 1; i < pts.size(); i++) {
            Vec a = pts[i - 1], b = pts[i];
            float len = a.minus(b).norm();
            if (!(len > 0.01f) || len > 4000)
                continue;
            float d = carry;
            for (; d < len; d += gap)
                nvgCircle(vg, a.x + (b.x - a.x) * d / len, a.y + (b.y - a.y) * d / len, 0.75f);
            carry = d - len;
        }
        nvgFillColor(vg, color);
        nvgFill(vg);
    }
    /// A playhead at `x`: a stem under a small triangle; `ghost` draws where it would have been.
    void head(float x, bool ghost = false) const {
        if (ghost) {
            nvgBeginPath(vg);
            for (float y = 24; y < kFloor; y += 5) {
                nvgMoveTo(vg, x, y);
                nvgLineTo(vg, x, std::min(kFloor, y + 2.5f));
            }
            nvgStrokeColor(vg, c.guide);
            nvgStrokeWidth(vg, 1.5f);
            nvgLineCap(vg, NVG_BUTT);
            nvgStroke(vg);
            return;
        }
        line(x, 24, x, kFloor - 0.5f, tint, 2);
        nvgBeginPath(vg);
        nvgMoveTo(vg, x - 4, 20);
        nvgLineTo(vg, x + 4, 20);
        nvgLineTo(vg, x, 25.5f);
        nvgClosePath(vg);
        nvgFillColor(vg, tint);
        nvgFill(vg);
    }
};

double sixteenths(DeviceType type, const tags::Values& v, int param) {
    return tags::sixteenthsOf(type, param, v[param]);
}

// ---- Playheads ------------------------------------------------------------------------------------------------

/// Which way the playhead moves and how fast: chevrons, more of them the faster it goes.
void drawMoves(const Pen& p, const tags::Values& v, float w) {
    int way = v.i(ph::kDirection), order = v.i(ph::kOrder);
    p.floor(w);
    if (order > 0) {
        // Steps in another order: hops from the playhead to places along its way.
        float x0 = 14, last = x0;
        for (int k = 0; k < 4; k++) {
            float x = x0 + 9 + float(playheads::orderedStep(playheads::Order(order), k, 5, 0, 7)) / 4 * (w - x0 - 22);
            std::vector<Vec> hop;
            for (int q = 0; q <= 12; q++) {
                float t = float(q) / 12;
                hop.push_back(Vec(last + (x - last) * t, 32 - 9 * std::sin(t * float(M_PI))));
            }
            p.dots(hop, nvgTransRGBAf(p.tint, 0.8f - 0.12f * float(k)), 3.5f);
            p.box(x - 2.5f, 34, 5, 10, 1 - 0.17f * float(k));
            last = x;
        }
        p.head(x0);
        return;
    }
    int n = std::clamp(int(std::lround(2 + std::log2(tags::rateOf(v[ph::kRate])) * 1.4)), 1, 6);
    float x = way == 0 ? 26 : way == 1 ? w - 26 : w / 2;
    if (way == 3) {
        p.box(x + 9, 28, 3, 12);
        p.box(x + 15, 28, 3, 12);
    }
    for (float dir : {1.f, -1.f}) {
        if (way == 3 || (way == 0 && dir < 0) || (way == 1 && dir > 0))
            continue;
        for (int i = 0; i < n; i++) {
            float cx = x + dir * (11 + float(i) * 9);
            if (cx < 5 || cx > w - 5)
                break;
            p.path({Vec(cx - dir * 2.5f, 29), Vec(cx + dir * 2.5f, 34), Vec(cx - dir * 2.5f, 39)},
                   nvgTransRGBAf(p.tint, 1 - float(i) * 0.13f));
        }
    }
    p.head(x);
}

/// Where a playhead meets evenly spaced notes over one cycle of its Speed curve, and the curve over them.
void drawSpeed(const Pen& p, const tags::Values& v, float w) {
    auto [bend, strength] = playheads::curveShape(v.i(ph::kSpeedCurve));
    p.floor(w);
    for (int i = 0; i < 9; i++) {
        float at = float(playheads::unwarp(bend, strength, double(i) / 8));
        p.box(7 + std::clamp(at, 0.f, 1.f) * (w - 18), 35, 4, 9);
    }
    std::vector<Vec> curve;
    for (int q = 0; q <= 40; q++) {
        double t = double(q) / 40;
        curve.push_back(Vec(9 + float(t) * (w - 18), 32 - 9 * float(playheads::warp(bend, strength, t))));
    }
    p.dots(curve, nvgTransRGBAf(p.tint, 0.6f), 3.5f);
}

/// The playhead beside the place it would have without its Offset.
void drawOffset(const Pen& p, const tags::Values& v, float w) {
    float o = float(sixteenths(DeviceType::Playheads, v, ph::kTimeOffset));
    float away = std::min(w / 2 - 9, 9 * std::log2(1 + std::fabs(o))) * (o < 0 ? -1.f : 1.f);
    p.floor(w);
    if (std::fabs(away) > 0.5f)
        p.head(w / 2, true);
    p.head(w / 2 + away);
}

/// The repeated part, spaced by its Curve; one long note while nothing repeats.
void drawRepeat(const Pen& p, const tags::Values& v, float w) {
    p.floor(w);
    if (v.i(ph::kRepeatSize) == 0) {
        p.box(kSide, 32, w - 2 * kSide, 12, 0.4f);
        return;
    }
    int n = std::max(1, v.i(ph::kRepeatTimes));
    auto [bend, strength] = playheads::curveShape(v.i(ph::kCurve));
    float size = 8 * std::pow(float(sixteenths(DeviceType::Playheads, v, ph::kRepeatSize)), 0.73f);
    float wide = std::min(std::clamp(size, 4.f, 40.f), (w - 2 * kSide) / float(n) - 2);
    for (int k = 0; k < n; k++) {
        float at = float(playheads::unwarp(bend, strength, double(k) / n));
        p.box(kSide + std::clamp(at, 0.f, 1.f) * (w - 2 * kSide), 30, wide, 14, 1 - 0.5f * float(k) / float(n));
    }
}

// ---- Pitch ----------------------------------------------------------------------------------------------------

/// A note going in and the same note higher or lower.
void drawTranspose(const Pen& p, const tags::Values& v, float w) {
    float t = v[dk::kSemitones] + 12 * v[dk::kOctaves] + v[dk::kKeySteps] * 12 / 7;
    float y = 29 - (t > 0 ? 1.f : t < 0 ? -1.f : 0.f) * std::min(12.f, std::sqrt(std::fabs(t)) * 3.4f);
    p.ghost(16, 29, 56, 7);
    float x0 = 80, x1 = w - 86;
    std::vector<Vec> way;
    for (int q = 0; q <= 24; q++) {
        float s = float(q) / 24, ease = s * s * (3 - 2 * s);
        way.push_back(Vec(x0 + (x1 - x0) * s, 32.5f + (y - 29) * ease));
    }
    p.dots(way, p.c.idle, 4);
    p.box(w - 76, y, 56, 7);
}

/// The twelve notes, the key's lit and its root brightest.
void drawScale(const Pen& p, const tags::Values& v, float w) {
    bool fixed = v.i(dk::kKeyFrom) == int(chain::KeyFrom::Fixed);
    const std::vector<ScaleDef>& scales = builtinScales();
    int root = fixed ? v.i(dk::kRoot) : v.keyRoot;
    uint16_t mask = fixed ? scales[size_t(std::clamp(v.i(dk::kScale), 0, int(scales.size()) - 1))].mask : v.keyMask;
    float each = (w - 2 * kSide) / 12;
    for (int k = 0; k < 12; k++) {
        bool black = k == 1 || k == 3 || k == 6 || k == 8 || k == 10;
        int degree = ((k - root) % 12 + 12) % 12;
        bool in = (mask >> degree) & 1;
        p.box(kSide + float(k) * each, 18, each - 2, black ? 17 : 26, in ? (degree == 0 ? 1 : 0.7f) : 1,
              in ? p.tint : p.c.tag);
    }
}

/// The notes one note becomes, each a little later with Strum.
void drawChord(const Pen& p, const tags::Values& v, float w) {
    std::vector<int> notes = tags::chordOnC(v);
    if (notes.empty())
        return;
    int lo = *std::min_element(notes.begin(), notes.end()), hi = *std::max_element(notes.begin(), notes.end());
    float each = std::min(1.9f, 20.f / float(std::max(1, hi - lo)));
    for (size_t i = 0; i < notes.size(); i++) {
        float late = float(i) * v[dk::kStrum] * 0.35f;
        p.box(12 + late, 41 - float(notes[i] - lo) * each, w - 24 - late, 3.5f, 1 - float(i) * 0.1f);
    }
}

// ---- Rhythm ---------------------------------------------------------------------------------------------------

/// Four notes as written over the same notes with their new lengths.
void drawLength(const Pen& p, const tags::Values& v, float w) {
    const float lengths[] = {0.7f, 0.4f, 0.85f, 0.55f};
    float each = (w - 14) / 4;
    auto mode = chain::LengthMode(v.i(dk::kMode));
    for (int i = 0; i < 4; i++) {
        float x = 7 + float(i) * each, was = lengths[i] * (each - 6), now;
        if (mode == chain::LengthMode::Scale)
            now = was * v[dk::kScaleBy] / 100;
        else if (mode == chain::LengthMode::Fixed)
            now = each * 0.16f * std::pow(float(sixteenths(DeviceType::NoteLength, v, dk::kLength)), 0.75f);
        else
            now = each - 1 + v[dk::kOverlap] * 0.12f;
        p.ghost(x, 20, was, 8);
        p.box(x, 34, std::min({now, each * 1.1f, w - 4 - x}), 8, i % 2 ? 0.75f : 1);
    }
}

/// The order it plays three held notes in, over its octaves.
void drawArpOrder(const Pen& p, const tags::Values& v, float w) {
    constexpr int kSteps = 10;
    int pool = 3 * std::max(1, v.i(dk::kArpOctaves));
    float each = (w - 2 * kSide) / kSteps, up = 20.f / float(std::max(1, pool - 1));
    bool chord = v.i(dk::kPattern) == int(chain::ArpPattern::Chord);
    for (int i = 0; i < kSteps; i++)
        for (int n = 0; n < (chord ? pool : 1); n++) {
            int note = chord ? n : tags::arpStep(v.i(dk::kPattern), pool, i);
            p.box(kSide + float(i) * each, 41 - float(note) * up, each - 2, std::min(3.5f, 24.f / float(pool)));
        }
}

/// Its steps: how many, how long, how swung and how loud.
void drawArpSteps(const Pen& p, const tags::Values& v, float w) {
    int n = std::clamp(int(std::lround(12 / std::sqrt(sixteenths(DeviceType::Arpeggiator, v, dk::kRate)))), 1, 16);
    float each = (w - 2 * kSide) / float(n);
    auto mode = chain::ArpVelocity(v.i(dk::kArpVelocity));
    const float played[] = {21, 16, 19, 14};
    p.floor(w);
    for (int i = 0; i < n; i++) {
        float tall = mode == chain::ArpVelocity::Fixed    ? 18.f
                     : mode == chain::ArpVelocity::Accent ? (i % 4 ? 12.f : 22.f)
                                                          : played[i % 4];
        float x = kSide + float(i) * each + (i % 2 ? v[dk::kSwing] / 100 * each * 0.5f : 0);
        p.box(x, 44 - tall, std::min({v[dk::kGate] / 100 * each - 1, each - 1, w - 4 - x}), tall, 0.95f);
    }
}

/// How an Arpeggiator's written line sounds: every note at its height, length and strength.
void drawLine(const Pen& p, const tags::Values& v, float w) {
    if (v.line.empty())
        return;
    float lo = 127, hi = -127;
    for (const tags::LineNote& n : v.line) {
        lo = std::min(lo, n.pitch);
        hi = std::max(hi, n.pitch);
    }
    float each = (w - 2 * kSide) / float(chain::kMaxLineSteps), up = std::min(1.f, 23.f / std::max(1.f, hi - lo));
    float base = 41 - (24 - (hi - lo) * up) / 2;
    for (const tags::LineNote& n : v.line)
        p.box(kSide + float(n.step) * each, base - (n.pitch - lo) * up, std::min(1.1f, n.gate) * each - 1, 3,
              0.35f + 0.65f * n.velocity);
}

/// The hits one note becomes, fading.
void drawNoteRepeat(const Pen& p, const tags::Values& v, float w) {
    int n = std::clamp(int(std::lround(16 / std::max(0.25, sixteenths(DeviceType::NoteRepeat, v, dk::kRepeatRate)))),
                       1, 32);
    float each = (w - 2 * kSide) / float(n);
    p.floor(w);
    for (int i = 0; i < n; i++) {
        float tall = std::max(2.f, 22 * std::pow(1 - v[dk::kRepeatDecay] / 100 * 0.3f, float(i)));
        p.box(kSide + float(i) * each, 44 - tall, each * v[dk::kRepeatGate] / 100, tall,
              1 - 0.4f * float(i) / float(n));
    }
}

/// A note and its echoes: their distance, how they fade, and how their pitch climbs.
void drawEcho(const Pen& p, const tags::Values& v, float w) {
    int n = std::max(1, v.i(dk::kRepeats));
    float step = 20 * std::pow(float(sixteenths(DeviceType::Echo, v, dk::kTime)), 0.7f);
    step = std::min(std::clamp(step, 8.f, 99.f), (w - 30) / float(n));
    p.floor(w);
    p.box(kSide, 20, 10, 24);
    for (int k = 1; k <= n; k++) {
        float left = std::pow(1 - v[dk::kDecay] / 100, float(k)), tall = std::max(3.f, 24 * left);
        float y = std::clamp(44 - tall - v[dk::kEchoPitch] * float(k) * 0.45f, 14.f, 42.f);
        p.box(kSide + float(k) * step, y, std::min(step - 1, 20 * v[dk::kEchoGate] / 100), std::min(tall, 44 - y),
              0.25f + 0.7f * left);
    }
}

// ---- Feel -----------------------------------------------------------------------------------------------------

/// What comes out for soft to hard notes.
void drawVelocity(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 16;
    float curve = v[dk::kCurve] / 100, power = curve >= 0 ? 1 / (1 + 2 * curve) : 1 - 2 * curve;
    float lo = v[dk::kMin] / 100, hi = v[dk::kMax] / 100, each = (w - 2 * kSide) / kNotes;
    p.floor(w);
    for (int i = 0; i < kNotes; i++) {
        float out = lo + (hi - lo) * std::pow(float(i + 1) / kNotes, power) + (rnd(i) - 0.5f) * v[dk::kRandom] / 100;
        float tall = std::clamp(out * 26, 1.5f, 26.f);
        p.box(kSide + float(i) * each, 44 - tall, each - 2, tall);
    }
}

/// Eight notes on the beat, each a little off in time, strength and length.
void drawHumanize(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 8;
    float each = (w - 2 * kSide) / kNotes;
    p.floor(w);
    for (int i = 0; i < kNotes; i++) {
        float x = 8 + float(i) * each, tall = 24 * (1 - rnd(i) * v[dk::kHumanizeVelocity] / 100);
        p.line(x, 17, x, kFloor - 1, p.c.base, 1);
        p.box(x + rnd(i + 3) * v[dk::kHumanizeTiming] * 0.3f, 44 - tall,
              9 * (1 + (rnd(i + 8) - 0.5f) * v[dk::kHumanizeLength] / 60), tall);
    }
}

/// Notes moved off their pitch by chance, some left out.
void drawRandom(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 9;
    float each = (w - 2 * kSide) / kNotes;
    for (int i = 0; i < kNotes; i++) {
        float x = kSide + float(i) * each, off = (rnd(i) - 0.5f) * 2 * v[dk::kRandomPitch];
        if (v.i(dk::kRandomInKey))
            off = std::round(off);
        p.ghost(x, 28, each - 4, 5);
        if (float(i * 7 % kNotes) * 100 / kNotes >= v[dk::kDrop])
            p.box(x, 28 - off * 1.1f, each - 4, 5);
    }
}

/// Every second note late by the swing.
void drawGroove(const Pen& p, const tags::Values& v, float w) {
    int n = v.i(dk::kGrooveGrid) == 0 ? 8 : 4;
    float each = (w - 2 * kSide) / float(n);
    p.floor(w);
    for (int i = 0; i < n; i++) {
        float x = 8 + float(i) * each, tall = i % 2 ? 15.f : 24.f;
        p.line(x, 38, x, kFloor - 1, p.c.idle, 1);
        p.box(x + (i % 2 ? (v[dk::kGrooveSwing] - 50) / 50 * each : 0), 44 - tall, 6, tall, i % 2 ? 0.7f : 1);
    }
}

/// Which notes are inside the pitch and velocity range.
void drawFilterRange(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 18;
    auto y = [](float note) { return 44 - note / 127 * 26; };
    float top = y(v[dk::kHighest]), bottom = y(v[dk::kLowest]), each = (w - 16) / kNotes;
    if (bottom > top)
        p.box(kSide, top, w - 2 * kSide, bottom - top, 0.6f, p.c.tag);
    for (int i = 0; i < kNotes; i++) {
        float note = rnd(i) * 127, hard = rnd(i + 11) * 100;
        bool in = note >= v[dk::kLowest] && note <= v[dk::kHighest] && hard >= v[dk::kMinVelocity] &&
                  hard <= v[dk::kMaxVelocity];
        p.box(8 + float(i) * each, y(note) - 2, each - 3, 4, in ? 1 : 0.6f, in ? p.tint : p.c.idle);
    }
}

/// Which notes of a run it keeps.
void drawFilterSkip(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 16;
    int every = std::max(1, v.i(dk::kEvery));
    float each = (w - 2 * kSide) / kNotes;
    p.floor(w);
    for (int i = 0; i < kNotes; i++) {
        bool in = ((i - v.i(dk::kOffset)) % every + every) % every == 0;
        p.box(kSide + float(i) * each, in ? 26 : 38, each - 3, in ? 18 : 6, in ? 1 : 0.6f, in ? p.tint : p.c.idle);
    }
}

/// Notes away from their place and pitch, as they drift.
void drawMotionDrift(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 6;
    float each = (w - 24) / kNotes;
    for (int i = 0; i < kNotes; i++) {
        float x = 8 + float(i) * each;
        p.ghost(x, 31, 14, 5);
        p.box(x + v[dk::kMotionTime] * 0.8f * rnd(i),
              std::clamp(31 - v[dk::kMotionPitch] * 1.1f * rnd(i + 3), 16.f, 39.f), 14, 5);
    }
}

/// Notes growing or shrinking in length and strength.
void drawMotionShape(const Pen& p, const tags::Values& v, float w) {
    constexpr int kNotes = 5;
    float each = (w - 14) / kNotes;
    p.floor(w);
    for (int i = 0; i < kNotes; i++) {
        float tall = std::clamp(16 * (1 + v[dk::kMotionVelocity] / 100 * float(i) * 0.25f), 3.f, 26.f);
        float wide = std::clamp(14 * (1 + v[dk::kMotionLength] / 100 * float(i) * 0.25f), 2.f, each - 2);
        p.box(7 + float(i) * each, 44 - tall, wide, tall, 1 - float(i) * 0.08f);
    }
}

/// Scales what follows to a picture `height` tall: in a taller one it stands at the bottom, in a shorter one it
/// shrinks. Returns the width to draw in.
float fitArt(NVGcontext* vg, float width, float height) {
    float scale = std::min(1.f, height / kArtHeight);
    nvgTranslate(vg, 0, height - kArtHeight * scale);
    nvgScale(vg, scale, scale);
    return width / scale;
}

} // namespace

void drawTile(NVGcontext* vg, DeviceType type, int tile, const tags::Values& v, float width, float height,
              NVGcolor tint) {
    const theme::DeviceColors& c = theme::deviceColors();
    constexpr float r = theme::metrics::kDeviceTagRadius;
    nvgSave(vg);
    nvgBeginPath(vg);
    nvgRoundedRectVarying(vg, 0, 0, width, height, r, r, 0, 0);
    nvgFillColor(vg, c.screen);
    nvgFill(vg);
    nvgIntersectScissor(vg, 0, 0, width, height);

    Pen p{vg, tint, c};
    width = fitArt(vg, width, height);
    switch (type) {
    case DeviceType::Playheads:
        tile == 0   ? drawMoves(p, v, width)
        : tile == 1 ? drawSpeed(p, v, width)
        : tile == 2 ? drawOffset(p, v, width)
                    : drawRepeat(p, v, width);
        break;
    case DeviceType::Transpose:
        drawTranspose(p, v, width);
        break;
    case DeviceType::Scale:
        drawScale(p, v, width);
        break;
    case DeviceType::Chord:
        drawChord(p, v, width);
        break;
    case DeviceType::NoteLength:
        drawLength(p, v, width);
        break;
    case DeviceType::Arpeggiator:
        tile == kLineTile ? drawLine(p, v, width) : tile == 0 ? drawArpOrder(p, v, width) : drawArpSteps(p, v, width);
        break;
    case DeviceType::NoteRepeat:
        drawNoteRepeat(p, v, width);
        break;
    case DeviceType::Echo:
        drawEcho(p, v, width);
        break;
    case DeviceType::Velocity:
        drawVelocity(p, v, width);
        break;
    case DeviceType::Humanize:
        drawHumanize(p, v, width);
        break;
    case DeviceType::Random:
        drawRandom(p, v, width);
        break;
    case DeviceType::Groove:
        drawGroove(p, v, width);
        break;
    case DeviceType::NoteFilter:
        tile == 0 ? drawFilterRange(p, v, width) : drawFilterSkip(p, v, width);
        break;
    case DeviceType::Motion:
        tile == 0 ? drawMotionDrift(p, v, width) : drawMotionShape(p, v, width);
        break;
    }

    nvgRestore(vg);
}

void drawModulator(NVGcontext* vg, const Modulator& m, const std::vector<float>& v, Rect area, NVGcolor color) {
    const theme::DeviceColors& c = theme::deviceColors();
    auto at = [&](int k) { return size_t(k) < v.size() ? v[size_t(k)] : 0.f; };
    auto sixteenthsOf = [](float rate) {
        return devices::slowRateTicks(int(std::lround(rate)), TimeSig()) / (kPpq / 4);
    };
    nvgSave(vg);
    nvgIntersectScissor(vg, area.pos.x, area.pos.y, area.size.x, area.size.y);
    nvgTranslate(vg, area.pos.x, area.pos.y);
    Pen p{vg, color, c};
    float w = fitArt(vg, area.size.x, area.size.y);
    // A repeating shape, -1..1, over a dashed line at its middle.
    auto wave = [&](const std::function<float(float)>& shape) {
        p.dots({Vec(kSide, 33), Vec(w - kSide, 33)}, c.idle, 5);
        std::vector<Vec> pts;
        for (int q = 0; q <= 160; q++)
            pts.push_back(Vec(kSide + (w - 2 * kSide) * float(q) / 160, 33 - 10 * shape(float(q) / 160)));
        p.path(pts, color);
    };
    switch (m.type) {
    case ModulatorType::Lfo: {
        using namespace mods;
        auto shape = Shape(std::clamp(int(at(knob::kShape)), 0, int(Shape::SmoothRandom)));
        double cycles = at(knob::kSync) > 0.5f ? 8 / std::sqrt(sixteenthsOf(at(knob::kSyncedRate)))
                                               : 2 * std::sqrt(double(at(knob::kRate)));
        // The random shapes take one value a cycle: more cycles show that they change.
        cycles = std::clamp(cycles, 0.5, 8.0) * (shape >= Shape::SampleHold ? 3 : 1);
        bool both = at(knob::kBipolar) > 0.5f;
        wave([&](float x) {
            double t = double(x) * cycles + double(at(knob::kPhase)) / 360;
            int k = int(std::floor(t));
            float y = lfoShape(shape, t - std::floor(t), rnd(k) * 2 - 1, rnd(k + 1) * 2 - 1);
            return both ? y : (y + 1) / 2;
        });
        break;
    }
    case ModulatorType::Random: {
        double steps = std::clamp(16 / std::sqrt(sixteenthsOf(at(mods::knob::kRandomRate))), 2.0, 24.0);
        float smooth = at(mods::knob::kRandomSmooth) / 100;
        bool both = at(mods::knob::kRandomBipolar) > 0.5f;
        wave([&](float x) {
            double t = double(x) * steps;
            int k = int(std::floor(t));
            float f = float(t - std::floor(t)), a = rnd(k), b = rnd(k + 1);
            float y = a + (b - a) * (smooth > 0 ? std::max(0.f, (f - 1 + smooth) / smooth) : 0.f);
            return both ? y * 2 - 1 : y;
        });
        break;
    }
    case ModulatorType::Ramp: {
        bool loops = at(mods::knob::kThen) > 0.5f, falls = at(mods::knob::kDirection) > 0.5f;
        float curve = at(mods::knob::kCurve) / 100;
        std::vector<Vec> pts;
        for (int q = 0; q <= 120; q++) {
            float x = float(q) / 120, t = loops ? x * 2 - std::floor(std::min(x * 2, 1.999f)) : std::min(1.f, x * 1.4f);
            t = curve > 0 ? 1 - std::pow(1 - t, 1 + 3 * curve) : std::pow(t, 1 - 3 * curve);
            pts.push_back(Vec(kSide + (w - 2 * kSide) * x, 43 - 22 * (falls ? 1 - t : t)));
        }
        p.path(pts, color);
        break;
    }
    case ModulatorType::Envelope: {
        using namespace mods;
        auto wide = [&](float ms) { return 5 + std::sqrt(std::min(ms, 10000.f) / 10000) * w * 0.26f; };
        float a = kSide + wide(at(knob::kAttack)), d = a + wide(at(knob::kDecay)), h = d + w * 0.14f;
        float level = 44 - at(knob::kSustain) * 0.27f, end = h + wide(at(knob::kRelease));
        p.floor(w);
        nvgBeginPath(vg);
        nvgMoveTo(vg, kSide, 44);
        for (Vec q : {Vec(a, 17), Vec(d, level), Vec(h, level), Vec(end, 44)})
            nvgLineTo(vg, q.x, q.y);
        nvgFillColor(vg, nvgTransRGBAf(color, 0.14f));
        nvgFill(vg);
        p.path({Vec(kSide, 44), Vec(a, 17), Vec(d, level), Vec(h, level), Vec(end, 44)}, color);
        break;
    }
    case ModulatorType::Note: {
        const float heights[] = {0.5f, 0.8f, 0.35f, 0.95f, 0.6f, 0.7f, 0.4f, 0.85f};
        float each = (w - 2 * kSide) / 8;
        p.floor(w);
        for (int i = 0; i < 8; i++)
            p.box(kSide + float(i) * each, 44 - heights[i] * 24, each - 3, heights[i] * 24);
        break;
    }
    case ModulatorType::Macro:
        p.box(8, 28, w - 16, 8, 1, c.tag);
        if (at(mods::knob::kValue) > 0)
            p.box(8, 28, (w - 16) * at(mods::knob::kValue) / 100, 8);
        break;
    case ModulatorType::Curve: {
        mods::Drawn drawn = mods::drawnOf(m);
        double length = double(std::max<Tick>(1, m.length));
        auto place = [&](double tick, float value) {
            return Vec(8 + float(tick / length) * (w - 16), 43 - value * 24);
        };
        std::vector<Vec> pts;
        for (int q = 0; q <= 120; q++)
            pts.push_back(place(length * q / 120, mods::drawnAt(drawn, length * q / 120)));
        p.path(pts, color, 1.6f);
        if (m.points.size() <= 12)
            for (const AutoPoint& point : m.points) {
                Vec q = place(double(point.t), point.value);
                nvgBeginPath(vg);
                nvgCircle(vg, q.x, q.y, 2.2f);
                nvgFillColor(vg, color);
                nvgFill(vg);
            }
        break;
    }
    case ModulatorType::Steps:
        break; // its bars are drawn where they are edited
    }
    nvgRestore(vg);
}

float drawValue(NVGcontext* vg, float x, float cy, const std::string& label, float size, NVGcolor color, bool draw) {
    tags::ValueText t = tags::splitLabel(label);
    draw::TextStyle main{theme::fonts::uiStrong(), size, color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle small{theme::fonts::uiStrong(), size * 0.76f, color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle unit{theme::fonts::ui(), size * 0.78f, nvgTransRGBAf(color, color.a * 0.65f),
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle slash{theme::fonts::ui(), size * 1.05f, nvgTransRGBAf(color, color.a * 0.5f),
                          NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float at = x;
    auto put = [&](const draw::TextStyle& st, const std::string& s, float dy) {
        if (s.empty())
            return;
        if (draw)
            draw::text(vg, st, at, cy + dy, s);
        at += draw::textWidth(vg, st, s);
    };
    put(main, t.sign, 0);
    if (!t.num.empty()) {
        // A stacked fraction: the top a little up, the bottom a little down.
        put(small, t.num, -0.3f * size * 0.76f);
        at += 0.5f;
        put(slash, "/", 0);
        at += 0.5f;
        put(small, t.den, 0.22f * size * 0.76f);
    } else {
        put(main, t.text, 0);
    }
    if (!t.unit.empty()) {
        at += 2;
        put(unit, t.unit, 0.5f);
    }
    if (!t.mark.empty()) {
        at += 2;
        put(unit, t.mark, 0.5f);
    }
    return at - x;
}

/// Draws a value from `x` in at most `room`: without its unit when that is too wide, then smaller, then cut.
static void drawFittedValue(NVGcontext* vg, float x, float cy, std::string label, float room, NVGcolor color) {
    float size = theme::metrics::kDeviceTagText;
    float wide = drawValue(vg, x, cy, label, size, color, false);
    if (wide > room) {
        for (const char* unit : {" steps", " st", " oct"}) {
            size_t at = label.size() >= std::strlen(unit) ? label.size() - std::strlen(unit) : std::string::npos;
            if (at != std::string::npos && label.compare(at, std::string::npos, unit) == 0)
                label.resize(at);
        }
        wide = drawValue(vg, x, cy, label, size, color, false);
    }
    if (wide > room) {
        size = std::max(9.f, size * room / wide);
        if (drawValue(vg, x, cy, label, size, color, false) > room + 0.5f) {
            draw::TextStyle cut{theme::fonts::uiStrong(), size, color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            draw::text(vg, cut, x, cy, draw::ellipsize(vg, cut, label, room));
            return;
        }
    }
    drawValue(vg, x, cy, label, size, color);
}

void drawCell(NVGcontext* vg, const Cell& cell) {
    namespace m = theme::metrics;
    const Rect& r = cell.rect;
    float round = m::kDeviceTagRadius, cy = r.getCenter().y;
    nvgBeginPath(vg);
    nvgRoundedRectVarying(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, 0, 0, cell.last ? round : 0,
                          cell.first ? round : 0);
    nvgFillColor(vg, cell.face);
    nvgFill(vg);
    float size = std::min(m::kDeviceCellIcon, r.size.y - 4);
    if (cell.label.empty()) {
        draw::linePaths(vg, cell.icon, Rect(r.getCenter().x - size / 2, cy - size / 2, size, size), cell.icons);
        return;
    }
    float x = r.pos.x + 7;
    draw::linePaths(vg, cell.icon, Rect(x, cy - size / 2, size, size), cell.icons);
    x += size + 5;
    drawFittedValue(vg, x, cy, cell.label, r.getRight() - 3 - x, cell.ink);
}

void drawTitleButton(NVGcontext* vg, Rect r, const char* icon, NVGcolor color, bool hot, bool on,
                     const std::string& word) {
    const theme::Palette& c = theme::colors();
    if (hot || on)
        draw::roundedRect(vg, r, theme::metrics::kDeviceTagRadius, on && !hot ? c.bg2 : nvgTransRGBAf(c.text0, 0.13f));
    constexpr float size = theme::metrics::kDeviceCellIcon;
    float x = word.empty() ? r.getCenter().x - size / 2 : r.pos.x + 3;
    draw::linePaths(vg, icon, Rect(x, r.getCenter().y - size / 2, size, size), color);
    if (word.empty())
        return;
    draw::TextStyle text{theme::fonts::uiStrong(), theme::metrics::kDeviceTagText, color,
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, text, x + size + 3, r.getCenter().y, word);
}

/// What the chance button says after its icon.
static std::string chanceWord(int32_t variation, const char* own) {
    return own ? own : variation < 1 ? "" : std::to_string(variation);
}

float chanceWidth(int32_t variation, const char* own) {
    std::string word = chanceWord(variation, own);
    // Three digits' room for a number, so rolling another never moves what is beside it.
    return word.empty() ? theme::metrics::kDeviceButton : own ? 48.f : 42.f;
}

void drawChance(NVGcontext* vg, Rect r, int32_t variation, bool hot, const char* own) {
    const theme::Palette& c = theme::colors();
    drawTitleButton(vg, r, own || variation >= 1 ? icons::dev::kLatch : icons::dev::kShuffle, hot ? c.text0 : c.text1,
                    hot, false, chanceWord(variation, own));
}

void drawOwnMark(NVGcontext* vg, float x, float cy, bool lit) {
    namespace m = theme::metrics;
    const theme::OwnMarkColors& o = theme::ownMarkColors();
    Rect card(x, cy - m::kOwnMarkHeight / 2, m::kOwnMarkWidth, m::kOwnMarkHeight);
    draw::roundedRect(vg, card, 3, lit ? o.lit : o.unlit);
    if (!lit)
        draw::roundedRectStroke(vg, card.shrink(Vec(0.5f, 0.5f)), 2.5f, o.edge, 1);
    // Two tags, a short one over a long one, as on the strip's cards.
    NVGcolor ink = lit ? o.litInk : o.unlitInk;
    draw::roundedRect(vg, Rect(x + 3, cy - 3, 6, 2.2f), 1.1f, ink);
    draw::roundedRect(vg, Rect(x + 3, cy + 0.8f, 10, 2.2f), 1.1f, ink);
}

void drawOwnMarkSmall(NVGcontext* vg, float x, float cy, bool lit) {
    namespace m = theme::metrics;
    const theme::OwnMarkColors& o = theme::ownMarkColors();
    Rect card(x, cy - m::kOwnMarkSmallHeight / 2, m::kOwnMarkSmallWidth, m::kOwnMarkSmallHeight);
    draw::roundedRect(vg, card, 2, lit ? o.lit : o.unlit);
    if (!lit)
        draw::roundedRectStroke(vg, card.shrink(Vec(0.5f, 0.5f)), 1.5f, o.edge, 1);
    NVGcolor ink = lit ? o.litInk : o.unlitInk;
    draw::roundedRect(vg, Rect(x + 2.2f, cy - 2.4f, 4.5f, 1.7f), 0.85f, ink);
    draw::roundedRect(vg, Rect(x + 2.2f, cy + 0.6f, 7.5f, 1.7f), 0.85f, ink);
}

} // namespace tessera::tiles
