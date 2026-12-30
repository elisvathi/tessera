#include "CurveToolbox.hpp"

#include "Icons.hpp"

#include "../Theme.hpp"
#include "../interaction/Shortcuts.hpp"
#include "Draw.hpp"
#include "Menus.hpp"

#include "Menus.hpp"
#include <algorithm>

namespace tessera {

namespace {

using namespace icons;

constexpr float kGroupGap = 9; // room for the divider between groups
/// The groups of curveTools, in order.
enum GroupIndex : size_t { kToolGroup, kShapeGroup, kChangeGroup, kKindGroup, kClipboardGroup };
/// Which groups get the room first in a narrow toolbox. The point kinds say what the points are, so they come before
/// the one-off changes.
constexpr GroupIndex kFitOrder[] = {kToolGroup, kShapeGroup, kKindGroup, kChangeGroup, kClipboardGroup};
constexpr float kBackWidth = 46;
constexpr float kTitleWidth = 82;
constexpr float kHintGap = 14;

} // namespace

std::optional<curveEdits::Change> hoveredChange(EditorContext& ctx, CurveTarget target) {
    const CurveReachHint& hint = ctx.state().reachHint;
    if (!hint.from || hint.target != target || ctx.state().liveShape || EditorContext::now() - hint.at > 0.2)
        return std::nullopt;
    return hint.change;
}

std::vector<std::vector<CurveTool>> curveTools(EditorContext& ctx, const CurveToolboxHost& h) {
    EditorContext* c = &ctx;
    std::vector<std::vector<CurveTool>> out;
    auto add = [](std::vector<CurveTool>& group, const char* paths, const char* name, std::string tooltip,
                  std::function<void()> action, std::function<bool()> active = nullptr,
                  std::function<bool()> enabled = nullptr) {
        group.push_back(
            {paths, name, "", std::move(tooltip), std::move(action), std::move(active), std::move(enabled)});
    };
    auto tool = [h, c](Tool t, bool line) {
        return [h, c, t, line] {
            if (h.settle)
                h.settle();
            c->state().tool = t;
            c->state().lineTool = line;
        };
    };
    auto isTool = [c](Tool t, bool line) {
        return [c, t, line] { return c->state().tool == t && c->state().lineTool == line; };
    };
    auto picked = [h] { return h.picked ? h.picked() : CurvePicked(); };
    auto points = [h, picked] { return (h.hasPoints && h.hasPoints()) || picked().part || picked().points > 0; };
    // One point alone has nothing to turn round.
    auto reversible = [points, picked] { return points() && (picked().part || picked().points != 1); };
    auto change = [h](curveEdits::Change ch) {
        return [h, ch] {
            if (h.change)
                h.change(ch);
        };
    };

    std::vector<CurveTool> tools;
    add(tools, kSelect, "Select",
        withShortcut(
            "Select: drag across the curve to pick a part of it; click a point to pick it, Shift+click for more",
            Action::ToolPointer),
        tool(Tool::Pointer, false), isTool(Tool::Pointer, false));
    add(tools, kDraw, "Draw",
        withShortcut("Draw: draw freehand; it becomes a few clean points. Shift: a straight line", Action::ToolDraw),
        tool(Tool::Draw, false), isTool(Tool::Draw, false));
    add(tools, kLine, "Line", "Line: a straight line from where you press to where you let go", tool(Tool::Draw, true),
        isTool(Tool::Draw, true));
    add(tools, kErase, "Erase", withShortcut("Erase: sweep across points to remove them", Action::ToolErase),
        tool(Tool::Erase, false), isTool(Tool::Erase, false));
    out.push_back(std::move(tools));

    using Sk = curveEdits::ShapeKind;
    auto placeShape = [h](Sk kind) {
        return [h, kind] {
            if (h.shape)
                h.shape(kind);
        };
    };
    auto isShape = [c](Sk kind) {
        return [c, kind] {
            const EditorState& s = c->state();
            return (s.armedShape && *s.armedShape == kind) || (s.liveShape && s.liveShape->shape.kind == kind);
        };
    };
    std::vector<CurveTool> shapes;
    add(shapes, kWobble, "Wobble",
        "Wobble on the part you picked (or drag across to place it): then set its depth, speed and fades",
        placeShape(Sk::Wobble), isShape(Sk::Wobble));
    add(shapes, kRamp, "Ramp", "Ramp: a rise or a fall across the part; the button beside Depth flips it",
        placeShape(Sk::Ramp), isShape(Sk::Ramp));
    add(shapes, kSwell, "Swell", "Swell: up and back down across the part; drag Depth down for a dip",
        placeShape(Sk::Swell), isShape(Sk::Swell));
    add(shapes, kSteps, "Steps", "Steps: stairs across the part; the speed handle sets how many", placeShape(Sk::Steps),
        isShape(Sk::Steps));
    add(shapes, kJitter, "Jitter", "Jitter: a random wander; the speed handle sets how often it changes",
        placeShape(Sk::Jitter), isShape(Sk::Jitter));
    out.push_back(std::move(shapes));

    using Ch = curveEdits::Change;
    std::vector<CurveTool> changes;
    add(changes, kFade, "Fade", "Fade: fades what is in the part in and out; drag the two dots to set how long",
        placeShape(Sk::Fade), isShape(Sk::Fade), points);
    add(changes, kSmooth, "Smooth", "Smooth: softens sharp corners", change(Ch::Smooth), nullptr, points);
    add(changes, kSimplify, "Simplify", "Simplify: fewer points, same shape", change(Ch::Simplify), nullptr, points);
    add(changes, kQuantize, "Quantize", withShortcut("Quantize: moves points onto the grid", Action::Quantize),
        change(Ch::Quantize), nullptr, points);
    add(changes, kReverse, "Reverse", "Reverse: plays it backwards", change(Ch::Reverse), nullptr, reversible);
    add(changes, kInvert, "Invert", "Invert: turns values upside down within the range", change(Ch::Invert), nullptr,
        points);
    changes[3].right = shortcutLabel(Action::Quantize);
    // The shortcut in the button's tooltip, in the menus, and for runCurveShortcut.
    auto giveKey = [](CurveTool& t, Action key) {
        t.key = key;
        t.tooltip = withShortcut(t.tooltip, key);
        t.right = shortcutLabel(key);
    };
    static constexpr Action kShapeKeys[] = {Action::CurveWobble, Action::CurveRamp, Action::CurveSwell,
                                            Action::CurveSteps, Action::CurveJitter};
    for (size_t i = 0; i < 5; i++)
        giveKey(out[kShapeGroup][i], kShapeKeys[i]);
    giveKey(changes[0], Action::CurveFade);
    giveKey(changes[1], Action::CurveSmooth);
    giveKey(changes[2], Action::CurveSimplify);
    giveKey(changes[4], Action::CurveReverse);
    giveKey(changes[5], Action::CurveInvert);
    static constexpr Ch kReaches[] = {Ch::Smooth, Ch::Simplify, Ch::Quantize, Ch::Reverse, Ch::Invert};
    for (size_t i = 0; i < 5; i++)
        changes[i + 1].reach = kReaches[i]; // Fade, the first, places a shape
    out.push_back(std::move(changes));

    std::vector<CurveTool> kinds;
    // The kind shown and set. A curve with no points has the one its first points get, so steps can be clicked in one
    // by one.
    auto kindNow = [h, c, points]() -> std::optional<CurveType> {
        std::optional<CurveType> kind = h.kind ? h.kind() : std::nullopt;
        return kind || points() ? kind : c->state().pointKind;
    };
    auto setKind = [run = change, h, c, points](Ch ch) {
        return [run = run(ch), h, c, points, ch] {
            if (!points() && !(h.kind && h.kind()))
                c->state().pointKind = *curveEdits::kindOf(ch);
            run();
        };
    };
    auto isKind = [kindNow](Ch ch) { return [kindNow, ch] { return kindNow() == curveEdits::kindOf(ch); }; };
    add(kinds, kHold, "Hold", "Hold: flat until the next point, then a step. Its points are square", setKind(Ch::Hold),
        isKind(Ch::Hold));
    add(kinds, kStraight, "Straight", "Straight: a straight line from a point to the next one", setKind(Ch::Straight),
        isKind(Ch::Straight));
    add(kinds, kCurved, "Curved", "Curved: a point eases into the next one", setKind(Ch::Curved), isKind(Ch::Curved));
    kinds[0].reach = Ch::Hold;
    kinds[1].reach = Ch::Straight;
    kinds[2].reach = Ch::Curved;
    out.push_back(std::move(kinds));

    std::vector<CurveTool> shape;
    add(
        shape, kCopy, "Copy shape", "Copy shape: copies it as a shape you can paste on any part of any curve",
        [h] {
            if (h.copy)
                h.copy();
        },
        nullptr, points);
    add(
        shape, kPaste, "Paste shape", "Paste shape: fits the copied shape into the part or points you picked",
        [h] {
            if (h.paste)
                h.paste();
        },
        nullptr, [c, picked] { return !c->state().copiedShape.empty() && picked().stretch(); });
    add(shape, kClear, "Clear", "Clear: removes points", change(Ch::Clear), nullptr, points);
    shape[0].right = shortcutLabel(Action::Copy);
    shape[0].reach = Ch::Simplify; // Copy takes the same stretch
    shape[2].reach = Ch::Clear;
    shape[1].right = shortcutLabel(Action::Paste);
    out.push_back(std::move(shape));

    return out;
}

bool runCurveShortcut(EditorContext& ctx, const CurveToolboxHost& host, Action action) {
    if (!isCurveAction(action))
        return false;
    for (const std::vector<CurveTool>& group : curveTools(ctx, host))
        for (const CurveTool& tool : group)
            if (tool.key == action) {
                // Not in the middle of a drag, which works on the curve as it was.
                if (!ctx.dragging && (!tool.enabled || tool.enabled()))
                    tool.action();
                return true;
            }
    return false;
}

namespace {

/// What a change acts on: the picked part, the picked points, or the whole curve.
std::string scopeOf(const CurveToolboxHost& host) {
    CurvePicked picked = host.picked ? host.picked() : CurvePicked();
    if (picked.part)
        return "Selected part";
    if (picked.points > 0)
        return picked.points == 1 ? "1 point" : std::to_string(picked.points) + " points";
    return host.whole ? host.whole() : "Whole curve";
}

/// A tool as a menu row.
rack::ui::MenuItem* toolRow(const CurveTool& tool) {
    return menus::item(tool.paths, tool.name, tool.right, tool.action, tool.enabled && !tool.enabled());
}

/// A group of tools as one row with a submenu headed by `scope`, what the tools act on.
rack::ui::MenuItem* toolSubmenu(const char* icon, const std::string& name, const std::string& scope,
                                const std::vector<CurveTool>& tools) {
    bool usable = std::any_of(tools.begin(), tools.end(), [](const CurveTool& t) { return !t.enabled || t.enabled(); });
    return menus::submenu(
        icon, name, "",
        [scope, tools](rack::ui::Menu* sub) {
            sub->addChild(menus::label(scope));
            for (const CurveTool& tool : tools)
                sub->addChild(toolRow(tool));
        },
        !usable);
}

} // namespace

void appendCurveTitle(rack::ui::Menu* menu, const CurveToolboxHost& host, const CurveMenu& about) {
    std::string where = scopeOf(host);
    if (about.forPoint)
        where = "point";
    else if (about.spot.pick && !(host.picked && host.picked().stretch()))
        where = about.spot.name;
    std::string text = about.name.empty() ? where : about.name + " \u00b7 " + rack::string::lowercase(where);
    menu->addChild(about.color ? menus::title(text, about.color) : menus::label(text));
}

void appendCurveTools(rack::ui::Menu* menu, EditorContext& ctx, const CurveToolboxHost& host, const CurveMenu& about) {
    bool stretch = host.picked && host.picked().stretch();
    std::string scope = scopeOf(host);
    CurveToolboxHost h = host;
    if (ShapeSpot spot = about.spot; !stretch && spot.pick)
        h.shape = [host, spot](curveEdits::ShapeKind kind) {
            if (host.settle)
                host.settle();
            spot.pick();
            if (host.shape)
                host.shape(kind);
        };
    std::vector<std::vector<CurveTool>> groups = curveTools(ctx, h);
    menu->addChild(menus::separator());
    if (about.forPoint)
        menu->addChild(toolSubmenu(kWobble, "Shape", scope, groups[kShapeGroup]));
    else
        for (const CurveTool& shape : groups[kShapeGroup])
            menu->addChild(toolRow(shape));
    if (!about.forPoint)
        menu->addChild(menus::separator());
    menu->addChild(toolSubmenu(kSmooth, "Adjust", scope, groups[kChangeGroup]));
    if (!about.forPoint)
        menu->addChild(toolSubmenu(kCurved, "Point type", scope, groups[kKindGroup]));
    menu->addChild(menus::separator());
    for (const CurveTool& tool : groups[kClipboardGroup])
        menu->addChild(toolRow(tool));
    menu->addChild(menus::separator());
}

CurveToolbox::CurveToolbox(EditorContext& ctx, CurveToolboxHost h) : ctx(ctx), host(std::move(h)) {
    ToolButton::Options back;
    back.text = host.backLabel;
    back.paths = host.backPaths;
    back.tooltip = host.backTooltip;
    back.action = [this] {
        if (host.back)
            host.back();
    };
    backButton = new ToolButton(back);
    addChild(backButton);
    if (host.title) {
        ToolButton::Options title;
        title.tooltip = "The curve you edit: click to pick another, set its range or add a note curve";
        title.caret = true;
        title.leftAligned = true;
        title.action = [this] {
            if (host.pickTitle)
                host.pickTitle();
        };
        titleButton = new ToolButton(title);
        addChild(titleButton);
    }

    for (std::vector<CurveTool>& specs : curveTools(ctx, host)) {
        Group group;
        for (CurveTool& spec : specs) {
            ToolButton::Options o;
            o.paths = spec.paths;
            o.tooltip = spec.tooltip;
            o.action = spec.action;
            o.active = spec.active;
            o.enabled = spec.enabled;
            Item item{new ToolButton(o), std::move(spec)};
            addChild(item.button);
            group.items.push_back(std::move(item));
        }
        groups.push_back(std::move(group));
    }

    ToolButton::Options more;
    more.icon = Icon::More;
    more.tooltip = "More curve tools";
    more.action = [this] { openMore(); };
    moreButton = new ToolButton(more);
    addChild(moreButton);
}

void CurveToolbox::layout(float width, float size) {
    box.size = rack::math::Vec(width, size);
    // An editor that is always a curve editor has nothing to go back to: no back button.
    bool hasBack = !host.backLabel.empty();
    backButton->visible = hasBack;
    float backSize = host.backPaths ? size : kBackWidth;
    float backWidth = hasBack ? backSize : 0;
    backButton->box = rack::math::Rect(0, 0, backSize, size);
    if (titleButton) {
        titleButton->setText(host.title());
        titleButton->box = rack::math::Rect(backWidth + (hasBack ? 2 : 0), 0, kTitleWidth, size);
        backWidth += (hasBack ? 2 : 0) + kTitleWidth;
    }
    float x = backWidth + (backWidth > 0 ? kGroupGap : 0);
    // Which groups fit, keeping room for the "more" button when some don't. The tools always show.
    float needed = x;
    for (const Group& g : groups)
        needed += float(g.items.size()) * (size + 1) + kGroupGap;
    bool folding = needed > width;
    float limit = folding ? width - size - 2 : width;
    dividers.clear();
    bool anyFolded = false;
    float taken = x;
    for (GroupIndex gi : kFitOrder) {
        Group& g = groups[gi];
        float groupWidth = float(g.items.size()) * (size + 1);
        g.folded = gi != kToolGroup && taken + groupWidth > limit;
        anyFolded |= g.folded;
        if (!g.folded)
            taken += groupWidth + kGroupGap;
    }
    for (size_t gi = 0; gi < groups.size(); gi++) {
        Group& g = groups[gi];
        for (Item& item : g.items)
            item.button->visible = !g.folded;
        if (g.folded)
            continue;
        if (gi > 0)
            dividers.push_back(x - kGroupGap / 2);
        for (Item& item : g.items) {
            item.button->box = rack::math::Rect(x, 0, size, size);
            x += size + 1;
        }
        x += kGroupGap;
    }
    moreButton->visible = anyFolded;
    if (anyFolded) {
        moreButton->box = rack::math::Rect(x - kGroupGap + 3, 0, size, size);
        x = moreButton->box.getRight() + kGroupGap;
    }
    if (backWidth > 0)
        dividers.insert(dividers.begin(), backWidth + kGroupGap / 2);
    used = x - kGroupGap;
}

float CurveToolbox::fullWidth(float size) const {
    float width = (host.backLabel.empty() ? 0
                   : host.backPaths       ? size
                                          : kBackWidth) +
                  (titleButton ? kTitleWidth + 2 : 0) + kGroupGap;
    for (const Group& g : groups)
        width += float(g.items.size()) * (size + 1) + kGroupGap;
    return width;
}

std::string CurveToolbox::hint() const {
    const EditorState& s = ctx.state();
    // Over a button: what it would change, as the curve shows it.
    if (s.reachHint.from == this && !s.liveShape)
        for (const Group& g : groups)
            for (const Item& item : g.items)
                if (item.button->visible && item.button->isHovered() && item.tool.reach)
                    return item.tool.name + ": " + rack::string::lowercase(scopeOf(host));
    if (s.liveShape) {
        if (s.liveShape->noteCurve && !s.liveShape->notes.empty())
            return "Enter keeps it, Esc discards it. Click or box other notes to go on";
        return std::string("Enter keeps it, Esc discards it") +
               (curveEdits::shapeHasFades(s.liveShape->shape.kind) ? ". The dots set the fades" : "");
    }
    if (s.armedShape)
        return host.dragOver + " to place the " + curveEdits::shapeName(*s.armedShape);
    switch (s.tool) {
    case Tool::Draw:
    case Tool::Paint:
        return s.lineTool ? "Drag to draw a straight line" : "Draw on the curve. Shift: a straight line";
    case Tool::Erase:
        return "Sweep across points to remove them";
    default:
        break;
    }
    CurvePicked picked = host.picked ? host.picked() : CurvePicked();
    if (picked.part)
        return "Drag the box or Scale, or choose a shape or a change" +
               std::string(picked.points > 0 ? ". Shift+click takes a point out" : "");
    if (picked.points > 0)
        return scopeOf(host) + (picked.points == 1 ? " picked. Shift+click picks more"
                                                   : " picked. Shift+click adds one or takes one out");
    return host.idleHint.empty() ? host.dragOver + " to pick a part, or click to add a point" : host.idleHint;
}

void CurveToolbox::openMore() {
    rack::ui::Menu* menu = menus::open();
    for (const Group& g : groups) {
        if (!g.folded)
            continue;
        menu->addChild(menus::separator());
        for (const Item& item : g.items)
            menu->addChild(toolRow(item.tool));
    }
}

void CurveToolbox::step() {
    Widget::step();
    std::optional<curveEdits::Change> over;
    for (const Group& g : groups)
        for (const Item& item : g.items)
            if (item.button->visible && item.button->isHovered() && item.tool.reach &&
                (!item.tool.enabled || item.tool.enabled()))
                over = item.tool.reach;
    CurveReachHint& hint = ctx.state().reachHint;
    if (over)
        hint = CurveReachHint{this, EditorContext::now(), host.target, *over};
    else if (hint.from == this)
        hint = CurveReachHint();
}

void CurveToolbox::draw(const DrawArgs& args) {
    const theme::Palette& c = theme::colors();
    if (titleButton)
        titleButton->setText(host.title());
    for (float x : dividers) {
        nvgBeginPath(args.vg);
        nvgRect(args.vg, x, 3, 1, box.size.y - 6);
        nvgFillColor(args.vg, c.line1);
        nvgFill(args.vg);
    }
    Widget::draw(args);
    if (!host.hints || !ctx.module())
        return;
    // Whole or not at all: a cut sentence helps nobody.
    draw::TextStyle style{theme::fonts::ui(), theme::metrics::kTextRuler, ctx.state().liveShape ? c.queue : c.text1,
                          NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::string text = hint();
    if (used + kHintGap + draw::textWidth(args.vg, style, text) <= box.size.x)
        draw::text(args.vg, style, used + kHintGap, box.size.y / 2, text);
}

} // namespace tessera
