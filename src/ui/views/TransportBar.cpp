#include "TransportBar.hpp"

#include "../../model/TempoMap.hpp"
#include "../editing/TrackActions.hpp"

#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ClipControlMenu.hpp"
#include "../editing/ExportMidi.hpp"
#include "../editing/KeyActions.hpp"
#include "../editing/ProjectFile.hpp"
#include "../editing/RecordActions.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/EditTools.hpp"
#include "../widgets/HoverTooltip.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/MeterField.hpp"
#include "../widgets/ToolButton.hpp"
#include "SlotDraw.hpp"
#include "TimelineDraw.hpp"

namespace tessera {

namespace {

/// The Roll menu's size choice for the full editor: Auto follows Rack's zoom, the rest are fixed sizes.
void appendEditorSizeItem(rack::ui::Menu* menu, TesseraModule* m) {
    auto name = [](float scale) { return scale == 0 ? std::string("Auto") : std::to_string(int(scale * 100)) + "%"; };
    menu->addChild(
        menus::submenu(icons::kFullSize, "Editor size", name(m->editor().uiScale), [m, name](rack::ui::Menu* sub) {
            for (float scale : {0.f, 0.75f, 1.f, 1.25f, 1.5f, 1.75f, 2.f})
                sub->addChild(menus::check(
                    name(scale), "", [m, scale] { return m->editor().uiScale == scale; },
                    [m, scale] { m->editor().uiScale = scale; }));
        }));
}

constexpr float kButton = 28;
constexpr float kGap = 4;
constexpr float kGroupGap = 14;
constexpr float kBpmPerPx = 0.25f;
constexpr float kFineFactor = 0.1f;

/// An empty widget used as a fixed-width slot in the bar's layout.
struct Spacer : rack::widget::Widget {
    explicit Spacer(float width) { box.size.x = width; }
};

/// Tempo readout you drag up or down to change. One undo step per drag.
class BpmField : public rack::widget::OpaqueWidget {
  public:
    explicit BpmField(EditorContext& ctx) : ctx(ctx), tip("Tempo: drag up or down (Shift: fine). Right-click for the tempo lane") {}

