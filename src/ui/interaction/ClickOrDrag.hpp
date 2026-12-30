#pragma once

#include "Gesture.hpp"

#include <cmath>
#include <functional>
#include <memory>

namespace tessera {

/// Runs `inner` once the pointer really moves; a press and release in place runs `onClick` instead.
/// Lets a press on a note or track start a move right away while a plain click still just selects.
class ClickOrDrag : public DragGesture {
  public:
    static constexpr double kSlopPx = 3;

    ClickOrDrag(std::unique_ptr<DragGesture> inner, rack::math::Vec press, std::function<void()> onClick)
        : inner(std::move(inner)), press(press), onClick(std::move(onClick)) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        if (!moved && pos.minus(press).norm() > kSlopPx)
            moved = true;
        if (moved)
            inner->update(pos, mods);
    }
    void commit() override {
        if (moved) {
            inner->commit();
        } else {
            inner->cancel();
            if (onClick)
                onClick();
        }
    }
    void cancel() override { inner->cancel(); }
    std::string readout() const override { return moved ? inner->readout() : ""; }
    CursorShape cursor() const override { return inner->cursor(); }
    void drawOverlay(NVGcontext* vg) override {
        if (moved)
            inner->drawOverlay(vg);
    }
    bool autoScrollX() const override { return moved && inner->autoScrollX(); }
    bool autoScrollY() const override { return moved && inner->autoScrollY(); }

  private:
    std::unique_ptr<DragGesture> inner;
    rack::math::Vec press;
    std::function<void()> onClick;
    bool moved = false;
};

/// A press where a sideways drag and an up-or-down drag mean different things: on a curve's line, sideways picks a
/// part of time and up or down shapes the line. The first few px decide; a press that never moves is a click.
class DragEitherWay : public DragGesture {
  public:
    DragEitherWay(std::unique_ptr<DragGesture> sideways, std::unique_ptr<DragGesture> upDown, rack::math::Vec press,
                  std::function<void()> onClick)
        : sideways(std::move(sideways)), upDown(std::move(upDown)), press(press), onClick(std::move(onClick)) {}

    void update(rack::math::Vec pos, Modifiers mods) override {
        rack::math::Vec d = pos.minus(press);
        if (!chosen && d.norm() > ClickOrDrag::kSlopPx)
            chosen = std::fabs(d.x) >= std::fabs(d.y) ? sideways.get() : upDown.get();
        if (chosen)
            chosen->update(pos, mods);
    }
    void commit() override {
        if (chosen)
            chosen->commit();
        else {
            cancel();
            if (onClick)
                onClick();
        }
    }
    void cancel() override {
        if (chosen) {
            chosen->cancel();
            return;
        }
        sideways->cancel();
        upDown->cancel();
    }
    std::string readout() const override { return chosen ? chosen->readout() : ""; }
    CursorShape cursor() const override { return chosen ? chosen->cursor() : CursorShape::Arrow; }
    void drawOverlay(NVGcontext* vg) override {
        if (chosen)
            chosen->drawOverlay(vg);
    }
    bool autoScrollX() const override { return chosen && chosen->autoScrollX(); }
    bool autoScrollY() const override { return chosen && chosen->autoScrollY(); }

  private:
    std::unique_ptr<DragGesture> sideways, upDown;
    DragGesture* chosen = nullptr;
    rack::math::Vec press;
    std::function<void()> onClick;
};

} // namespace tessera
