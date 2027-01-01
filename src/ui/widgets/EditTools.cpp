#include "EditTools.hpp"

#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/RecordActions.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../interaction/Snap.hpp"
#include "Draw.hpp"
#include "Icons.hpp"
#include "MenuTextField.hpp"
#include "Menus.hpp"

namespace tessera {

namespace {

struct ToolInfo {
    Icon icon;
    const char* name;
    Action action;
};

ToolInfo toolInfo(Tool tool) {
    switch (tool) {
    case Tool::Pointer:
        return {Icon::Pointer, "Pointer", Action::ToolPointer};
    case Tool::Draw:
        return {Icon::Pencil, "Draw", Action::ToolDraw};
    case Tool::Paint:
        return {Icon::Brush, "Paint", Action::ToolPaint};
    case Tool::Erase:
        return {Icon::Eraser, "Erase (deletes the selection when there is one)", Action::ToolErase};
    case Tool::Slice:
        return {Icon::Scissors, "Slice", Action::ToolSlice};
    case Tool::Mute:
        return {Icon::MuteNote, "Mute", Action::ToolMute};
    case Tool::Velocity:
    default:
        return {Icon::Velocity, "Velocity", Action::ToolVelocity};
    }
}

/// The tool's name as a menu item says it (the button tooltip may add a hint).
const char* toolName(Tool tool) {
    switch (tool) {
    case Tool::Pointer:
        return "Select";
    case Tool::Draw:
        return "Draw";
    case Tool::Paint:
        return "Paint";
    case Tool::Erase:
        return "Erase";
    case Tool::Slice:
        return "Slice";
    case Tool::Mute:
        return "Mute";
    case Tool::Velocity:
    default:
        return "Velocity";
    }
}

} // namespace

ToolSwitch makeToolSwitch(EditorContext& ctx, const std::vector<Tool>& menuTools,
                          std::function<void(rack::ui::Menu*)> extras, std::function<Icon()> extraIcon,
                          std::function<Tool(Tool)> acting, std::function<bool()> deleteSelection) {
    return makeToolSwitchOf(ctx, {Tool::Pointer, Tool::Draw}, menuTools, std::move(extras), std::move(extraIcon),
                            std::move(acting), std::move(deleteSelection));
}

ToolSwitch makeToolSwitchOf(EditorContext& ctx, const std::vector<Tool>& buttons, const std::vector<Tool>& menuTools,
                            std::function<void(rack::ui::Menu*)> extras, std::function<Icon()> extraIcon,
                            std::function<Tool(Tool)> acting, std::function<bool()> deleteSelection) {
    EditorContext* c = &ctx;
    std::vector<ToolButton*> pair = makeToolButtons(ctx, buttons, 18, nullptr, acting);
    auto picked = [c, menuTools, extraIcon, acting] {
        if (extraIcon) {
            Icon icon = extraIcon();
            if (icon != Icon::None)
                return icon;
        }
        if (!c->module())
            return Icon::None;
        Tool tool = acting ? acting(c->state().tool) : c->state().tool;
        for (Tool t : menuTools)
            if (t == tool)
                return toolInfo(t).icon;
        return Icon::None;
    };
    ToolButton::Options o;
    o.caret = true;
    o.tooltip = "More tools";
    o.dynamicIcon = picked;
    o.active = [picked] { return picked() != Icon::None; };
    o.action = [c, menuTools, extras, deleteSelection] {
        rack::ui::Menu* menu = menus::open();
        menu->addChild(menus::label("Tools"));
        for (Tool t : menuTools)
            menu->addChild(menus::check(
                toolName(t), shortcutLabel(toolInfo(t).action), [c, t] { return c->module() && c->state().tool == t; },
                [c, t, deleteSelection] {
                    // As the Erase button did: with a selection, Erase deletes it and the tool stays.
                    if (t == Tool::Erase && deleteSelection && deleteSelection())
                        return;
                    c->state().tool = t;
                }));
        if (extras)
            extras(menu);
    };
    return {pair[0], pair[1], new ToolButton(o)};
}

/// The snap grid's choices, for the Snap chip's menu or the narrow header's "⋯".
void appendSnapItems(rack::ui::Menu* menu, EditorContext* c, Pane pane) {
    auto set = [c, pane](std::function<void(SnapSetting&)> change) {
        return [c, pane, change] {
            if (c->module())
                change(c->state().snapOf(pane));
        };
    };
    auto snap = [c, pane]() -> const SnapSetting& { return c->state().snapOf(pane); };
    menu->addChild(menus::check(
        "Off", shortcutLabel(Action::SnapToggle), [snap] { return !snap().enabled; },
        set([](SnapSetting& s) { s.enabled = !s.enabled; })));
    menu->addChild(menus::check(
        "Adaptive", "", [snap] { return snap().enabled && snap().adaptive; }, set([](SnapSetting& s) {
            s.enabled = true;
            s.adaptive = true;
        })));
    for (int d = 0; d <= int(GridDivision::SixtyFourth); d++) {
        GridDivision division = GridDivision(d);
        menu->addChild(menus::check(
            divisionLabel(division, GridFeel::Straight), "",
            [snap, division] { return snap().enabled && !snap().adaptive && snap().division == division; },
            set([division](SnapSetting& s) {
                s.enabled = true;
                s.adaptive = false;
                s.division = division;
            })));
    }
    menu->addChild(menus::separator());
    // A tuplet fits that many steps in the time of the power of two below it: 1/16 with 7 is seven a beat.
    auto tupletOn = [snap] { return snap().feel == GridFeel::Triplet || snap().feel == GridFeel::Tuplet; };
    std::string tupletNow = snap().feel == GridFeel::Triplet  ? "3:2"
                            : snap().feel == GridFeel::Tuplet ? tupletLabel(snap().tuplet)
                                                              : "";
    menu->addChild(
        menus::submenu(icons::kQuantize, "Tuplet", tupletNow, [c, pane, set, snap, tupletOn](rack::ui::Menu* sub) {
            sub->addChild(menus::hint("Steps in the time of fewer straight ones"));
            sub->addChild(menus::check(
                "Off", "", [tupletOn] { return !tupletOn(); }, set([](SnapSetting& s) {
                    if (s.feel != GridFeel::Dotted)
                        s.feel = GridFeel::Straight;
                })));
            sub->addChild(menus::check(
                "3 (triplet, 3:2)", shortcutLabel(Action::GridTriplet),
                [snap] { return snap().feel == GridFeel::Triplet; },
                set([](SnapSetting& s) { s.feel = GridFeel::Triplet; })));
            static const std::pair<int, const char*> kTuplets[] = {
                {5, "5 (quintuplet, 5:4)"}, {6, "6 (sextuplet, 6:4)"}, {7, "7 (septuplet, 7:4)"}, {9, "9 (9:8)"},
                {11, "11 (11:8)"},          {13, "13 (13:8)"}};
            for (const auto& [n, name] : kTuplets)
                sub->addChild(menus::check(
                    name, "", [snap, n = n] { return snap().feel == GridFeel::Tuplet && snap().tuplet == n; },
                    set([n = n](SnapSetting& s) {
                        s.feel = GridFeel::Tuplet;
                        s.tuplet = n;
                    })));
            sub->addChild(menus::separator());
            sub->addChild(menus::label("Any number, 3 to 32"));
            std::string typed = snap().feel == GridFeel::Tuplet ? std::to_string(snap().tuplet) : "";
            sub->addChild(new MenuTextField(typed, [c, pane](const std::string& text) {
                int n = std::atoi(text.c_str());
                if (!c->module() || n < kMinTuplet || n > kMaxTuplet)
                    return;
                SnapSetting& s = c->state().snapOf(pane);
                if (n == 3) {
                    s.feel = GridFeel::Triplet;
                } else if (validTuplet(n)) {
                    s.feel = GridFeel::Tuplet;
                    s.tuplet = n;
                } else {
                    s.feel = GridFeel::Straight; // 4, 8, 16 or 32 in the time of half as many is a straight grid
                }
            }));
        }));
    menu->addChild(menus::check(
        "Dotted", "", [snap] { return snap().feel == GridFeel::Dotted; },
        set([](SnapSetting& s) { s.feel = s.feel == GridFeel::Dotted ? GridFeel::Straight : GridFeel::Dotted; })));
    // Clips always stick to other clips' edges, markers and the loop, so only the notes have this switch.
    if (pane != Pane::Top)
        menu->addChild(menus::check(
            "Snap to other notes", "", [snap] { return snap().events; },
            set([](SnapSetting& s) { s.events = !s.events; })));
}

void openSnapMenu(EditorContext* c, Pane pane) {
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(pane == Pane::Top ? "Snap (the song pane)" : "Snap"));
    appendSnapItems(menu, c, pane);
}

