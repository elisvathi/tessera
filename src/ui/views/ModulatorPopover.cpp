#include "ModulatorPopover.hpp"

#include "../../model/DeviceTypes.hpp"
#include "../../model/Modulators.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/DeviceActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/DeviceTags.hpp"
#include "../widgets/DeviceIcons.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "DeviceTiles.hpp"

#include <cmath>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;
using Kind = ModulatorPopover::Part::Kind;

namespace {

namespace mx = theme::metrics;
constexpr float kSettingPx = 200; // dragging a setting this far turns it end to end
constexpr float kAmountPx = 125;  // and a row of what it moves this far, to its full amount
constexpr float kRowMenu = 18;    // the ⋯ at a row's end

/// A setting of the open modulator, dragged sideways or up and down; the engine follows at once.
class SettingDrag : public DragGesture {
  public:
    SettingDrag(ModulatorPopover& pop, EditorContext& ctx, int index, ParamRef ref, float start,
                devices::ParamInfo info, Vec press)
        : pop(pop), ctx(ctx), index(index), ref(ref), start(start), value(start), info(std::move(info)), press(press) {}
    void update(Vec pos, Modifiers mods) override {
        float moved = (pos.x - press.x) + (press.y - pos.y);
        value = std::clamp(start + moved / kSettingPx * (mods.shift ? 0.2f : 1.f), 0.f, 1.f);
        pop.settingPreview = std::make_pair(index, value);
        if (TesseraModule* m = ctx.module())
            m->holdKnob(ref, value);
    }
    void commit() override {
        finish();
        if (value != start)
            deviceActions::setKnob(ctx, ref, value);
    }
    void cancel() override { finish(); }
    std::string readout() const override { return std::string(info.name) + "  " + devices::format(info, value); }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    void finish() {
        pop.settingPreview.reset();
        if (TesseraModule* m = ctx.module())
            m->releaseKnob();
    }
    ModulatorPopover& pop;
    EditorContext& ctx;
    int index;
    ParamRef ref;
    float start, value;
    devices::ParamInfo info;
    Vec press;
};

/// A row of what the modulator moves, dragged sideways for how far: left negative, right positive.
class RouteAmountDrag : public DragGesture {
  public:
    RouteAmountDrag(ModulatorPopover& pop, EditorContext& ctx, ModulatorId id, int index, float start, Vec press)
        : pop(pop), ctx(ctx), id(id), index(index), start(start), amount(start), press(press) {}
    void update(Vec pos, Modifiers mods) override {
        amount = std::clamp(start + (pos.x - press.x) / kAmountPx * (mods.shift ? 0.2f : 1.f), -1.f, 1.f);
        pop.amountPreview = std::make_pair(index, amount);
    }
    void commit() override {
        pop.amountPreview.reset();
        TesseraModule* m = ctx.module();
        if (m && amount != start)
            m->perform(setRouteAmount(m->song(), id, index, amount));
    }
    void cancel() override { pop.amountPreview.reset(); }
    std::string readout() const override {
        char text[16];
        snprintf(text, sizeof(text), "%+.0f%%", double(amount) * 100);
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    ModulatorPopover& pop;
    EditorContext& ctx;
    ModulatorId id;
    int index;
    float start, amount;
    Vec press;
};

/// Painting a Steps modulator's bars: each bar under the pointer takes its height.
class StepsDrag : public DragGesture {
  public:
    StepsDrag(ModulatorPopover& pop, EditorContext& ctx, ModulatorId id, std::vector<float> steps, int count, Rect area)
        : pop(pop), ctx(ctx), id(id), steps(std::move(steps)), count(count), area(area) {}
    void update(Vec pos, Modifiers mods) override {
        int k = std::clamp(int((pos.x - area.pos.x) / (area.size.x / float(count))), 0, count - 1);
        float v = std::clamp((area.getBottom() - pos.y) / area.size.y, 0.f, 1.f);
        if (size_t(k) < steps.size())
            steps[size_t(k)] = v;
        pop.stepsPreview = steps;
    }
    void commit() override {
        pop.stepsPreview.reset();
        if (TesseraModule* m = ctx.module())
            m->perform(setSteps(m->song(), id, steps));
    }
    void cancel() override { pop.stepsPreview.reset(); }
    CursorShape cursor() const override { return CursorShape::Crosshair; }

