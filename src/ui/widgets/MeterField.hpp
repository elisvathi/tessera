#pragma once

#include "../../model/Meter.hpp"
#include "../EditorContext.hpp"
#include "HoverTooltip.hpp"

#include <rack.hpp>

#include <functional>
#include <optional>

namespace tessera {

/// Which number of a time signature the pointer is on: the beats in a bar (top) or the beat unit (bottom).
enum class MeterPart { None, Beats, Unit };

/// How far a drag goes for one step of a time signature's number.
constexpr float kMeterPxPerStep = 10;
/// What every time signature control says it does.
constexpr const char* kMeterTip =
    "Time signature: drag a number up or down, or scroll it. Double-click to type, e.g. 7/8";

/// `from` after a drag of `upPx` pixels upwards on `part`: one step per kMeterPxPerStep, up adds beats or makes the
/// beat shorter (4 to 8).
TimeSig meterDragged(TimeSig from, MeterPart part, float upPx);
/// The time signature as text ("7/8").
std::string meterText(TimeSig ts);
/// Reads a typed time signature for `apply`, or tells the user what it expects. Used when a typed field commits.
void applyTypedMeter(EditorContext& ctx, const std::string& text, TimeSig now,
                     const std::function<void(TimeSig)>& apply);

/// A time signature shown as two numbers you drag or scroll, like the BPM field beside it: up or down on the top
/// number changes the beats in a bar, on the bottom one the beat unit (2, 4, 8, 16…). Double-click to type one
/// ("7/8"). One undo step per drag, wheel notch or typed value: `get` reads the signature each frame (nothing when
/// there is no song), and `set` makes the undo step.
class MeterField : public rack::widget::OpaqueWidget {
  public:
    MeterField(EditorContext& ctx, std::function<std::optional<TimeSig>()> get, std::function<void(TimeSig)> set)
        : ctx(ctx), get(std::move(get)), set(std::move(set)), tip(kMeterTip) {}

    void draw(const DrawArgs& args) override;
    void step() override;
    void onEnter(const EnterEvent& e) override;
    void onLeave(const LeaveEvent& e) override;
    void onHover(const HoverEvent& e) override;
    void onButton(const ButtonEvent& e) override;
    void onDragStart(const DragStartEvent& e) override;
    void onDragMove(const DragMoveEvent& e) override;
    void onDragEnd(const DragEndEvent& e) override;
    void onHoverScroll(const HoverScrollEvent& e) override;
    void onDoubleClick(const DoubleClickEvent& e) override;

  private:
    /// The number under local x: left of the slash is the beats, right of it the unit.
    MeterPart partAt(float x) const;

    EditorContext& ctx;
    std::function<std::optional<TimeSig>()> get;
    std::function<void(TimeSig)> set;
    HoverTooltip tip;
    MeterPart hovered = MeterPart::None;
    MeterPart pressed = MeterPart::None;
    std::optional<TimeSig> preview; // while a drag runs; committed on release
    TimeSig dragFrom;
    float dragUpPx = 0;
    bool typing = false;
};

} // namespace tessera