float toolSwitchCaretWidth(const ToolSwitch& s, float size) { return s.more->isShowingIcon() ? size + 8 : 13; }

std::vector<ToolButton*> makeToolButtons(EditorContext& ctx, const std::vector<Tool>& tools, float size,
                                         std::function<bool()> deleteSelection, std::function<Tool(Tool)> acting) {
    EditorContext* c = &ctx;
    std::vector<ToolButton*> out;
    for (Tool tool : tools) {
        ToolInfo info = toolInfo(tool);
        ToolButton::Options o;
        o.icon = info.icon;
        o.tooltip = withShortcut(info.name, info.action);
        o.action = [c, tool, deleteSelection] {
            if (!c->module())
                return;
            if (tool == Tool::Erase && deleteSelection && deleteSelection())
                return;
            c->state().tool = tool;
        };
        o.active = [c, tool, acting] {
            if (!c->module())
                return false;
            Tool chosen = c->state().tool;
            return (acting ? acting(chosen) : chosen) == tool;
        };
        auto* b = new ToolButton(o);
        b->box.size = rack::math::Vec(size, size);
        out.push_back(b);
    }
    return out;
}

float fitToolbar(const std::vector<ToolbarItem>& items, float right, float limit, float y, float height,
                 const std::function<void(rack::widget::Widget*, rack::math::Rect)>& place) {
    std::vector<bool> shown(items.size(), true);
    float need = 0;
    for (const ToolbarItem& it : items)
        need += it.width + it.gap;
    while (right - need < limit) {
        int drop = -1;
        for (int i = int(items.size()) - 1; i >= 0; i--)
            if (shown[size_t(i)] && (drop < 0 || items[size_t(i)].keep < items[size_t(drop)].keep))
                drop = i;
        if (drop < 0)
            break;
        shown[size_t(drop)] = false;
        need -= items[size_t(drop)].width + items[size_t(drop)].gap;
    }
    float x = right, left = right;
    for (size_t i = 0; i < items.size(); i++) {
        const ToolbarItem& it = items[i];
        it.widget->visible = shown[i];
        if (!shown[i])
            continue;
        x -= it.width;
        rack::math::Rect r(x, y, it.width, height);
        if (place)
            place(it.widget, r);
        else
            it.widget->box = r;
        left = x;
        x -= it.gap;
    }
    return left;
}

