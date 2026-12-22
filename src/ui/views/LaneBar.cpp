#include "LaneBar.hpp"

#include "../../model/Automation.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ClipAutomationActions.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/TrackActions.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/ToolButton.hpp"
#include "AutomationEditor.hpp"
#include "PianoRoll.hpp"

#include <algorithm>
#include <cmath>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kEdge = 4;    // around the buttons
constexpr float kChipPad = 7; // either side of a chip's words
constexpr float kRing = 11;   // the "where it is now" ring of a control's chip
constexpr float kDot = 7; // room for the dot of a control this clip moves, kept free so nothing shifts when it appears
constexpr float kMaxName = 110; // a longer name is cut
constexpr float kChipGap = 2;
constexpr float kDividerGap = 9;

constexpr const char* kRecordTip = "Record automation into this clip";

/// The lower-lane text style of a chip.
draw::TextStyle chipText(NVGcolor color) {
    return {theme::fonts::ui(), theme::metrics::kTextUi, color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
}

} // namespace

LaneBar::LaneBar(EditorContext& ctx, PianoRollView& owner, std::function<void()> openMore) : ctx(ctx), owner(owner) {
    EditorContext* c = &ctx;
    PianoRollView* roll = &owner;
    auto button = [this](const char* paths, std::string tooltip, std::function<void()> action,
                         std::function<bool()> active = nullptr) {
        ToolButton::Options o;
        o.paths = paths;
        o.tooltip = std::move(tooltip);
        o.action = std::move(action);
        o.active = std::move(active);
        auto* b = new ToolButton(o);
        addChild(b);
        return b;
    };
    valuesButton = button(
        icons::kNoteValues, "Note values and note curves",
        [c] {
            AutomationEditor::keepShape(*c);
            c->state().lowerLane = 0;
            c->state().clipLaneFocus = false;
        },
        [c] { return c->state().lowerLane == 0; });
    automationButton = button(
        icons::kAutomation, withShortcut("Clip automation", Action::ToggleClipAutomation),
        [c] { clipAutomation::show(*c); }, [this] { return automation(); });
    knobButton = button(icons::kTurnKnob, "Map a knob: touch it in the rack", [c, roll] {
        if (TesseraModule* m = c->module())
            m->startLearnForClip(roll->source.track);
    });
    midiButton = button(icons::kMidi, "Add MIDI control", [this] { openMidiMenu(); });
    jackButton = button(icons::kJack, "Add AUTO output", [this] { addJackLane(); });
    moreButton = button(icons::kMore, "More lanes", std::move(openMore));
    ToolButton::Options record;
    record.paths = icons::kRecord;
    record.activeColor = &theme::Palette::record;
    record.tooltip = kRecordTip;
    record.action = [c, roll] { clipAutomation::toggleRecord(*c, roll->source.track, roll->source.clip); };
    record.active = [c] {
        TesseraModule* m = c->module();
        return m && (m->recording() || m->countingIn());
    };
    record.enabled = [c, roll] {
        return clipAutomation::recordProblem(*c, roll->source.track, roll->source.clip).empty();
    };
    recordButton = new ToolButton(record);
    addChild(recordButton);
}

bool LaneBar::automation() const { return ctx.state().lowerLane == kClipAutomationLane; }

std::vector<LaneBar::Chip> LaneBar::noteChips() const {
    std::vector<Chip> out;
    for (NoteLane lane : owner.lowerNoteLanes()) {
        Chip chip;
        chip.lane = lane;
        chip.name = chip.tooltip = owner.lowerLaneName(lane);
        if (curveSlotOf(lane) >= 0)
            chip.tooltip += ": double-click to rename. Right-click for settings";
        out.push_back(std::move(chip));
    }
    return out;
}

