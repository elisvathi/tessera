#include "CurveToolbox.hpp"

#include "../Theme.hpp"
#include "../interaction/Shortcuts.hpp"
#include "Draw.hpp"

namespace tessera {

namespace {

// The icons, drawn on a 20 x 20 grid (draw::linePaths); the same drawings as the design's mockup.
constexpr const char* kSelect = "M5 3L5 16L8.5 12.5L11 17.5L13 16.6L10.6 11.6L15 11.6Z";
constexpr const char* kDraw = "M4 16L5 12L13 4L16 7L8 15Z|M11.5 5.5L14.5 8.5";
constexpr const char* kLine = "M4.5 15.5L15.5 4.5|O4 16 1|O16 4 1";
constexpr const char* kErase = "M8 17L3.5 12.5L11 5L16.5 10.5L10 17Z|M7.2 8.8L12.7 14.3|M10 17L17 17";
constexpr const char* kWobble = "M2 10Q4.25 4 6.5 10T11 10T15.5 10T18 8";
constexpr const char* kRamp = "M3 15L7 15L13 5L17 5";
constexpr const char* kSwell = "M2 15C7 15 7 4.5 10 4.5C13 4.5 13 15 18 15";
constexpr const char* kSteps = "M3 15L6.5 15L6.5 11.5L10 11.5L10 8L13.5 8L13.5 4.5L17 4.5";
constexpr const char* kJitter = "M2 11L4.5 7L7 13L9.5 5.5L12 12.5L14.5 8L18 10";
constexpr const char* kSmooth = "M2 13L5 7L8 13L11 7|M11 10C13 10 14 10 18 10";
constexpr const char* kSimplify = "M3 14L10 6L17 14|O3 14 1|O10 6 1|O17 14 1";
constexpr const char* kQuantize = "M4 3.5L4 16.5|M10 3.5L10 16.5|M16 3.5L16 16.5|O10 8 1|O16 12 1";
constexpr const char* kReverse = "M3 7L17 7|M13.5 3.5L17 7L13.5 10.5|M17 13L3 13|M6.5 9.5L3 13L6.5 16.5";
constexpr const char* kInvert = "M7 3L7 17|M3.5 6.5L7 3L10.5 6.5|M13 17L13 3|M9.5 13.5L13 17L16.5 13.5";
constexpr const char* kHold = "M3 14L9 14L9 6L17 6|O9 14 1";
constexpr const char* kStraight = "M3 14L17 6|O3 14 1";
constexpr const char* kCurved = "M3 14C10 14 10 6 17 6|O3 14 1";
constexpr const char* kCopy = "M7 7h9v9h-9z|M4 13V4h9";
constexpr const char* kPaste = "M6 4h8v13h-8z|M8 3h4v3h-4z|M8.5 10h3|M8.5 13h3";
constexpr const char* kClear = "M5 5L15 15|M15 5L5 15";

constexpr float kGroupGap = 9; // room for the divider between groups
constexpr float kBackWidth = 46;
constexpr float kTitleWidth = 82;
constexpr float kHintGap = 14;

} // namespace

CurveToolbox::CurveToolbox(EditorContext& ctx, CurveToolboxHost h) : ctx(ctx), host(std::move(h)) {
    EditorContext* c = &ctx;
    ToolButton::Options back;
    back.text = host.backLabel;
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

    auto tool = [this, c](Tool t, bool line) {
        return [this, c, t, line] {
            if (host.settle)
                host.settle();
            c->state().tool = t;
            c->state().lineTool = line;
        };
    };
    auto isTool = [c](Tool t, bool line) {
        return [c, t, line] { return c->state().tool == t && c->state().lineTool == line; };
    };
    auto points = [this] { return (host.hasPoints && host.hasPoints()) || (host.hasPart && host.hasPart()); };
    auto change = [this](curveEdits::Change ch) {
        return [this, ch] {
            if (host.change)
                host.change(ch);
        };
    };

    Group tools;
    add(tools, kSelect, "Select",
        withShortcut("Select: drag across the curve to pick a part of it; click points to pick them",
                     Action::ToolPointer),
        tool(Tool::Pointer, false), isTool(Tool::Pointer, false));
    add(tools, kDraw, "Draw",
        withShortcut("Draw: draw freehand; it becomes a few clean points. Shift: a straight line", Action::ToolDraw),
        tool(Tool::Draw, false), isTool(Tool::Draw, false));
    add(tools, kLine, "Line", "Line: a straight line from where you press to where you let go", tool(Tool::Draw, true),
        isTool(Tool::Draw, true));
    add(tools, kErase, "Erase", withShortcut("Erase: sweep across points to remove them", Action::ToolErase),
        tool(Tool::Erase, false), isTool(Tool::Erase, false));
    groups.push_back(std::move(tools));

    using Sk = curveEdits::ShapeKind;
    auto placeShape = [this](Sk kind) {
        return [this, kind] {
            if (host.shape)
                host.shape(kind);
        };
    };
    auto isShape = [c](Sk kind) {
        return [c, kind] {
            const EditorState& s = c->state();
            return (s.armedShape && *s.armedShape == kind) || (s.liveShape && s.liveShape->shape.kind == kind);
        };
    };
    Group shapes;
    add(shapes, kWobble, "Wobble",
        "Wobble on the part you picked (or drag across to place it): depth, speed and fades are handles",
        placeShape(Sk::Wobble), isShape(Sk::Wobble));
    add(shapes, kRamp, "Ramp", "Ramp: a rise across the part; drag Depth down for a fall", placeShape(Sk::Ramp),
        isShape(Sk::Ramp));
    add(shapes, kSwell, "Swell", "Swell: up and back down across the part; drag Depth down for a dip",
        placeShape(Sk::Swell), isShape(Sk::Swell));
    add(shapes, kSteps, "Steps", "Steps: stairs across the part; the speed handle sets how many", placeShape(Sk::Steps),
        isShape(Sk::Steps));
    add(shapes, kJitter, "Jitter", "Jitter: a random wander; the speed handle sets how often it changes",
        placeShape(Sk::Jitter), isShape(Sk::Jitter));
    groups.push_back(std::move(shapes));

    using Ch = curveEdits::Change;
    Group changes;
    add(changes, kSmooth, "Smooth", "Smooth: softens sharp corners in the part (or the whole curve)",
        change(Ch::Smooth), nullptr, points);
    add(changes, kSimplify, "Simplify", "Simplify: fewer points, same shape", change(Ch::Simplify), nullptr, points);
    add(changes, kQuantize, "Quantize", withShortcut("Quantize: moves the points onto the grid", Action::Quantize),
        change(Ch::Quantize), nullptr, points);
    add(changes, kReverse, "Reverse", "Reverse: plays the part backwards", change(Ch::Reverse), nullptr, points);
    add(changes, kInvert, "Invert", "Invert: turns the part upside down within its range", change(Ch::Invert), nullptr,
        points);
    groups.push_back(std::move(changes));

    Group kinds;
    add(kinds, kHold, "Hold", "Hold: the points in the part hold until the next one", change(Ch::Hold), nullptr,
        points);
    add(kinds, kStraight, "Straight", "Straight: the points in the part go straight to the next one",
        change(Ch::Straight), nullptr, points);
    add(kinds, kCurved, "Curved", "Curved: the points in the part ease into the next one", change(Ch::Curved), nullptr,
        points);
    groups.push_back(std::move(kinds));

    Group shape;
    add(
        shape, kCopy, "Copy shape",
        "Copy shape: copies the part (or the whole curve) as a shape you can paste on any part of any curve",
        [this] {
            if (host.copy)
                host.copy();
        },
        nullptr, points);
    add(
        shape, kPaste, "Paste shape", "Paste shape: fits the copied shape into the part you picked",
        [this] {
            if (host.paste)
                host.paste();
        },
        nullptr, [this, c] { return !c->state().copiedShape.empty() && host.hasPart && host.hasPart(); });
    add(shape, kClear, "Clear", "Clear: removes the points in the part (or all of them)", change(Ch::Clear), nullptr,
        points);
    groups.push_back(std::move(shape));

    ToolButton::Options more;
    more.icon = Icon::More;
    more.tooltip = "More curve tools";
    more.action = [this] { openMore(); };
    moreButton = new ToolButton(more);
    addChild(moreButton);
}

CurveToolbox::Item CurveToolbox::add(Group& group, const char* paths, const std::string& name,
                                     const std::string& tooltip, std::function<void()> action,
                                     std::function<bool()> active, std::function<bool()> enabled) {
    ToolButton::Options o;
    o.paths = paths;
    o.tooltip = tooltip;
    o.action = action;
    o.active = std::move(active);
    o.enabled = enabled;
    Item item{new ToolButton(o), name, std::move(action), std::move(enabled)};
    addChild(item.button);
    group.items.push_back(item);
    return item;
}

void CurveToolbox::layout(float width, float size) {
    box.size = rack::math::Vec(width, size);
    // An editor that is always a curve editor has nothing to go back to: no back button.
    bool hasBack = !host.backLabel.empty();
    backButton->visible = hasBack;
    float backWidth = hasBack ? kBackWidth : 0;
    backButton->box = rack::math::Rect(0, 0, kBackWidth, size);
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
    bool foldRest = false;
    for (size_t gi = 0; gi < groups.size(); gi++) {
        Group& g = groups[gi];
        float groupWidth = float(g.items.size()) * (size + 1);
        g.folded = gi > 0 && (foldRest || x + groupWidth > limit);
        foldRest |= g.folded;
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
    moreButton->visible = foldRest;
    if (foldRest) {
        moreButton->box = rack::math::Rect(x - kGroupGap + 3, 0, size, size);
        x = moreButton->box.getRight() + kGroupGap;
    }
    if (backWidth > 0)
        dividers.insert(dividers.begin(), backWidth + kGroupGap / 2);
    used = x - kGroupGap;
}

float CurveToolbox::fullWidth(float size) const {
    float width = (host.backLabel.empty() ? 0 : kBackWidth) + (titleButton ? kTitleWidth + 2 : 0) + kGroupGap;
    for (const Group& g : groups)
        width += float(g.items.size()) * (size + 1) + kGroupGap;
    return width;
}

std::string CurveToolbox::hint() const {
    const EditorState& s = ctx.state();
    if (s.liveShape)
        return "Drag the yellow handles, the edges or the shape itself. Click outside it to keep it, Esc to drop it";
    if (s.armedShape)
        return std::string("Drag across the curve to place the ") + curveEdits::shapeName(*s.armedShape);
    switch (s.tool) {
    case Tool::Draw:
    case Tool::Paint:
        return s.lineTool ? "Drag to draw a straight line" : "Draw on the curve. Shift: a straight line";
    case Tool::Erase:
        return "Sweep across points to remove them";
    default:
        break;
    }
    if (host.hasPart && host.hasPart())
        return "Now choose a shape or a change, or drag Scale and Offset";
    return host.idleHint.empty() ? "Drag across the curve to pick a part, or click to add a point" : host.idleHint;
}

void CurveToolbox::openMore() {
    rack::ui::Menu* menu = rack::createMenu();
    for (const Group& g : groups) {
        if (!g.folded)
            continue;
        if (menu->children.size() > 0)
            menu->addChild(new rack::ui::MenuSeparator);
        for (const Item& item : g.items) {
            auto* entry = rack::createMenuItem(item.name, "", item.action);
            entry->disabled = item.enabled && !item.enabled();
            menu->addChild(entry);
        }
    }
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