std::pair<ToolButton*, ToolButton*> makeDrumViewSwitch(EditorContext& ctx) {
    EditorContext* c = &ctx;
    ToolButton::Options lanes;
    lanes.paths = icons::kStepRows;
    lanes.tooltip = withShortcut("Drum lanes: one row per lane, every step a cell", Action::ToggleDrumView);
    lanes.action = [c] { c->state().drumLanes = true; };
    lanes.active = [c] { return c->module() && c->state().drumLanes; };
    lanes.filled = true;
    ToolButton::Options keys;
    keys.paths = icons::kPianoKeys;
    keys.tooltip = withShortcut("The piano keys: every note, drawn as a plain note", Action::ToggleDrumView);
    keys.action = [c] { c->state().drumLanes = false; };
    keys.active = [c] { return c->module() && !c->state().drumLanes; };
    keys.filled = true;
    return {new ToolButton(lanes), new ToolButton(keys)};
}

void placeDrumViewSwitch(std::pair<ToolButton*, ToolButton*> buttons, rack::math::Rect r) {
    float half = (r.size.x - 2) / 2;
    buttons.first->box = rack::math::Rect(r.pos, rack::math::Vec(half, r.size.y));
    buttons.second->box = rack::math::Rect(r.pos.x + half + 2, r.pos.y, half, r.size.y);
}