std::vector<LaneBar::Chip> LaneBar::controlChips() const {
    std::vector<Chip> out;
    for (ClipControl& control : clipAutomation::controls(ctx, owner.source.track, owner.source.clip)) {
        Chip chip;
        chip.name = shortLaneName(control.like.name);
        chip.tooltip = control.like.name + (control.curved ? ": automated in this clip. Right-click for settings"
                                                           : ": not automated in this clip");
        chip.now = clipAutomation::valueNow(ctx, owner.source.track, control.like);
        chip.control = std::move(control);
        out.push_back(std::move(chip));
    }
    return out;
}

bool LaneBar::isShown(const Chip& chip) const {
    const EditorState& state = ctx.state();
    if (automation())
        return state.pendingLane && sameTarget(state.pendingLane->lane, chip.control.like);
    return state.lowerLane == 0 && state.noteLane == chip.lane;
}

void LaneBar::step() {
    Widget::step();
    tip.step();
    chips.clear();
    dividers.clear();
    if (!visible || !ctx.module())
        return;
    NVGcontext* vg = APP->window->vg;
    float size = box.size.y - 2 * kEdge;
    float x = kEdge, right = box.size.x - kEdge;
    auto place = [&](ToolButton* b) {
        b->box = Rect(x, kEdge, size, size);
        x += size + kChipGap;
    };
    place(valuesButton);
    place(automationButton);
    x += kDividerGap / 2;
    dividers.push_back(x - kChipGap / 2);
    x += kDividerGap / 2;

    bool adding = automation();
    knobButton->visible = midiButton->visible = jackButton->visible = recordButton->visible = adding;
    if (adding) {
        recordButton->box = Rect(right - size, kEdge, size, size);
        std::string problem = clipAutomation::recordProblem(ctx, owner.source.track, owner.source.clip);
        recordButton->setTooltip(problem.empty() ? kRecordTip : problem);
        right -= size + kDividerGap;
    }
    float after = (adding ? 4 * (size + kChipGap) + kDividerGap : size + kChipGap);

    // The chips from the left while they fit; the one shown always has a place, at the end if need be.
    std::vector<Chip> all = adding ? controlChips() : noteChips();
    float limit = right - after;
    draw::TextStyle style = chipText(theme::colors().text1);
    auto widthOf = [&](Chip& chip) {
        chip.name = draw::ellipsize(vg, style, chip.name, kMaxName);
        float extra = adding ? kRing + 4 + kDot : 0;
        return draw::textWidth(vg, style, chip.name) + 2 * kChipPad + extra;
    };
    auto shown = std::find_if(all.begin(), all.end(), [&](const Chip& c) { return isShown(c); });
    float shownWidth = shown != all.end() ? widthOf(*shown) + kChipGap : 0;
    bool shownPlaced = shown == all.end();
    for (auto it = all.begin(); it != all.end(); ++it) {
        float w = widthOf(*it);
        float keep = shownPlaced || it == shown ? 0 : shownWidth;
        if (x + w + keep > limit) {
            if (shownPlaced)
                break;
            if (it != shown)
                continue;
        }
        it->box = Rect(x, kEdge, std::max(0.f, std::min(w, limit - x)), size);
        x += w + kChipGap;
        shownPlaced |= it == shown;
        chips.push_back(*it);
    }
    if (adding) {
        x += kDividerGap / 2;
        dividers.push_back(x - kChipGap / 2);
        x += kDividerGap / 2;
        place(knobButton);
        place(midiButton);
        place(jackButton);
    }
    place(moreButton);
    if (hovered >= int(chips.size()))
        hovered = -1;
}

void LaneBar::draw(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, 1);
    for (float x : dividers)
        nvgRect(vg, x, kEdge + 2, 1, box.size.y - 2 * kEdge - 4);
    nvgFillColor(vg, c.line1);
    nvgFill(vg);
    for (size_t i = 0; i < chips.size(); i++) {
        const Chip& chip = chips[i];
        bool shown = isShown(chip), hot = int(i) == hovered;
        if (shown || hot)
            draw::roundedRect(vg, chip.box, theme::metrics::kRadiusItem, shown ? nvgTransRGBAf(c.accent, 0.3f) : c.bg2);
        float x = chip.box.pos.x + kChipPad, y = chip.box.getCenter().y;
        if (automation()) {
            draw::valueRing(vg, Vec(x + kRing / 2, y), kRing, chip.now, c.line1,
                            chip.control.curved ? c.accent : c.text2);
            x += kRing + 4;
        }
        draw::text(vg, chipText(shown || chip.control.curved ? c.text0 : c.text1), x, y, chip.name);
        if (chip.control.curved) {
            nvgBeginPath(vg);
            nvgCircle(vg, chip.box.getRight() - kChipPad + 1, y, 2);
            nvgFillColor(vg, c.accent);
            nvgFill(vg);
        }
    }
    OpaqueWidget::draw(args);
}

