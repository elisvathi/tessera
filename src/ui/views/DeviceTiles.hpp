#pragma once

#include "../interaction/DeviceTags.hpp"

#include <rack.hpp>

#include <string>
#include <vector>

/// The pictures on the device blocks (docs/DEVICES.md §1.1): each shows one idea with a few flat shapes on a dark
/// ground, grey outlines for notes going in and the device's colour for notes coming out. The strip caches each
/// picture in a framebuffer and calls this only when its values change.
namespace tessera::tiles {

/// The picture of an Arpeggiator's written line (Pattern), in place of its two usual ones.
constexpr int kLineTile = 2;

/// Draws picture `tile` of a `type` device on a dark `width` × `height` ground at the origin, for the values `v`, in
/// `tint`. In a lower band the drawing shrinks to fit.
void drawTile(NVGcontext* vg, DeviceType type, int tile, const tags::Values& v, float width, float height,
              NVGcolor tint);

/// Draws what modulator `m` does, in `area`, in `color`, without a ground: its wave, ramp, envelope, curve or value.
/// `values` are its settings as they show now, in display units. Steps draws nothing: its bars are edited in place.
void drawModulator(NVGcontext* vg, const Modulator& m, const std::vector<float>& values, rack::math::Rect area,
                   NVGcolor color);

/// Draws a value as a tag or a panel chip reads it, starting at `x` on the line `cy`: stacked fractions, a small unit
/// and a small T or D. Returns its width; with `draw` false it only measures.
float drawValue(NVGcontext* vg, float x, float cy, const std::string& label, float size, NVGcolor color,
                bool draw = true);

/// One cell of the row under a picture: a setting, or a button in the modulators' part of a block.
struct Cell {
    rack::math::Rect rect;
    const char* icon = "";
    std::string label; // its value; empty: the icon alone, in the middle
    NVGcolor icons;    // the icon's colour
    NVGcolor face;     // the cell's ground
    NVGcolor ink;      // the value's colour
    bool first = true; // the row's first and last cell round their outer corner
    bool last = true;
};
void drawCell(NVGcontext* vg, const Cell& cell);

/// A button in a title row: its icon on a light ground while hovered or `on`, and a word after it.
void drawTitleButton(NVGcontext* vg, rack::math::Rect r, const char* icon, NVGcolor color, bool hot, bool on = false,
                     const std::string& word = "");
/// The button that says how a device or modulator plays by chance: new every pass, or the same (with its number, or
/// `own` for a line the user wrote). How wide it is, and drawing it.
float chanceWidth(int32_t variation, const char* own = nullptr);
void drawChance(NVGcontext* vg, rack::math::Rect r, int32_t variation, bool hot, const char* own = nullptr);

/// The mark of a clip with its own devices (docs/DECISIONS.md §157): a tiny device card with two tags on it,
/// kOwnMarkWidth wide from `x` on the line `cy`. Lit: it plays through them; unlit (outlined): it keeps them but plays
/// the track's for now.
void drawOwnMark(NVGcontext* vg, float x, float cy, bool lit);
/// The own-devices card at its small size (kOwnMarkSmallWidth), for slots too narrow for the full card: the same
/// picture, so it reads the same. Its left edge at `x`, centred on `cy`.
void drawOwnMarkSmall(NVGcontext* vg, float x, float cy, bool lit);

} // namespace tessera::tiles
