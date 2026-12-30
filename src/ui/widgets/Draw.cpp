#include "Draw.hpp"

#include "../Theme.hpp"

#include <cctype>
#include <cstdlib>
#include <vector>

namespace tessera::draw {

namespace {

bool apply(NVGcontext* vg, const TextStyle& style) {
    if (!style.font || style.font->handle < 0)
        return false;
    nvgFontFaceId(vg, style.font->handle);
    nvgFontSize(vg, style.size);
    nvgTextLetterSpacing(vg, style.letterSpacing);
    nvgTextAlign(vg, style.align);
    nvgFillColor(vg, style.color);
    return true;
}

} // namespace

bool text(NVGcontext* vg, const TextStyle& style, float x, float y, const std::string& s) {
    if (!apply(vg, style))
        return false;
    nvgText(vg, x, y, s.c_str(), nullptr);
    return true;
}

bool textBox(NVGcontext* vg, const TextStyle& style, float x, float y, float width, const std::string& s) {
    if (!apply(vg, style))
        return false;
    nvgTextBox(vg, x, y, width, s.c_str(), nullptr);
    return true;
}

float textWidth(NVGcontext* vg, const TextStyle& style, const std::string& s) {
    if (!apply(vg, style))
        return 0;
    return nvgTextBounds(vg, 0, 0, s.c_str(), nullptr, nullptr);
}

std::string ellipsize(NVGcontext* vg, const TextStyle& style, const std::string& s, float maxWidth) {
    if (!apply(vg, style))
        return s;
    auto width = [&](const std::string& t) { return nvgTextBounds(vg, 0, 0, t.c_str(), nullptr, nullptr); };
    if (width(s) <= maxWidth)
        return s;
    std::string cut = s;
    while (!cut.empty()) {
        // Remove one whole UTF-8 character: its continuation bytes, then its lead byte.
        while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80)
            cut.pop_back();
        if (!cut.empty())
            cut.pop_back();
        if (width(cut + "…") <= maxWidth)
            return cut + "…";
    }
    return "";
}

CurvePoints::CurvePoints(NVGcontext* vg, std::optional<rack::math::Vec> mouse, NVGcolor inside)
    : vg(vg), mouse(mouse), inside(inside) {}

void CurvePoints::add(rack::math::Vec at, float room, NVGcolor color, Look look, bool square) {
    using namespace theme::metrics;
    float nearby = 0;
    if (mouse) {
        float t = std::clamp((kCurveFar - at.minus(*mouse).norm()) / (kCurveFar - kCurveNear), 0.f, 1.f);
        nearby = t * t * (3 - 2 * t);
    }
    points.push_back({at, room, nearby, color, look, square});
}

void CurvePoints::outline(const Point& p, float radius) {
    if (p.square)
        nvgRect(vg, p.at.x - radius, p.at.y - radius, 2 * radius, 2 * radius);
    else
        nvgCircle(vg, p.at.x, p.at.y, radius);
}

float CurvePoints::crowding(size_t i) const {
    constexpr size_t kBeside = 3;
    constexpr float kAlone = 1e6f; // not INFINITY: Rack builds with unsafe float math
    size_t from = i > kBeside ? i - kBeside : 0, to = std::min(points.size() - 1, i + kBeside);
    if (to - from <= kBeside)
        to = std::min(points.size() - 1, from + 2 * kBeside);
    if (to - from <= kBeside)
        return kAlone;
    for (size_t k = from; k < to; k++)
        if (points[k + 1].at.x <= points[k].at.x)
            return kAlone;
    return (points[to].at.x - points[from].at.x) / float(to - from);
}

void CurvePoints::draw() {
    using namespace theme::metrics;
    // Points too close to tell apart would only cover the line they are on: they show when you zoom in.
    std::vector<Point> shown;
    std::vector<float> spacing;
    for (size_t i = 0; i < points.size(); i++)
        if (float space = crowding(i); space >= kCurveCrowd || points[i].look == Look::Hot) {
            shown.push_back(points[i]);
            spacing.push_back(space);
        }
    points = std::move(shown);
    auto beadOf = [](const Point& p) { return std::clamp(p.room * kCurveBeadRoom, kCurveBeadCrowded, kCurveBead); };
    auto same = [](NVGcolor a, NVGcolor b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; };
    for (size_t i = 0; i < points.size();) {
        NVGcolor color = points[i].color;
        nvgBeginPath(vg);
        for (; i < points.size() && same(points[i].color, color); i++)
            if (points[i].look == Look::Plain && points[i].nearby <= 0)
                outline(points[i], beadOf(points[i]));
        nvgFillColor(vg, color);
        nvgFill(vg);
    }
    for (const Point& p : points) {
        if (p.look != Look::Plain || p.nearby <= 0)
            continue;
        float bead = beadOf(p), ring = std::max(bead, std::min(p.room * kCurveRingRoom, kCurveRing));
        nvgBeginPath(vg);
        outline(p, bead + (ring - bead) * p.nearby);
        nvgFillColor(vg, nvgLerpRGBA(p.color, nvgTransRGBAf(inside, p.color.a), p.nearby));
        nvgFill(vg);
        nvgStrokeColor(vg, p.color);
        nvgStrokeWidth(vg, 1.4f * p.nearby);
        nvgStroke(vg);
    }
    for (size_t i = 0; i < points.size(); i++) {
        const Point& p = points[i];
        if (p.look == Look::Plain)
            continue;
        nvgBeginPath(vg);
        outline(p, p.look == Look::Hot ? kCurvePointHot
                                       : std::clamp(spacing[i] * kCurveBeadRoom, kCurveBeadCrowded, kCurvePointPicked));
        nvgFillColor(vg, p.color);
        nvgFill(vg);
        nvgStrokeColor(vg, inside);
        nvgStrokeWidth(vg, 1.2f);
        nvgStroke(vg);
    }
}