    void draw(const DrawArgs& args) override {
        const theme::Palette& c = theme::colors();
        TesseraModule* m = ctx.module();
        if (!m)
            return;
        NVGcolor bg = dragging ? c.line0 : hovered ? c.bg2 : nvgRGBAf(0, 0, 0, 0);
        draw::roundedRect(args.vg, rack::math::Rect(rack::math::Vec(), box.size), theme::metrics::kRadiusControl, bg);
        char text[24];
        // With a clock patched the tempo is the clock's ("EXT 120.3") and can't be dragged.
        // With the tempo lane playing it shows the tempo the lane makes; a drag still turns the knob under it.
        if (m->externalClock())
            snprintf(text, sizeof(text), "EXT %.1f", m->tempo());
        else if (m->tempoFromLane())
            snprintf(text, sizeof(text), "%.2f", m->tempo());
        else
            snprintf(text, sizeof(text), "%.2f", m->params[TesseraModule::BPM_PARAM].getValue());
        draw::TextStyle value{theme::fonts::mono(), 15, m->externalClock() ? c.accent : c.text0,
                              NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
        draw::text(args.vg, value, box.size.x - 34, box.size.y / 2, text);
        draw::TextStyle unit{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.text2,
                             NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        draw::text(args.vg, unit, box.size.x - 30, box.size.y / 2 + 1, "BPM");
    }
    void step() override {
        tip.step();
        OpaqueWidget::step();
    }
    void onEnter(const EnterEvent& e) override {
        hovered = true;
        tip.enter();
    }
    void onLeave(const LeaveEvent& e) override {
        hovered = false;
        tip.leave();
    }
    void onHover(const HoverEvent& e) override {
        OpaqueWidget::onHover(e);
        ctx.cursor = CursorShape::ResizeV;
    }
    void onButton(const ButtonEvent& e) override {
        if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_RIGHT) {
            e.consume(this);
            openMenu();
            return;
        }
        OpaqueWidget::onButton(e);
    }
    void onDragStart(const DragStartEvent& e) override {
        if (TesseraModule* m = ctx.module(); m && !m->externalClock()) {
            dragging = true;
            startValue = value = m->params[TesseraModule::BPM_PARAM].getValue();
        }
    }
    void onDragMove(const DragMoveEvent& e) override {
        TesseraModule* m = ctx.module();
        if (!dragging || !m)
            return;
        float dy = e.mouseDelta.y / getAbsoluteZoom();
        bool fine = APP->window->getMods() & GLFW_MOD_SHIFT;
        value -= dy * kBpmPerPx * (fine ? kFineFactor : 1.f);
        value = rack::math::clamp(value, float(Engine::kMinBpm), float(Engine::kMaxBpm));
        m->params[TesseraModule::BPM_PARAM].setValue(value);
    }
    void onDragEnd(const DragEndEvent& e) override {
        if (TesseraModule* m = ctx.module(); m && dragging)
            m->pushParamUndo(TesseraModule::BPM_PARAM, startValue, value, "Change tempo");
        dragging = false;
    }

  private:
    /// The right-click menu: the knob's own tempo, and the tempo lane.
    void openMenu() {
        TesseraModule* m = ctx.module();
        if (!m)
            return;
        EditorContext* c = &ctx;
        rack::ui::Menu* menu = menus::open();
        char knob[48];
        snprintf(knob, sizeof(knob), "TEMPO knob: %.2f BPM", double(m->params[TesseraModule::BPM_PARAM].getValue()));
        menu->addChild(menus::label(knob));
        const AutomationEnvelope* lane = tempoLane(m->song());
        menu->addChild(menus::item(lane ? "Show the tempo lane" : "Draw tempo changes (tempo lane)", "",
                                   [c] { trackActions::automateTempo(*c); }));
        if (lane)
            menu->addChild(menus::label(m->externalClock() ? "The clock sets the tempo: the lane waits"
                                        : lane->mute       ? "The tempo lane is muted"
                                                           : "The lane plays while the timeline plays"));
    }

    EditorContext& ctx;
    HoverTooltip tip;
    bool hovered = false;
    bool dragging = false;
    float startValue = 120;
    float value = 120;
};

/// What plays: the clips you launch, or the timeline. One switch, two halves; the lit half is what you hear (jade
/// while the transport runs). The same setting as PLAYS on the panel, so its undo, CV mapping and patches agree.
/// While clips launched over the timeline have taken tracks over, Timeline wears a return arrow, and a click on it
/// brings them all back (docs/DECISIONS.md §185).
class PlaysSwitch : public rack::widget::OpaqueWidget {
  public:
    static constexpr float kCaption = 40;
    static constexpr float kHalf = 70;
    static constexpr float kWidth = kCaption + 2 * kHalf + 4;

    explicit PlaysSwitch(EditorContext& ctx)
        : ctx(ctx), tip("What plays: the clips you launch, or the timeline (PLAYS on the panel). A clip launched "
                        "while the timeline plays takes only its own track over; Timeline then shows a return "
                        "arrow: click it to bring every track back to the timeline") {}