  private:
    ModulatorPopover& pop;
    EditorContext& ctx;
    ModulatorId id;
    std::vector<float> steps;
    int count;
    Rect area;
};

/// How many steps a Steps modulator plays, and its values padded to that many.
std::vector<float> stepsOf(const Modulator& m, int* count) {
    const devices::ParamInfo* p = devices::paramInfo(m.type, 0);
    int n = p && !m.params.empty() ? int(devices::display(*p, m.params[0])) : int(m.steps.size());
    n = std::clamp(n, 1, kMaxSteps);
    std::vector<float> steps = m.steps;
    steps.resize(size_t(kMaxSteps), 0.5f);
    *count = n;
    return steps;
}

} // namespace

namespace {

/// How wide the row of cells of `m` is, in units, with only those that apply now.
int unitsOf(const Modulator& m) {
    if (m.type == ModulatorType::Curve)
        return 4; // "Edit curve"
    int sum = 0;
    for (const tags::TagSpec& t : tags::cellsOf(m.type))
        if (tags::shown(m.type, t.param, m.params))
            sum += t.units;
    return sum;
}

/// Whether a modulator plays by chance, so its header shows the dice: Random, and an LFO with a random shape.
bool rollsDice(const Modulator& m) {
    if (m.type == ModulatorType::Random)
        return true;
    if (m.type != ModulatorType::Lfo || m.params.empty())
        return false;
    const devices::ParamInfo* info = devices::paramInfo(m.type, mods::knob::kShape);
    auto shape = mods::Shape(int(std::lround(info ? devices::display(*info, m.params[0]) : 0)));
    return shape == mods::Shape::SampleHold || shape == mods::Shape::SmoothRandom;
}

} // namespace

const Modulator* ModulatorPopover::modulator(ModulatorPlace* place) {
    TesseraModule* m = ctx.module();
    return m && ctx.state().openModulator ? findModulator(m->song(), ModulatorId(ctx.state().openModulator), place)
                                          : nullptr;
}

float ModulatorPopover::widthFor(const Modulator& mod) {
    return mx::deviceCell(unitsOf(mod)) + 2 * mx::kDeviceColumnPad + mx::kDeviceMoves;
}

void ModulatorPopover::layoutParts() {
    parts.clear();
    const Modulator* mod = modulator();
    if (!mod)
        return;
    float top = mx::kDeviceCardHeader, pad = mx::kDeviceColumnPad;
    float tall = std::max(0.f, box.size.y - top - mx::kDeviceValueRow), cellsY = top + tall + mx::kDeviceTagTop;
    float cellsWidth = mx::deviceCell(unitsOf(*mod));
    movesX = cellsWidth + 2 * pad;
    picture = Rect(pad, top, cellsWidth, tall);
    // Its title: the name, then from the right its menu and, for one that plays by chance, how.
    float by = (top - mx::kDeviceButton) / 2, right = movesX - 4 - mx::kDeviceButton;
    parts.push_back({Kind::Menu, Rect(right, by, mx::kDeviceButton, mx::kDeviceButton)});
    if (rollsDice(*mod)) {
        float wide = tiles::chanceWidth(mod->variation);
        right -= wide + 2;
        parts.push_back({Kind::Chance, Rect(right, by, wide, mx::kDeviceButton)});
    }
    parts.push_back({Kind::Title, Rect(0, 0, right - 2, top)});
    if (mod->type == ModulatorType::Curve)
        parts.push_back({Kind::EditCurve, Rect(pad, cellsY, cellsWidth, mx::kDeviceTag)});
    if (mod->type == ModulatorType::Steps)
        parts.push_back({Kind::StepBars, picture});
    float x = pad;
    const std::vector<tags::TagSpec>& cells = tags::cellsOf(mod->type);
    size_t firstCell = parts.size();
    for (size_t k = 0; k < cells.size(); k++) {
        if (!tags::shown(mod->type, cells[k].param, mod->params))
            continue;
        Part cell{Kind::Setting, Rect(x, cellsY, mx::deviceCell(cells[k].units), mx::kDeviceTag), int(k)};
        cell.first = parts.size() == firstCell;
        cell.last = false;
        parts.push_back(cell);
        x += float(cells[k].units) * mx::kDeviceUnit;
    }
    if (parts.size() > firstCell)
        parts.back().last = true;
    // What it moves: a row each over the two buttons. More than fit scroll.
    float left = movesX + pad, wide = mx::kDeviceMoves - 2 * pad, half = (wide - mx::kDeviceTagGap) / 2;
    Part map{Kind::Map, Rect(left, cellsY, half, mx::kDeviceTag)};
    map.last = false;
    parts.push_back(map);
    Part cv{Kind::CvOut, Rect(left + half + mx::kDeviceTagGap, cellsY, half, mx::kDeviceTag)};
    cv.first = false;
    parts.push_back(cv);
    float row = std::min(mx::kDeviceRow, std::max(tall, 1.f));
    moves = Rect(left, top, wide, std::floor(tall / row) * row);
    mostScroll = std::max(0.f, float(mod->routes.size()) * row - moves.size.y);
    scroll = std::clamp(scroll, 0.f, mostScroll);
    for (size_t r = 0; r < mod->routes.size() && row >= 14; r++) {
        float y = moves.pos.y + float(r) * row - scroll;
        if (y < moves.pos.y - 1 || y + row > moves.getBottom() + 1)
            continue;
        parts.push_back({Kind::RouteMenu, Rect(left + wide - kRowMenu, y, kRowMenu, row), int(r)});
        parts.push_back({Kind::RouteAmount, Rect(left, y, wide - kRowMenu, row), int(r)});
    }
}

void ModulatorPopover::wheel(Vec pos, Vec delta, Modifiers mods) {
    // A row a notch, so no row is ever cut in half.
    float way = std::fabs(delta.y) > std::fabs(delta.x) ? delta.y : 0;
    if (way != 0)
        scroll = std::clamp(scroll + (way > 0 ? -mx::kDeviceRow : mx::kDeviceRow), 0.f, mostScroll);
}

const ModulatorPopover::Part* ModulatorPopover::partAt(Vec pos) const {
    for (const Part& p : parts)
        if (p.rect.contains(pos))
            return &p;
    return nullptr;
}

void ModulatorPopover::step() {
    if (ctx.state().openModulator && !modulator())
        ctx.state().openModulator = 0;
    layoutParts();
    updateTip();
    InteractiveView::step();
}

std::string ModulatorPopover::tipFor(const Part& p) {
    ModulatorPlace place;
    const Modulator* mod = modulator(&place);
    if (!mod)
        return "";
    switch (p.kind) {
    case Kind::Setting: {
        const tags::TagSpec& cell = tags::cellsOf(mod->type)[size_t(p.index)];
        const devices::ParamInfo* info = devices::paramInfo(mod->type, cell.param);
        if (!info || size_t(cell.param) >= mod->params.size())
            return "";
        float v = mod->params[size_t(cell.param)];
        if (std::string two = tags::choiceOfTwo(mod->type, cell.param, v >= 0.5f); !two.empty())
            return "Polarity: " + two + ". Click to choose";
        if (info->kind == devices::ParamInfo::Kind::Toggle) {
            bool tempo = mod->type == ModulatorType::Lfo;
            return std::string(tempo ? "Tempo sync" : "Per pass") + (v >= 0.5f ? ": on" : ": off") +
                   ". Click to switch it";
        }
        std::string name =
            mod->type == ModulatorType::Lfo && cell.param == mods::knob::kSyncedRate ? "Rate" : info->name;
        if (info->kind == devices::ParamInfo::Kind::Choice) {
            ParamRef ref = settingRef(cell.param);
            return name + ": " +
                   deviceActions::choiceText(ctx.module()->song(), ref, *info, int(devices::display(*info, v))) +
                   ". Click to choose, drag to step through";
        }
        return name + ": " + tags::cellText(mod->type, cell.param, v) +
               ". Drag to change, click to type, double-click to reset";
    }
    case Kind::Title:
        return mod->name + ", " +
               (place.level == ModLevel::Song    ? "all tracks"
                : place.level == ModLevel::Track ? "this track"
                                                 : deviceActions::whereName(ctx.module()->song(), place));
    case Kind::StepBars:
        return "Step values. Drag to draw";
    case Kind::EditCurve:
        return "Show or hide the curve editor";
    case Kind::RouteAmount: {
        if (size_t(p.index) >= mod->routes.size())
            return "";
        std::string name = deviceActions::targetName(ctx.module()->song(), mod->routes[size_t(p.index)]);
        return p.index == mods::drawnRoute(*mod) ? name + ": amount set by the curve"
                                                 : name + ": modulation amount. Drag to change";
    }
    case Kind::RouteMenu:
        return "Remove";
    case Kind::Map:
        return ctx.mappingModulator == mod->id.value ? "Stop mapping" : "Map to settings";
    case Kind::CvOut:
        return "Send to a CV output";
    case Kind::Chance:
        return mod->variation < 1 ? std::string("Random seed: new each pass")
                                  : "Random seed: " + std::to_string(mod->variation);
    case Kind::Menu:
        return "Rename, copy, remove";
    }
    return "";
}

void ModulatorPopover::updateTip() {
    if (!hasGesture() && !Rect(Vec(), box.size).contains(localMouse()))
        hovered = -1;
    std::string want;
    if (visible && hovered >= 0 && size_t(hovered) < parts.size() && ctx.module() && !hasGesture() &&
        !menus::openMenu())
        want = tipFor(parts[size_t(hovered)]);
    if (want != tipText) {
        tipText = want;
        tip.leave();
        tip.setText(want);
        if (!want.empty())
            tip.enter();
    }
    tip.step();
}

void ModulatorPopover::openSetting(int param, Rect cell) {
    const Modulator* mod = modulator();
    const devices::ParamInfo* info = mod ? devices::paramInfo(mod->type, param) : nullptr;
    if (!info)
        return;
    menus::Anchor under(Rect(getAbsoluteOffset(cell.pos), cell.size.mult(getAbsoluteZoom())));
    if (info->kind == devices::ParamInfo::Kind::Choice || info->kind == devices::ParamInfo::Kind::Toggle)
        deviceActions::openChoiceMenu(ctx, settingRef(param));
    else
        deviceActions::openTyping(ctx, settingRef(param));
}

std::unique_ptr<DragGesture> ModulatorPopover::startGesture(Vec pos, int button, Modifiers mods) {
    const Part* hit = partAt(pos);
    const Modulator* mod = modulator();
    if (button != GLFW_MOUSE_BUTTON_LEFT || !hit || !mod)
        return nullptr;
    Part p = *hit;
    switch (p.kind) {
    case Kind::Setting: {
        int param = tags::cellsOf(mod->type)[size_t(p.index)].param;
        const devices::ParamInfo* info = devices::paramInfo(mod->type, param);
        if (!info || size_t(param) >= mod->params.size() || info->kind == devices::ParamInfo::Kind::Toggle)
            return nullptr;
        Rect cell = p.rect;
        return std::make_unique<ClickOrDrag>(
            std::make_unique<SettingDrag>(*this, ctx, param, settingRef(param), mod->params[size_t(param)], *info, pos),
            pos, [this, param, cell] { openSetting(param, cell); });
    }
    case Kind::RouteAmount:
        if (p.index == mods::drawnRoute(*mod))
            return nullptr;
        return std::make_unique<RouteAmountDrag>(*this, ctx, mod->id, p.index, mod->routes[size_t(p.index)].amount,
                                                 pos);
    case Kind::StepBars: {
        int count = 0;
        std::vector<float> steps = stepsOf(*mod, &count);
        auto drag = std::make_unique<StepsDrag>(*this, ctx, mod->id, steps, count, p.rect);
        drag->update(pos, mods); // a click sets the bar under it
        return drag;
    }
    default:
        return nullptr;
    }
}

void ModulatorPopover::openRouteMenu(ModulatorId id, int index) {
    TesseraModule* m = ctx.module();
    const Modulator* mod = m ? findModulator(m->song(), id) : nullptr;
    if (!mod || index >= int(mod->routes.size()))
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(
        menus::label(mod->name + " moves " + deviceActions::targetName(m->song(), mod->routes[size_t(index)])));
    menu->addChild(menus::item(icons::kDelete, "Remove modulation", "", [c, id, index] {
        if (TesseraModule* m2 = c->module())
            m2->perform(removeRoute(m2->song(), id, index));
    }));
}

void ModulatorPopover::click(Vec pos, int button, Modifiers mods) {
    const Part* hit = partAt(pos);
    TesseraModule* m = ctx.module();
    const Modulator* mod = modulator();
    if (!hit || !m || !mod)
        return;
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (hit->kind == Kind::RouteAmount || hit->kind == Kind::RouteMenu)
            openRouteMenu(mod->id, hit->index);
        else
            deviceActions::openModulatorMenu(ctx, mod->id);
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    menus::Anchor under(Rect(getAbsoluteOffset(hit->rect.pos), hit->rect.size.mult(getAbsoluteZoom())));
    switch (hit->kind) {
    case Kind::Chance:
        deviceActions::openChanceMenu(ctx, DeviceId(), mod->id);
        break;
    case Kind::Menu:
        deviceActions::openModulatorMenu(ctx, mod->id);
        break;
    case Kind::Setting: {
        // Only switches get here: a choice of two opens its menu, a plain one flips.
        int param = tags::cellsOf(mod->type)[size_t(hit->index)].param;
        if (size_t(param) >= mod->params.size())
            break;
        if (!tags::choiceOfTwo(mod->type, param, true).empty())
            openSetting(param, hit->rect);
        else
            deviceActions::setKnob(ctx, settingRef(param), mod->params[size_t(param)] >= 0.5f ? 0.f : 1.f);
        break;
    }
    case Kind::EditCurve:
        // The same button hides the drawing again.
        if (deviceActions::curveShown(ctx, mod->id))
            ctx.state().lowerLane = 0;
        else
            deviceActions::openModulatorSettings(ctx, mod->id);
        break;
    case Kind::RouteMenu:
        openRouteMenu(mod->id, hit->index);
        break;
    case Kind::Map:
        ctx.mappingModulator = ctx.mappingModulator == mod->id.value ? 0 : mod->id.value;
        break;
    case Kind::CvOut:
        deviceActions::openCvOutMenu(ctx, mod->id);
        break;
    default:
        break;
    }
}

void ModulatorPopover::doubleClick(Vec pos, Modifiers mods) {
    const Part* hit = partAt(pos);
    const Modulator* mod = modulator();
    if (!hit || !mod || hit->kind != Kind::Setting)
        return;
    int param = tags::cellsOf(mod->type)[size_t(hit->index)].param;
    if (const devices::ParamInfo* info = devices::paramInfo(mod->type, param))
        if (info->kind != devices::ParamInfo::Kind::Toggle)
            deviceActions::setKnob(ctx, settingRef(param), devices::defaultNormalized(*info));
}

CursorShape ModulatorPopover::hoverCursor(Vec pos, Modifiers mods) {
    const Part* hit = partAt(pos);
    hovered = hit ? int(hit - parts.data()) : -1;
    if (!hit)
        return CursorShape::Arrow;
    switch (hit->kind) {
    case Kind::Setting: {
        const Modulator* mod = modulator();
        return mod && tags::cellsOf(mod->type)[size_t(hit->index)].iconOnly() ? CursorShape::Hand
                                                                              : CursorShape::ResizeH;
    }
    case Kind::RouteAmount:
        return CursorShape::ResizeH;
    case Kind::StepBars:
        return CursorShape::Crosshair;
    case Kind::Title:
        return CursorShape::Arrow;
    default:
        return CursorShape::Hand;
    }
}

void ModulatorPopover::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    ModulatorPlace place;
    const Modulator* mod = modulator(&place);
    if (!mod)
        return;
    const Song& song = ctx.module()->song();
    NVGcolor color = deviceActions::colorOf(mod->id);
    nvgSave(vg);
    nvgIntersectScissor(vg, clipLeft, 0, std::max(0.f, box.size.x - clipLeft - clipRight), box.size.y);
    // Two columns on the same ground as the list they belong to, with a line before each.
    nvgBeginPath(vg);
    if (place.level == ModLevel::Device)
        nvgRect(vg, 0, 0, box.size.x, box.size.y);
    else
        nvgRoundedRectVarying(vg, 0, 0, box.size.x, box.size.y, 0, mx::kDeviceCardRadius, mx::kDeviceCardRadius, 0);
    nvgFillColor(vg, dc.mods);
    nvgFill(vg);
    for (float x : {0.f, movesX}) {
        nvgBeginPath(vg);
        nvgRect(vg, x, 0, 1, box.size.y);
        nvgFillColor(vg, dc.modsEdge);
        nvgFill(vg);
    }
    float mid = mx::kDeviceCardHeader / 2;
    draw::TextStyle title{theme::fonts::uiStrong(), mx::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle quiet{theme::fonts::ui(), mx::kTextUi, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, title, movesX + 9, mid, "Moves");

    // Its settings as they show now, in display units: what its picture draws.
    std::vector<float> normalized = mod->params, shown;
    if (settingPreview && size_t(settingPreview->first) < normalized.size())
        normalized[size_t(settingPreview->first)] = settingPreview->second;
    for (size_t k = 0; k < normalized.size(); k++) {
        const devices::ParamInfo* info = devices::paramInfo(mod->type, int(k));
        shown.push_back(info ? devices::display(*info, normalized[k]) : 0);
    }
    if (picture.size.y >= 14)
        tiles::drawModulator(vg, *mod, shown, picture, color);

    for (size_t i = 0; i < parts.size(); i++) {
        const Part& p = parts[i];
        bool hot = int(i) == hovered;
        tiles::Cell cell{p.rect, "", "", hot ? c.text0 : c.text1, hot ? dc.tagHover : dc.tag, c.text0, p.first, p.last};
        switch (p.kind) {
        case Kind::Title:
            draw::text(vg, title, 9, mid, draw::ellipsize(vg, title, mod->name, p.rect.size.x - 11));
            break;
        case Kind::Menu:
            tiles::drawTitleButton(vg, p.rect, icons::kMore, hot ? c.text0 : c.text1, hot);
            break;
        case Kind::Chance:
            tiles::drawChance(vg, p.rect, mod->variation, hot);
            break;
        case Kind::Setting: {
            const tags::TagSpec& spec = tags::cellsOf(mod->type)[size_t(p.index)];
            const devices::ParamInfo* info = devices::paramInfo(mod->type, spec.param);
            if (!info || size_t(spec.param) >= normalized.size())
                break;
            float v = normalized[size_t(spec.param)];
            int choice = int(std::lround(shown[size_t(spec.param)]));
            const char* own = tags::choiceIcon(mod->type, spec.param, choice);
            cell.icon = own[0] ? own : spec.icon;
            bool idle =
                tags::dimmed(mod->type, spec.param, mod->params) || (spec.family == tags::Family::Toggle && v < 0.5f);
            if (spec.iconOnly())
                cell.icons = color;
            else if (info->kind == devices::ParamInfo::Kind::Choice)
                cell.label = deviceActions::choiceText(song, settingRef(spec.param), *info, choice);
            else
                cell.label = tags::cellText(mod->type, spec.param, v);
            if (idle)
                cell.icons = cell.ink = dc.idle;
            tiles::drawCell(vg, cell);
            break;
        }
        case Kind::EditCurve: {
            bool open = deviceActions::curveShown(ctx, mod->id);
            cell.icon = icons::dev::kPen;
            cell.label = open ? "Hide curve" : "Edit curve";
            if (open)
                cell.icons = color;
            tiles::drawCell(vg, cell);
            break;
        }
        case Kind::StepBars: {
            int count = 0;
            std::vector<float> steps = stepsOf(*mod, &count);
            if (stepsPreview)
                steps = *stepsPreview;
            float each = p.rect.size.x / float(count), full = p.rect.size.y - 4;
            nvgBeginPath(vg);
            for (int k = 0; k < count; k++)
                nvgRect(vg, p.rect.pos.x + float(k) * each + 0.5f, p.rect.getBottom() - full,
                        std::max(1.f, each - 1.5f), full);
            nvgFillColor(vg, nvgTransRGBAf(dc.tag, 0.6f));
            nvgFill(vg);
            nvgBeginPath(vg);
            for (int k = 0; k < count; k++) {
                float h = std::max(1.5f, steps[size_t(k)] * full);
                nvgRect(vg, p.rect.pos.x + float(k) * each + 0.5f, p.rect.getBottom() - h, std::max(1.f, each - 1.5f),
                        h);
            }
            nvgFillColor(vg, color);
            nvgFill(vg);
            break;
        }
        case Kind::RouteAmount: {
            if (size_t(p.index) >= mod->routes.size())
                break;
            const Modulation& route = mod->routes[size_t(p.index)];
            float amount = amountPreview && amountPreview->first == p.index ? amountPreview->second : route.amount;
            bool drawn = p.index == mods::drawnRoute(*mod);
            if (hot && !drawn)
                draw::roundedRect(vg, p.rect, mx::kDeviceTagRadius, dc.modsRow);
            char text[16];
            snprintf(text, sizeof(text), amount < 0 ? "−%.0f%%" : "+%.0f%%", double(std::fabs(amount)) * 100);
            std::string says = drawn ? "as drawn" : text;
            draw::TextStyle number{drawn ? theme::fonts::ui() : theme::fonts::uiStrong(), mx::kTextUi,
                                   drawn ? c.text2 : c.text0, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
            float cy = p.rect.getCenter().y, x = p.rect.pos.x + 7, end = p.rect.getRight() - 4;
            draw::text(vg, number, end, cy, says);
            draw::linePaths(vg, deviceActions::targetIcon(song, route), Rect(x, cy - 7, 14, 14), c.text1);
            draw::TextStyle name{theme::fonts::ui(), mx::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            // The setting alone: the note on hover says whose it is.
            std::string target = deviceActions::targetName(song, route);
            if (size_t dot = target.rfind(" · "); dot != std::string::npos)
                target = target.substr(dot + std::string(" · ").size());
            draw::text(vg, name, x + 20, cy,
                       draw::ellipsize(vg, name, target, end - draw::textWidth(vg, number, says) - 6 - x - 20));
            break;
        }
        case Kind::RouteMenu:
            draw::linePaths(vg, icons::kMore, Rect(p.rect.getCenter().x - 6, p.rect.getCenter().y - 6, 12, 12),
                            hot ? c.text0 : c.text2);
            break;
        case Kind::Map: {
            bool mapping = ctx.mappingModulator == mod->id.value;
            cell.icon = icons::dev::kMap;
            cell.label = mapping ? "Mapping" : "Map";
            if (mapping) {
                cell.icons = color;
                cell.face = nvgLerpRGBA(dc.tag, color, 0.28f);
            }
            tiles::drawCell(vg, cell);
            break;
        }
        case Kind::CvOut:
            cell.icon = icons::dev::kCvOut;
            cell.label = "CV out";
            tiles::drawCell(vg, cell);
            break;
        }
    }
    if (mod->routes.empty() && moves.size.y >= 14)
        draw::text(vg, quiet, moves.pos.x + 7, moves.pos.y + std::min(mx::kDeviceRow, moves.size.y) / 2, "No targets");
    // More rows than fit: a slim bar shows where in the list this is.
    if (mostScroll > 0 && moves.size.y > 0) {
        float all = moves.size.y - 2, seen = all / (moves.size.y + mostScroll);
        draw::roundedRect(vg, Rect(moves.getRight() + 2, moves.pos.y + 1 + scroll * seen, 2.5f, moves.size.y * seen),
                          1.2f, c.line2);
    }
    nvgRestore(vg);
}

} // namespace tessera