void hotCurvePoint(NVGcontext* vg, rack::math::Vec at, NVGcolor color, NVGcolor edge, bool square) {
    float r = theme::metrics::kCurvePointHot;
    nvgBeginPath(vg);
    if (square)
        nvgRect(vg, at.x - r, at.y - r, 2 * r, 2 * r);
    else
        nvgCircle(vg, at.x, at.y, r);
    nvgFillColor(vg, color);
    nvgFill(vg);
    nvgStrokeColor(vg, edge);
    nvgStrokeWidth(vg, 1.2f);
    nvgStroke(vg);
}

void bendHandle(NVGcontext* vg, rack::math::Vec at, NVGcolor color, NVGcolor inside) {
    nvgBeginPath(vg);
    nvgCircle(vg, at.x, at.y, theme::metrics::kCurveBend);
    nvgFillColor(vg, inside);
    nvgFill(vg);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.2f);
    nvgStroke(vg);
}

/// A box this thin or thinner has nothing to show: NanoVG takes its corners for the same point.
static constexpr float kNoSize = 0.02f;

void clearFillMarks(NVGcontext* vg, rack::math::Vec size) {
    // NanoVG fills a shape of more than one part over the shape's whole bounds and wipes the marks there, so two
    // specks in opposite corners wipe all of it. See-through, so nothing shows.
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 1, 1);
    nvgRect(vg, size.x - 1, size.y - 1, 1, 1);
    nvgFillColor(vg, nvgRGBA(0, 0, 0, 0));
    nvgFill(vg);
}

void roundedRect(NVGcontext* vg, rack::math::Rect r, float radius, NVGcolor fill) {
    // A box with no width, such as an empty bar, would leave a mark that a later fill paints (clearFillMarks).
    if (!(r.size.x > kNoSize && r.size.y > kNoSize))
        return;
    nvgBeginPath(vg);
    nvgRoundedRect(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, radius);
    nvgFillColor(vg, fill);
    nvgFill(vg);
}

void roundedRectStroke(NVGcontext* vg, rack::math::Rect r, float radius, NVGcolor stroke, float width) {
    nvgBeginPath(vg);
    nvgRoundedRect(vg, r.pos.x + width / 2, r.pos.y + width / 2, r.size.x - width, r.size.y - width, radius);
    nvgStrokeColor(vg, stroke);
    nvgStrokeWidth(vg, width);
    nvgStroke(vg);
}