    void draw(const DrawArgs& args) override {
        TesseraModule* m = ctx.module();
        if (!m)
            return;
        const theme::Palette& c = theme::colors();
        NVGcontext* vg = args.vg;
        draw::TextStyle caption{theme::fonts::uiStrong(), theme::metrics::kPanelLabel, c.text2,
                                NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, theme::metrics::kPanelLabelSpacing};
        draw::text(vg, caption, 2, box.size.y / 2, "PLAYS");
        rack::math::Rect well(kCaption, 0, box.size.x - kCaption, box.size.y);
        draw::roundedRect(vg, well, theme::metrics::kRadiusControl + 1, theme::recessed(c, c.bg1, 0.25f));
        bool timeline = m->playMode() == PlayMode::Arranger;
        bool tracksAway = timeline && m->anyTrackOverridden();
        for (int i = 0; i < 2; i++) {
            bool on = (i == 1) == timeline;
            rack::math::Rect half(kCaption + 2 + i * kHalf, 2, kHalf, box.size.y - 4);
            if (on)
                draw::roundedRect(vg, half, theme::metrics::kRadiusControl, m->playing() ? c.play : c.bg2);
            NVGcolor fg = on ? (m->playing() ? c.ink : c.text0) : hovered == i ? c.text1 : c.text2;
            draw::TextStyle word{on ? theme::fonts::uiStrong() : theme::fonts::ui(), theme::metrics::kTextUi, fg,
                                 NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            const char* text = i == 0 ? "Clips" : "Timeline";
            float tw = draw::textWidth(vg, word, text);
            float x = half.pos.x + (half.size.x - tw - (on ? 12 : 0)) / 2;
            if (on && i == 1 && tracksAway) {
                // Tracks left the timeline for launched clips: a click brings them back.
                slotDraw::drawActionIcon(vg, NextAction::Timeline, rack::math::Vec(x + 4, half.getCenter().y), 9, fg);
                x += 12;
            } else if (on) {
                // A play triangle on the half that plays.
                float cy = half.getCenter().y;
                nvgBeginPath(vg);
                nvgMoveTo(vg, x, cy - 4);
                nvgLineTo(vg, x + 7, cy);
                nvgLineTo(vg, x, cy + 4);
                nvgClosePath(vg);
                nvgFillColor(vg, fg);
                nvgFill(vg);
                x += 12;
            }
            draw::text(vg, word, x, half.getCenter().y, text);
        }
    }
    void step() override {
        tip.step();
        OpaqueWidget::step();
    }
    void onHover(const HoverEvent& e) override {
        OpaqueWidget::onHover(e);
        hovered = halfAt(e.pos.x);
    }
    void onEnter(const EnterEvent& e) override { tip.enter(); }
    void onLeave(const LeaveEvent& e) override {
        hovered = -1;
        tip.leave();
    }
    void onButton(const ButtonEvent& e) override {
        if (e.button != GLFW_MOUSE_BUTTON_LEFT)
            return;
        e.consume(this);
        TesseraModule* m = ctx.module();
        int half = halfAt(e.pos.x);
        if (e.action != GLFW_PRESS || !m || half < 0)
            return;
        PlayMode mode = half == 1 ? PlayMode::Arranger : PlayMode::Launcher;
        if (mode != m->playMode())
            m->setPlayMode(mode);
        else if (mode == PlayMode::Arranger && m->anyTrackOverridden())
            m->backToArrangement();
    }

  private:
    int halfAt(float x) const {
        if (x < kCaption)
            return -1;
        return x < kCaption + 2 + kHalf ? 0 : 1;
    }

    EditorContext& ctx;
    HoverTooltip tip;
    int hovered = -1;
};

// Swing on the usual scale: 50% straight, about 66% the triplet feel, 75% the hardest (Swing.hpp).
constexpr int kSwingPicks[] = {50, 54, 58, 62, 66, 70, 75};

/// A swing amount (0..1) as the percent people know it.
int swingPercent(float swing) { return int(std::lround(50 + 25 * swing)); }

} // namespace

TransportBar::TransportBar(EditorContext& ctx, std::function<void()> onClose) : ctx(ctx) {
    auto options = [](Icon icon, const std::string& text, const std::string& tooltip,
                      std::function<void()> action = nullptr) {
        ToolButton::Options o;
        o.icon = icon;
        o.text = text;
        o.tooltip = tooltip;
        o.action = std::move(action);
        return o;
    };
    auto button = [](ToolButton::Options o, float width = kButton) {
        auto* b = new ToolButton(std::move(o));
        b->box.size = rack::math::Vec(width, kButton);
        return b;
    };
    EditorContext* c = &ctx;

    // The instance menu: file actions and the colour scheme.
    auto instance = options(Icon::None, "Roll",
                            "Open and save projects, export MIDI and DAWproject files, "
                            "choose the colour scheme and the editor size",
                            [c] {
                                TesseraModule* m = c->module();
                                if (!m)
                                    return;
                                rack::ui::Menu* menu = menus::open();
                                projectFile::appendFileMenu(
                                    menu, m, [c] { return c; }, [c](const std::string& text, bool) { c->toast(text); });
                                menu->addChild(menus::separator());
                                menu->addChild(
                                    menus::submenu(icons::kMidi, "Clip control",
                                                   clipControl::layoutName(m->clipControlSettings().layout),
                                                   [m](rack::ui::Menu* sub) { clipControlMenu::append(sub, m); }));
                                menu->addChild(
                                    menus::submenu(icons::kColour, "Colour scheme", "",
                                                   [](rack::ui::Menu* sub) { theme::appendSchemeMenu(sub); }));
                                appendEditorSizeItem(menu, m);
                            });
    instance.caret = true;
    nameButton = button(instance, nameWidth);
    left.push_back(nameButton);

    std::vector<ToolButton*> transportButtons = makeTransportButtons(ctx);
    for (size_t i = 0; i < transportButtons.size(); i++) {
        transportButtons[i]->box.size = rack::math::Vec(kButton, kButton);
        left.push_back(transportButtons[i]);
        if (i == 2) {
            // Record's settings (count-in, input quantize, new clip length, Capture) behind a caret, not only a
            // right-click.
            ToolButton::Options more;
            more.caret = true;
            more.tooltip = "Recording settings: count-in, snapping played notes, new clip length, MIDI input, Capture";
            more.action = [c] { recordActions::openMenu(*c); };
            left.push_back(button(more, 14));
        }
    }
    left.push_back(new Spacer(kGroupGap));
    auto* plays = new PlaysSwitch(ctx);
    plays->box.size = rack::math::Vec(PlaysSwitch::kWidth, kButton);
    left.push_back(plays);

    left.push_back(new Spacer(kGroupGap));
    positionSlot = new Spacer(104);
    left.push_back(positionSlot);
    left.push_back(new Spacer(kGroupGap));
    auto* bpm = new BpmField(ctx);
    bpm->box.size = rack::math::Vec(104, kButton);
    left.push_back(bpm);
    left.push_back(new Spacer(kGap));

    // The time signature: two numbers to drag, scroll or type, like the tempo beside it. No menu (DECISIONS §208).
    auto* meter = new MeterField(
        ctx,
        [c]() -> std::optional<TimeSig> {
            if (TesseraModule* m = c->module())
                return m->song().timeSig;
            return std::nullopt;
        },
        [c](TimeSig ts) {
            if (TesseraModule* mod = c->module())
                mod->perform(setSongField(mod->song(), &Song::timeSig, ts, "Set time signature to " + meterText(ts)));
        });
    meter->box.size = rack::math::Vec(56, kButton);
    left.push_back(meter);
    left.push_back(new Spacer(kGap));

    // Swing has its own chip: it is a separate idea from the time signature.
    auto swing = options(Icon::None, "Swing off", "Swing: how late the off-beats play", [c] {
        TesseraModule* m = c->module();
        if (!m)
            return;
        rack::ui::Menu* menu = menus::open();
        menu->addChild(menus::label("Swing"));
        menu->addChild(menus::hint("50% straight, 66% triplet feel, 75% hardest"));
        auto setSwing = [c](int percent) {
            percent = std::clamp(percent, 50, 75);
            TesseraModule* mod = c->module();
            if (!mod)
                return;
            const Song& song = mod->song();
            std::string name = percent > 50 ? "Set swing to " + std::to_string(percent) + "%" : "Swing off";
            auto edit = std::make_unique<CompoundCommand>(name);
            edit->add(setSongField(song, &Song::swing, float(percent - 50) / 25, name));
            if (song.swing <= 0 && percent > 50) {
                // Turning swing on picks the grid the song's notes need: 1/8s when none sit on an off-beat 1/16.
                std::vector<const Clip*> clips;
                for (const auto& [id, clip] : song.clips)
                    clips.push_back(&clip);
                edit->add(setSongField(song, &Song::swingStep, swingStepFor(clips), name));
            }
            if (!edit->empty())
                mod->perform(std::move(edit));
        };
        // Type any value from 50 to 75; the picks below are the common ones.
        menu->addChild(
            new MenuTextField(std::to_string(swingPercent(m->song().swing)), [setSwing](const std::string& t) {
                char* end = nullptr;
                long v = std::strtol(t.c_str(), &end, 10);
                if (end != t.c_str())
                    setSwing(int(v));
            }));
        int nowPercent = swingPercent(m->song().swing);
        for (int percent : kSwingPicks) {
            std::string label = percent == 50   ? "Off (50%)"
                                : percent == 66 ? "66% (triplet feel)"
                                                : std::to_string(percent) + "%";
            menu->addChild(menus::check(
                label, "", [nowPercent, percent] { return nowPercent == percent; },
                [setSwing, percent] { setSwing(percent); }));
        }
        Tick step = m->song().swingStep;
        menu->addChild(menus::submenu(
            icons::kSwing, "Swing grid", step == kPpq / 2 ? "1/8" : "1/16", [c, step](rack::ui::Menu* sub) {
                for (Tick s : {Tick(kPpq / 4), Tick(kPpq / 2)})
                    sub->addChild(menus::check(
                        s == kPpq / 2 ? "1/8" : "1/16", "", [step, s] { return step == s; },
                        [c, s] {
                            if (TesseraModule* mod = c->module())
                                mod->perform(setSongField(mod->song(), &Song::swingStep, s,
                                                          s == kPpq / 2 ? "Swing 1/8s" : "Swing 1/16s"));
                        }));
            }));
        menu->addChild(menus::toggle(
            icons::kSwing, "Show swing in the editor", "ticks on moved notes, swung grid",
            [c] { return c->module() && c->state().showSwing; }, [c](bool on) { c->state().showSwing = on; }));
    });
    swing.caret = true;
    swingButton = button(swing, 80);
    left.push_back(swingButton);

    // The song's key and the timeline's grid sit with the song's other settings, where they are easy to find. The
    // piano roll keeps its own grid, and its key chip shows the key of the clip being edited.
    left.push_back(new Spacer(kGap));
    auto key = options(Icon::None, "No key",
                       "The song's key: the piano roll, devices that follow the song key and playheads use it. A clip "
                       "can have its own (in the piano roll)",
                       [c] { keyActions::openKeyPicker(*c, std::nullopt, false); });
    key.caret = true;
    key.leftAligned = true;
    keyButton = button(key, 80);
    left.push_back(keyButton);
    left.push_back(new Spacer(kGroupGap));
    auto snap = options(Icon::None, "Snap Adaptive",
                        "The timeline's grid: where clips, the loop and lane points land. The notes have their own. "
                        "Alt bypasses it while dragging",
                        [c] { openSnapMenu(c, Pane::Top); });
    snap.caret = true;
    snap.leftAligned = true;
    snapButton = button(snap, 110);
    left.push_back(snapButton);

    right.push_back(button(options(Icon::Close, "", withShortcut("Close editor", Action::Close), onClose)));

    auto inspector = options(Icon::Inspector, "", withShortcut("Inspector", Action::ToggleInspector),
                             [c] { c->state().inspectorOpen = !c->state().inspectorOpen; });
    inspector.active = [c] { return c->module() && c->state().inspectorOpen; };
    right.push_back(button(inspector));

    // A small on/off icon: whether to follow is often toggled, how (page or scroll) is set once in View.
    auto follow = options(Icon::Follow, "", withShortcut("Follow the playhead (page or scroll: View in the notes)",
                                                         Action::ToggleFollow),
                          [this, c] {
                              FollowMode& f = c->state().follow;
                              if (f != FollowMode::Off) {
                                  lastFollow = f;
                                  f = FollowMode::Off;
                              } else {
                                  f = lastFollow;
                              }
                          });
    follow.active = [c] { return c->module() && c->state().follow != FollowMode::Off; };
    followButton = button(follow);
    right.push_back(followButton);
    right.push_back(new Spacer(kGroupGap));

    auto redo = options(Icon::Redo, "", withShortcut("Redo", Action::Redo), [] { APP->history->redo(); });
    redo.enabled = [] { return APP->history->canRedo(); };
    ToolButton* redoButton = button(redo);
    right.push_back(redoButton);
    auto undo = options(Icon::Undo, "", withShortcut("Undo", Action::Undo), [] { APP->history->undo(); });
    undo.enabled = [] { return APP->history->canUndo(); };
    ToolButton* undoButton = button(undo);
    right.push_back(undoButton);
    // What gives way first when the window is narrow. Undo and redo stay on Ctrl/Cmd+Z.
    collapsible = {undoButton, redoButton, snapButton, keyButton};

    for (rack::widget::Widget* w : left)
        addChild(w);
    for (rack::widget::Widget* w : right)
        addChild(w);
}

void TransportBar::layout() {
    auto needed = [this] {
        float w = 12 + 8 + kGroupGap;
        for (const std::vector<rack::widget::Widget*>* group : {&left, &right})
            for (rack::widget::Widget* item : *group)
                if (item->visible)
                    w += item->box.size.x + kGap;
        return w;
    };
    for (rack::widget::Widget* item : collapsible)
        item->visible = true;
    for (rack::widget::Widget* item : collapsible)
        if (needed() > box.size.x)
            item->visible = false;

    float y = (box.size.y - kButton) / 2;
    float x = 12;
    for (rack::widget::Widget* w : left) {
        if (!w->visible)
            continue;
        w->box.pos = rack::math::Vec(x, y);
        x += w->box.size.x + kGap;
    }
    float r = box.size.x - 8;
    for (rack::widget::Widget* w : right) {
        if (!w->visible)
            continue;
        r -= w->box.size.x;
        w->box.pos = rack::math::Vec(r, y);
        r -= kGap;
    }
}

void TransportBar::step() {
    // Buttons whose text follows state: time signature, follow mode and the top view.
    if (TesseraModule* m = ctx.module()) {
        nameButton->setText(m->instanceName());
        draw::TextStyle chip{theme::fonts::uiStrong(), theme::metrics::kTextUi, nvgRGB(0, 0, 0), NVG_ALIGN_LEFT};
        auto fit = [&chip](ToolButton* b, const std::string& text) {
            b->setText(text);
            b->box.size.x = draw::textWidth(APP->window->vg, chip, text) + 25;
        };
        float swing = m->song().swing;
        fit(swingButton, swing <= 0.005f ? "Swing off"
                                         : "Swing " + std::to_string(swingPercent(swing)) + "%" +
                                               (m->song().swingStep == kPpq / 2 ? " 1/8" : ""));
        std::string key = keyActions::keyLabel(m->song(), m->song().scale);
        fit(keyButton, key == "No key" ? key : "Key " + key);
        fit(snapButton, "Snap " + snapLabel(ctx.state().songSnap));
    }
    layout();
    Widget::step();
}

void TransportBar::draw(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, box.size.y - 1, box.size.x, 1);
    nvgFillColor(vg, c.line1);
    nvgFill(vg);

    if (TesseraModule* m = ctx.module()) {
        rack::math::Rect slot = positionSlot->box;
        draw::roundedRect(vg, slot.grow(rack::math::Vec(0, -2)), theme::metrics::kRadiusControl, c.bg0);
        draw::TextStyle pos{theme::fonts::mono(), 15, m->playing() ? c.text0 : c.text1,
                            NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, pos, slot.getCenter().x, box.size.y / 2,
                   timeline::positionText(m->playheadTicks(), m->song().meter()));
    }
    Widget::draw(args);
}

} // namespace tessera
