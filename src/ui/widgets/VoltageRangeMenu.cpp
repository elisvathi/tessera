#include "VoltageRangeMenu.hpp"

#include "../../model/Automation.hpp"
#include "../../model/AutomationEdits.hpp"
#include "MenuTextField.hpp"

#include <cmath>
#include <cstdlib>

namespace tessera {

namespace {

// Rack's own signals stay within ±12 V; a typed range is kept inside that.
constexpr float kMaxVolts = 12;

/// Reads a typed voltage ("-5", "−5", "2.5 V"). Empty when it isn't a number.
std::optional<float> parseVolts(std::string text) {
    // A typed or pasted minus sign is often the Unicode one.
    for (size_t at = text.find("\u2212"); at != std::string::npos; at = text.find("\u2212"))
        text.replace(at, 3, "-");
    const char* start = text.c_str();
    char* end = nullptr;
    float v = std::strtof(start, &end);
    if (end == start || !std::isfinite(v))
        return std::nullopt;
    return std::clamp(v, -kMaxVolts, kMaxVolts);
}

/// "%g" of a voltage, without "-0".
std::string voltsText(float v) {
    char buf[24];
    snprintf(buf, sizeof(buf), "%g", double(v == 0 ? 0.f : v));
    return buf;
}

} // namespace

std::string voltageRangeText(float bottom, float top) { return voltsText(bottom) + " to " + voltsText(top) + " V"; }

void appendVoltageRangeItems(rack::ui::Menu* menu, float bottom, float top, SetVoltageRange set) {
    for (const VoltageRange& r : voltageRanges())
        menu->addChild(rack::createCheckMenuItem(
            r.name, "", [r, bottom, top] { return bottom == r.min && top == r.max; },
            [r, set] { set(r.min, r.max, std::string("Range ") + r.name); }));
    menu->addChild(new rack::ui::MenuSeparator);
    menu->addChild(rack::createMenuLabel("Top (V)"));
    menu->addChild(new MenuTextField(voltsText(top), [set](const std::string& text) {
        if (std::optional<float> v = parseVolts(text))
            set(std::nullopt, *v, "Range top");
    }));
    menu->addChild(rack::createMenuLabel("Bottom (V)"));
    menu->addChild(new MenuTextField(voltsText(bottom), [set](const std::string& text) {
        if (std::optional<float> v = parseVolts(text))
            set(*v, std::nullopt, "Range bottom");
    }));
    float rest = bottom + restInRange(bottom, top) * (top - bottom);
    menu->addChild(rack::createMenuLabel(rest == 0 ? "Where nothing is drawn it sends 0 V"
                                                   : "Where nothing is drawn it sends " + voltsText(rest) +
                                                         " V, the end nearest 0 V"));
}

} // namespace tessera