std::vector<ToolButton*> makeTransportButtons(EditorContext& ctx) {
    EditorContext* c = &ctx;
    auto options = [](Icon icon, const std::string& tooltip, std::function<void()> action) {
        ToolButton::Options o;
        o.icon = icon;
        o.tooltip = tooltip;
        o.action = std::move(action);
        return o;
    };
    std::vector<ToolButton*> out;
    auto play = options(Icon::Play, withShortcut("Play", Action::PlayStop),
                        [c] { c->module()->requestTransport(kRequestPlay); });
    play.active = [c] { return c->module() && c->module()->playing(); };
    play.activeColor = &theme::Palette::play;
    out.push_back(new ToolButton(play));

    // Stop while playing stops; stop while stopped returns to the start.
    out.push_back(new ToolButton(options(Icon::Stop, withShortcut("Stop (again: back to the start)", Action::Stop), [c] {
        c->module()->requestTransport(c->module()->playing() ? kRequestStop : kRequestReset);
    })));

    auto record = options(
        Icon::Record,
        withShortcut("Record armed tracks. Right-click: count-in, quantize, capture, MIDI input", Action::Record),
        [c] { c->module()->toggleRecord(); });
    // Lit while recording, blinking through the count-in.
    record.active = [c] {
        TesseraModule* m = c->module();
        return m && (m->recording() || (m->countingIn() && std::fmod(EditorContext::now(), 0.5) < 0.25));
    };
    record.rightClick = [c] { recordActions::openMenu(*c); };
    record.activeColor = &theme::Palette::record;
    out.push_back(new ToolButton(record));

    auto loop = options(Icon::Loop, withShortcut("Loop", Action::ToggleLoop), [c] {
        TesseraModule* m = c->module();
        bool on = !m->loopEnabled();
        m->setParamWithUndo(TesseraModule::LOOP_PARAM, on ? 1.f : 0.f, on ? "Loop on" : "Loop off");
    });
    loop.active = [c] { return c->module() && c->module()->loopEnabled(); };
    out.push_back(new ToolButton(loop));
    return out;
}

ToolButton* makeClipChip(EditorContext& ctx, std::function<TrackId()> track, std::function<ClipId()> clip) {
    EditorContext* c = &ctx;
    ToolButton::Options o;
    o.caret = true;
    o.tooltip = "Clip: rename, length, loop, save or export";
    o.swatch = [c, clip] {
        const Track* t = c->module() ? c->module()->song().findTrack(c->state().selectedTrack) : nullptr;
        const Clip* shown = t ? c->module()->song().findClip(clip()) : nullptr;
        return !t ? nvgRGBAf(0, 0, 0, 0) : theme::track(shown ? shown->shownColor(t->color) : t->color);
    };
    o.action = [c, track, clip] { clipActions::openChipMenu(*c, track(), clip()); };
    return new ToolButton(o);
}

void placeClipChip(EditorContext& ctx, ToolButton* chip, ClipId clip, float paneWidth) {
    constexpr float kMaxWidth = 280;
    std::string text = clipActions::chipText(ctx, clip);
    chip->setText(text);
    float width = kMaxWidth;
    if (rack::window::Window* w = APP->window) {
        draw::TextStyle style{theme::fonts::uiStrong(), theme::metrics::kTextUi, theme::colors().text0,
                              NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        width = draw::textWidth(w->vg, style, text) + 21 + 18; // the swatch on the left, the caret on the right
    }
    float room = std::max(60.f, paneWidth * 0.4f);
    float header = theme::metrics::kPaneHeader;
    chip->box = rack::math::Rect(6, 3, std::min({width, kMaxWidth, room}), header - 6);
}

namespace {

/// Shows Restore while its pane is maximized.
class MaximizeButton : public ToolButton {
  public:
    MaximizeButton(EditorContext& ctx, Options o) : ToolButton(std::move(o)), ctx(ctx) {}
    void step() override {
        setIcon(ctx.module() && ctx.state().maximized ? Icon::Restore : Icon::Maximize);
        ToolButton::step();
    }

  private:
    EditorContext& ctx;
};

} // namespace

ToolButton* makeMaximizeButton(EditorContext& ctx, Pane pane) {
    EditorContext* c = &ctx;
    ToolButton::Options o;
    o.icon = Icon::Maximize;
    o.tooltip = withShortcut(pane == Pane::Top ? "Maximize the song, or restore both panes"
                                               : "Maximize this pane, or restore both panes",
                             Action::MaximizePane);
    o.action = [c, pane] {
        EditorState& v = c->state();
        if (v.maximized)
            v.maximized.reset();
        else
            v.maximized = pane;
        v.focus = pane;
    };
    o.active = [c] { return c->module() && c->state().maximized.has_value(); };
    auto* b = new MaximizeButton(ctx, o);
    b->box.size = rack::math::Vec(kMaximizeButton, kMaximizeButton);
    return b;
}

} // namespace tessera
