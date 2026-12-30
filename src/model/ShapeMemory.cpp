#include "ShapeMemory.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

using curveEdits::LiveShape;
using curveEdits::ShapeKind;

namespace {

constexpr const char* kPlaceKeys[] = {"pitch", "notes", "lanes"};
constexpr double kMaxPerBeat = 1e4; // a tick-long part's speed, and a guard for a damaged file

/// The shape's part in beats, never 0.
double beatsOf(const LiveShape& s) { return double(std::max<Tick>(1, s.part.to - s.part.from)) / double(kPpq); }

/// The number at `key` when it lies in lo..hi.
std::optional<double> numberIn(const json_t* j, const char* key, double lo, double hi) {
    const json_t* v = json_object_get(j, key);
    if (!json_is_number(v))
        return std::nullopt;
    double x = json_number_value(v);
    return x >= lo && x <= hi ? std::optional<double>(x) : std::nullopt;
}

} // namespace

size_t ShapeMemory::indexOf(const LiveCurveShape& live) const {
    int place = !live.noteCurve ? 2 : *live.noteCurve == expr::Curve::Pitch ? 0 : 1;
    return size_t(place * kKinds + int(live.shape.kind));
}

void ShapeMemory::remember(const LiveCurveShape& live, Setting setting) {
    const LiveShape& s = live.shape;
    Settings& mine = all[indexOf(live)];
    switch (setting) {
    case Setting::Depth:
        mine.depth = s.depth;
        break;
    case Setting::Rate:
        mine.rate = s.kind == ShapeKind::Steps ? s.rate : s.rate / beatsOf(s);
        mine.tenths = s.rate != std::floor(s.rate);
        break;
    case Setting::Direction:
        mine.falling = s.falling;
        break;
    case Setting::Fades: {
        double length = beatsOf(s) * double(kPpq);
        mine.fades = std::make_pair(double(s.fadeIn) / length, double(s.fadeOut) / length);
        break;
    }
    }
}

void ShapeMemory::applyOwn(LiveCurveShape& live) const {
    LiveShape& s = live.shape;
    const Settings& mine = all[indexOf(live)];
    s.falling = mine.falling && curveEdits::shapeHasDirection(s.kind);
    if (!mine.rate || !curveEdits::shapeHasRate(s.kind))
        return;
    s.rate =
        curveEdits::snapRate(s.kind, *mine.rate * (s.kind == ShapeKind::Steps ? 1 : beatsOf(s)), mine.tenths, s.part);
}

void ShapeMemory::apply(LiveCurveShape& live) const {
    LiveShape& s = live.shape;
    const Settings& mine = all[indexOf(live)];
    applyOwn(live);
    if (mine.depth)
        s.depth = *mine.depth;
    // A Fade with neither fade would do nothing.
    bool some = mine.fades && (s.kind != ShapeKind::Fade || mine.fades->first + mine.fades->second > 0);
    if (some && curveEdits::shapeHasFades(s.kind)) {
        Tick length = std::max<Tick>(0, s.part.to - s.part.from);
        s.fadeIn = std::clamp<Tick>(std::llround(mine.fades->first * double(length)), 0, length);
        s.fadeOut = std::clamp<Tick>(std::llround(mine.fades->second * double(length)), 0, length - s.fadeIn);
    }
}

json_t* ShapeMemory::toJson() const {
    json_t* root = json_object();
    for (size_t i = 0; i < all.size(); i++) {
        const Settings& s = all[i];
        if (!s.depth && !s.rate && !s.fades && !s.falling)
            continue;
        const char* place = kPlaceKeys[i / kKinds];
        if (!json_object_get(root, place))
            json_object_set_new(root, place, json_object());
        json_t* j = json_object();
        if (s.depth)
            json_object_set_new(j, "depth", json_real(double(*s.depth)));
        if (s.rate)
            json_object_set_new(j, "rate", json_real(*s.rate));
        if (s.falling)
            json_object_set_new(j, "falling", json_true());
        if (s.tenths)
            json_object_set_new(j, "tenths", json_true());
        if (s.fades) {
            json_object_set_new(j, "fadeIn", json_real(s.fades->first));
            json_object_set_new(j, "fadeOut", json_real(s.fades->second));
        }
        json_object_set_new(json_object_get(root, place), curveEdits::shapeName(ShapeKind(i % kKinds)), j);
    }
    return root;
}

ShapeMemory ShapeMemory::fromJson(const json_t* root) {
    ShapeMemory out;
    for (size_t i = 0; i < out.all.size(); i++) {
        const json_t* j = json_object_get(json_object_get(root, kPlaceKeys[i / kKinds]),
                                          curveEdits::shapeName(ShapeKind(i % kKinds)));
        Settings& s = out.all[i];
        if (std::optional<double> depth = numberIn(j, "depth", -1, 1))
            s.depth = float(*depth);
        s.rate = numberIn(j, "rate", 0, kMaxPerBeat);
        s.falling = json_is_true(json_object_get(j, "falling"));
        s.tenths = json_is_true(json_object_get(j, "tenths"));
        std::optional<double> in = numberIn(j, "fadeIn", 0, 1), outShare = numberIn(j, "fadeOut", 0, 1);
        if (in && outShare)
            s.fades = std::make_pair(*in, *outShare);
    }
    return out;
}

ShapeMemory& shapeMemory() {
    static ShapeMemory memory;
    return memory;
}

} // namespace tessera
