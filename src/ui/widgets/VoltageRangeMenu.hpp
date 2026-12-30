#pragma once

#include <rack.hpp>

#include <functional>
#include <optional>
#include <string>

namespace tessera {

/// Changes a curve's range as one undo step named `undoName`. A side left empty keeps its current value; the
/// caller ignores a range whose bottom is not below its top.
using SetVoltageRange =
    std::function<void(std::optional<float> bottom, std::optional<float> top, const std::string& undoName)>;

/// "0 to 10 V", "-5 to 5 V": how a curve's range reads in its menu.
std::string voltageRangeText(float bottom, float top);

/// Adds the Range items every curve with volts shows, automation lanes and note curves alike (docs/design/CURVES.md):
/// the presets, Top and Bottom fields to type any range, and a line saying what the curve sends where nothing is
/// drawn.
void appendVoltageRangeItems(rack::ui::Menu* menu, float bottom, float top, SetVoltageRange set);

} // namespace tessera