void dice(NVGcontext* vg, rack::math::Rect r, DicePart part, int32_t variation, bool hot, NVGcolor tint,
          const char* fixedLabel) {
    const theme::Palette& c = theme::colors();
    if (part == DicePart::Roll) {
        roundedRect(vg, r, 3, hot ? c.line1 : c.bg2);
        roundedRectStroke(vg, r, 3, c.line1, 1);
        rack::math::Vec m = r.getCenter();
        roundedRectStroke(vg, rack::math::Rect(m.x - 5.5f, m.y - 5.5f, 11, 11), 2.5f, c.text0, 1.2f);
        nvgBeginPath(vg);
        for (float k : {-2.6f, 0.f, 2.6f})
            nvgCircle(vg, m.x + k, m.y + k, 1);
        nvgFillColor(vg, c.text0);
        nvgFill(vg);
        return;
    }
    bool fixedHalf = part == DicePart::Fixed;
    bool on = fixedHalf == (variation >= 1);
    NVGcolor lit = fixedHalf ? tint : c.accent;
    // Each half rounded on its outer side only, so the two read as one switch.
    nvgBeginPath(vg);
    if (fixedHalf)
        nvgRoundedRectVarying(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, 3, 0, 0, 3);
    else
        nvgRoundedRectVarying(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, 0, 3, 3, 0);
    nvgFillColor(vg, on ? nvgTransRGBAf(lit, 0.28f) : hot ? c.bg2 : nvgRGBAf(0, 0, 0, 0));
    nvgFill(vg);
    nvgStrokeColor(vg, c.line1);
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
    TextStyle style{fixedHalf ? theme::fonts::mono() : theme::fonts::ui(), fixedHalf ? 10.5f : 11.f,
                    on ? c.text0 : c.text2, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    int32_t number = variation < 0 ? -variation : variation;
    if (fixedHalf && fixedLabel)
        style.font = theme::fonts::ui();
    text(vg, style, r.getCenter().x, r.getCenter().y,
         fixedHalf ? (fixedLabel ? std::string(fixedLabel) : std::to_string(number)) : std::string("New"));
}

void valueRing(NVGcontext* vg, rack::math::Vec at, float size, float value, NVGcolor ring, NVGcolor fill) {
    constexpr float kFrom = 0.75f * float(M_PI), kSweep = 1.5f * float(M_PI);
    float radius = size / 2 - 1;
    nvgLineCap(vg, NVG_ROUND);
    nvgStrokeWidth(vg, 1.8f);
    nvgBeginPath(vg);
    nvgArc(vg, at.x, at.y, radius, kFrom, kFrom + kSweep, NVG_CW);
    nvgStrokeColor(vg, ring);
    nvgStroke(vg);
    if (value > 0.005f) {
        nvgBeginPath(vg);
        nvgArc(vg, at.x, at.y, radius, kFrom, kFrom + kSweep * std::min(value, 1.f), NVG_CW);
        nvgStrokeColor(vg, fill);
        nvgStroke(vg);
    }
}

void linePaths(NVGcontext* vg, const char* paths, rack::math::Rect r, NVGcolor color) {
    float scale = std::min(r.size.x, r.size.y) / 20.f;
    float ox = r.pos.x + (r.size.x - 20 * scale) / 2, oy = r.pos.y + (r.size.y - 20 * scale) / 2;
    auto X = [&](float x) { return ox + x * scale; };
    auto Y = [&](float y) { return oy + y * scale; };
    const char* s = paths;
    auto skip = [&] {
        while (*s == ' ' || *s == ',')
            s++;
    };
    auto number = [&] {
        skip();
        char* end = nullptr;
        float v = std::strtof(s, &end);
        s = end && end != s ? end : s + (*s ? 1 : 0);
        return v;
    };
    auto isNumber = [&] {
        skip();
        return (*s >= '0' && *s <= '9') || *s == '-' || *s == '.';
    };
    float x = 0, y = 0, startX = 0, startY = 0, ctrlX = 0, ctrlY = 0;
    char last = 0, previous = 0; // `last` repeats for more numbers; `previous` is the command that ran before
    std::vector<rack::math::Vec> dots;
    std::vector<float> dotRadii;
    nvgBeginPath(vg);
    while (*s) {
        skip();
        char cmd = *s;
        if (cmd == '|') {
            s++;
            last = previous = 0;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(cmd)))
            s++;
        else if (last)
            cmd = last == 'M' ? 'L' : last; // more numbers repeat the last command
        else
            break;
        switch (cmd) {
        case 'M':
            x = startX = number();
            y = startY = number();
            nvgMoveTo(vg, X(x), Y(y));
            break;
        case 'L':
            x = number();
            y = number();
            nvgLineTo(vg, X(x), Y(y));
            break;
        case 'H':
            x = number();
            nvgLineTo(vg, X(x), Y(y));
            break;
        case 'V':
            y = number();
            nvgLineTo(vg, X(x), Y(y));
            break;
        case 'h':
            x += number();
            nvgLineTo(vg, X(x), Y(y));
            break;
        case 'v':
            y += number();
            nvgLineTo(vg, X(x), Y(y));
            break;
        case 'C': {
            float x1 = number(), y1 = number(), x2 = number(), y2 = number();
            x = number();
            y = number();
            nvgBezierTo(vg, X(x1), Y(y1), X(x2), Y(y2), X(x), Y(y));
            ctrlX = x2, ctrlY = y2;
            break;
        }
        case 'Q': {
            ctrlX = number();
            ctrlY = number();
            x = number();
            y = number();
            nvgQuadTo(vg, X(ctrlX), Y(ctrlY), X(x), Y(y));
            break;
        }
        case 'T': {
            // The control point mirrors the last one through the current point.
            bool smooth = previous == 'Q' || previous == 'T';
            ctrlX = smooth ? 2 * x - ctrlX : x;
            ctrlY = smooth ? 2 * y - ctrlY : y;
            x = number();
            y = number();
            nvgQuadTo(vg, X(ctrlX), Y(ctrlY), X(x), Y(y));
            break;
        }
        case 'Z':
        case 'z':
            nvgClosePath(vg);
            x = startX, y = startY;
            break;
        case 'O': {
            float cx = number(), cy = number();
            dots.push_back(rack::math::Vec(cx, cy));
            dotRadii.push_back(number());
            break;
        }
        default:
            s += *s ? 1 : 0;
            break;
        }
        previous = cmd;
        last = cmd == 'Z' || cmd == 'z' || cmd == 'O' ? 0 : cmd;
        if (!isNumber() && last)
            last = 0;
    }
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.6f * scale);
    nvgLineCap(vg, NVG_ROUND);
    nvgLineJoin(vg, NVG_ROUND);
    nvgStroke(vg);
    if (!dots.empty()) {
        nvgBeginPath(vg);
        for (size_t i = 0; i < dots.size(); i++)
            nvgCircle(vg, X(dots[i].x), Y(dots[i].y), dotRadii[i] * scale);
        nvgFillColor(vg, color);
        nvgFill(vg);
    }
}

} // namespace tessera::draw