int LaneBar::chipAt(Vec pos) const {
    for (size_t i = 0; i < chips.size(); i++)
        if (chips[i].box.contains(pos))
            return int(i);
    return -1;
}

void LaneBar::pick(const Chip& chip) {
    if (automation()) {
        clipAutomation::showControl(ctx, chip.control);
        return;
    }
    AutomationEditor::keepShape(ctx);
    owner.curveLaneFocus = true; // a curve picked down here gets its tools down here
    noteCurveActions::showLane(ctx, chip.lane);
}

void LaneBar::openChipMenu(const Chip& chip) {
    if (!automation()) {
        int slot = curveSlotOf(chip.lane);
        if (slot < 0)
            return;
        pick(chip);
        trackActions::appendNoteCurveItems(menus::open(), ctx, owner.source.track, slot);
        return;
    }
    clipAutomation::showControl(ctx, chip.control);
    AutomationId lane = clipAutomation::prepareLane(ctx, owner.source.track, owner.source.clip);
    if (lane.valid())
        AutomationEditor::appendLaneMenu(menus::open(), ctx, LaneOwner::ofClip(owner.source.clip), lane,
                                         owner.snapStep());
}

void LaneBar::openMidiMenu() {
    EditorContext* c = &ctx;
    TrackId track = owner.source.track;
    ClipId clip = owner.source.clip;
    trackActions::appendMidiLaneItems(menus::open(), *c, track, LaneOwner::ofClip(clip));
}

void LaneBar::addJackLane() {
    TesseraModule* m = ctx.module();
    if (!m || !m->song().findClip(owner.source.clip))
        return;
    int output = freeClipOutput(m->song(), owner.source.track);
    if (output < 0) {
        ctx.toast("All 8 AUTO channels are in use on this track");
        return;
    }
    AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), output, 0);
    m->perform(addLane(m->song(), LaneOwner::ofClip(owner.source.clip), lane));
    ctx.state().showClipControl(lane);
    clipAutomation::show(ctx);
}

void LaneBar::onButton(const ButtonEvent& e) {
    OpaqueWidget::onButton(e);
    if (e.action != GLFW_PRESS || (e.isConsumed() && e.getTarget() != this))
        return;
    int i = chipAt(e.pos);
    if (i < 0)
        return;
    Chip chip = chips[size_t(i)]; // the pick may lay the chips out again
    if (e.button == GLFW_MOUSE_BUTTON_LEFT)
        pick(chip);
    else if (e.button == GLFW_MOUSE_BUTTON_RIGHT)
        openChipMenu(chip);
}

void LaneBar::onDoubleClick(const DoubleClickEvent& e) {
    int slot = hovered >= 0 && !automation() ? curveSlotOf(chips[size_t(hovered)].lane) : -1;
    if (slot >= 0)
        trackActions::startRenameNoteCurve(ctx, owner.source.track, slot);
}

void LaneBar::onHover(const HoverEvent& e) {
    OpaqueWidget::onHover(e);
    int now = chipAt(e.pos);
    if (now == hovered)
        return;
    hovered = now;
    tip.leave();
    if (now >= 0) {
        tip.setText(chips[size_t(now)].tooltip);
        tip.enter();
    }
}

void LaneBar::onLeave(const LeaveEvent& e) {
    hovered = -1;
    tip.leave();
    OpaqueWidget::onLeave(e);
}

} // namespace tessera
