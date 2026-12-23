#include "Menus.hpp"

#include "../../model/TrackColors.hpp"
#include "../Theme.hpp"
#include "Draw.hpp"
#include "Icons.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace tessera::menus {

using rack::math::Rect;
using rack::math::Vec;
namespace metrics = theme::metrics;

namespace {

class Entry;

/// The menu itself: its card, and the column that lines the names up after the icons.
class PopupMenu : public rack::ui::Menu {
  public:
    void step() override;
    void draw(const DrawArgs& args) override;

    float textX = metrics::kMenuPadX; // where names start: after the icon column, when the menu has one
    const Entry* focused = nullptr;   // the row under the mouse or picked with the arrow keys
    bool placed = false;
    std::optional<Rect> anchor; // the control it belongs to (Anchor)

  private:
    /// Draws a row Rack made itself (its MIDI device list) in this menu's colours.
    void drawRackRow(NVGcontext* vg, const rack::ui::MenuItem& item);
    /// Shows a divider only between two groups.
    void tidySeparators();
};

draw::TextStyle textStyle(NVGcolor color, bool strong = false) {
    return {strong ? theme::fonts::uiStrong() : theme::fonts::ui(), metrics::kMenuText, color,
            NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
}

float widthOf(const std::string& text, bool strong = false) {
    return draw::textWidth(APP->window->vg, textStyle(theme::colors().text0, strong), text);
}

/// A command, choice or submenu row.
class Entry : public rack::ui::MenuItem {
  public:
    Row row;

    explicit Entry(Row r) : row(std::move(r)) {
        text = row.text;
        disabled = row.disabled;
    }

    PopupMenu* popup() const { return dynamic_cast<PopupMenu*>(parent); }

    /// The row needs the column before the names: an icon, a colour, or a tick with no icon to stand beside.
    bool usesColumn() const { return row.icon || row.color || row.picture || row.checked; }

    void step() override {
        PopupMenu* menu = popup();
        if (!menu) {
            stepInRack();
            return;
        }
        if (openAt >= 0 && rack::system::getTime() >= openAt) {
            openAt = -1;
            if (menu->focused == this)
                openChild();
        }
        std::string right = rightText = state();
        float width = menu->textX + widthOf(text) + metrics::kMenuPadX;
        if (!right.empty() || row.meter)
            width += metrics::kMenuGap + widthOf(right) + (row.meter ? metrics::kMenuMeter + metrics::kMenuGap : 0);
        if (row.build || (row.checked && (row.icon || row.color || row.picture)))
            width += metrics::kMenuMark;
        box.size = Vec(width, metrics::kMenuRow);
        Widget::step();
    }

    void draw(const DrawArgs& args) override {
        PopupMenu* menu = popup();
        if (!menu) {
            MenuItem::draw(args);
            if (row.color) {
                nvgBeginPath(args.vg);
                nvgCircle(args.vg, 13, box.size.y / 2, 4);
                nvgFillColor(args.vg, theme::rgb(*row.color));
                nvgFill(args.vg);
            }
            return;
        }
        NVGcontext* vg = args.vg;
        const theme::Palette& c = theme::colors();
        bool hot = !disabled && (menu->focused == this || menu->activeEntry == this);
        if (hot)
            draw::roundedRect(vg, Rect(4, 0, box.size.x - 8, box.size.y), metrics::kRadiusControl,
                              nvgTransRGBAf(c.accent, c.dark ? 0.3f : 0.22f));
        nvgSave(vg);
        if (disabled)
            nvgGlobalAlpha(vg, 0.4f);
        float mid = box.size.y / 2;
        bool on = row.checked && row.checked();
        auto mark = [&](const char* paths, float x, float size, NVGcolor ink) {
            draw::linePaths(vg, paths, Rect(x, mid - size / 2, size, size), ink);
        };
        NVGcolor ink = row.icon == icons::kDelete ? c.record : hot ? c.text0 : c.text1;
        if (row.color)
            draw::roundedRect(vg, Rect(metrics::kMenuPadX + 3, mid - 5, 10, 10), 3, theme::track(*row.color));
        else if (row.picture)
            row.picture(vg, Rect(metrics::kMenuPadX, 5, metrics::kMenuIcon, box.size.y - 10), ink);
        else if (row.icon)
            mark(row.icon, metrics::kMenuPadX, metrics::kMenuIcon, ink);
        else if (on)
            mark(icons::kCheck, metrics::kMenuPadX + 2, metrics::kMenuIcon - 4, c.accent);
        draw::text(vg, textStyle(c.text0), menu->textX, mid, text);
        float x = box.size.x - metrics::kMenuPadX;
        if (row.build) {
            mark(icons::kInto, x - 11, 12, ink);
            x -= metrics::kMenuMark;
        } else if (row.checked && (row.icon || row.color || row.picture)) {
            if (on)
                mark(icons::kCheck, x - 13, 13, c.accent);
            x -= metrics::kMenuMark;
        }
        draw::TextStyle side = textStyle(c.text1);
        side.align = NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE;
        std::string right = state();
        if (!right.empty())
            draw::text(vg, side, x, mid, right);
        if (row.meter)
            row.meter(vg, Rect(x - widthOf(right) - metrics::kMenuGap / 2 - metrics::kMenuMeter, mid - 2,
                               metrics::kMenuMeter, 4));
        nvgRestore(vg);
    }

    void onEnter(const EnterEvent& e) override {
        if (!popup())
            MenuItem::onEnter(e);
    }

    /// Picks the row once the mouse moves over it. A menu that opens under a resting mouse picks nothing by itself,
    /// and the arrow keys keep the row they reached.
    void onHover(const HoverEvent& e) override {
        MenuItem::onHover(e);
        PopupMenu* menu = popup();
        if (!menu || menu->focused == this || e.mouseDelta.isZero())
            return;
        menu->focused = this;
        if (menu->activeEntry == this)
            return;
        // On the way to an open submenu the mouse often crosses the rows below: wait a moment before closing it.
        if (menu->childMenu)
            openAt = rack::system::getTime() + kSwitchDelay;
        else
            openChild();
    }

    void onLeave(const LeaveEvent& e) override {
        PopupMenu* menu = popup();
        if (menu && menu->focused == this)
            menu->focused = nullptr;
        openAt = -1;
        MenuItem::onLeave(e);
    }

    void onDragDrop(const DragDropEvent& e) override {
        // A click on a row with a submenu opens it at once instead of closing the menu.
        if (popup() && row.build) {
            if (e.origin == this)
                openChild();
            return;
        }
        MenuItem::onDragDrop(e);
    }

    void onAction(const ActionEvent& e) override {
        if (row.action)
            row.action();
        if (row.keepOpen)
            e.unconsume();
    }

    rack::ui::Menu* createChildMenu() override {
        if (!row.build)
            return nullptr;
        rack::ui::Menu* menu = popup() ? new PopupMenu : new rack::ui::Menu;
        row.build(menu);
        return menu;
    }

    /// Shows this row's submenu beside it, and closes a neighbour's.
    void openChild() {
        PopupMenu* menu = popup();
        if (!menu || (menu->activeEntry == this && menu->childMenu))
            return;
        rack::ui::Menu* child = disabled ? nullptr : createChildMenu();
        menu->activeEntry = child ? this : nullptr;
        if (child)
            child->box.pos = menu->box.pos.plus(Vec(menu->box.size.x - 3, box.pos.y - metrics::kMenuPadY));
        menu->setChildMenu(child);
    }

  private:
    std::string state() const { return row.rightNow ? row.rightNow() : row.right; }

    static constexpr double kSwitchDelay = 0.16;

    /// Puts the tick, arrow and colour where Rack's own menu rows have them.
    void stepInRack() {
        if (row.color && !indented) {
            text = "     " + text;
            indented = true;
        }
        rightText = state();
        auto append = [&](const char* mark) { rightText += (rightText.empty() ? "" : "  ") + std::string(mark); };
        if (row.checked && row.checked())
            append(CHECKMARK_STRING);
        if (row.build)
            append(RIGHT_ARROW);
        MenuItem::step();
    }

    double openAt = -1; // when a submenu waiting for the mouse to rest opens
    bool indented = false;
};

/// A title, a group's heading or an explanation.
class Label : public rack::ui::MenuLabel {
  public:
    std::optional<uint32_t> color;
    bool quiet = false;

    void step() override {
        if (!dynamic_cast<PopupMenu*>(parent)) {
            MenuLabel::step();
            return;
        }
        bool top = isTitle();
        float width = widthOf(text, !quiet);
        float height = top ? metrics::kMenuTitleRow : metrics::kMenuRow - 2;
        if (width > metrics::kMenuWrap) {
            NVGcontext* vg = APP->window->vg;
            draw::TextStyle s = style();
            float bounds[4] = {0, 0, 0, height};
            if (s.font && s.font->handle >= 0) {
                nvgSave(vg);
                nvgFontFaceId(vg, s.font->handle);
                nvgFontSize(vg, s.size);
                nvgTextLetterSpacing(vg, 0);
                nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_TOP);
                nvgTextBoxBounds(vg, 0, 0, metrics::kMenuWrap, text.c_str(), nullptr, bounds);
                nvgRestore(vg);
            }
            height = bounds[3] - bounds[1] + 10;
            width = metrics::kMenuWrap;
        }
        box.size = Vec(width + 2 * metrics::kMenuPadX + (color ? 18 : 0), height);
        Widget::step();
    }

    void draw(const DrawArgs& args) override {
        if (!dynamic_cast<PopupMenu*>(parent)) {
            MenuLabel::draw(args);
            return;
        }
        float x = metrics::kMenuPadX;
        if (color) {
            draw::roundedRect(args.vg, Rect(x, box.size.y / 2 - 5, 10, 10), 3, theme::track(*color));
            x += 18;
        }
        draw::TextStyle s = style();
        if (widthOf(text, !quiet) > metrics::kMenuWrap) {
            s.align = NVG_ALIGN_LEFT | NVG_ALIGN_TOP;
            draw::textBox(args.vg, s, x, 4, metrics::kMenuWrap, text);
        } else {
            draw::text(args.vg, s, x, box.size.y / 2, text);
        }
    }

  private:
    bool isTitle() const { return !quiet && parent && parent->children.front() == this; }

    draw::TextStyle style() const {
        const theme::Palette& c = theme::colors();
        draw::TextStyle s = textStyle(isTitle() ? c.text0 : c.text1, !quiet);
        if (!isTitle())
            s.size = metrics::kMenuSmallText;
        return s;
    }
};

/// A thin line between groups.
class Separator : public rack::ui::MenuSeparator {
  public:
    void draw(const DrawArgs& args) override {
        if (!dynamic_cast<PopupMenu*>(parent)) {
            MenuSeparator::draw(args);
            return;
        }
        nvgBeginPath(args.vg);
        nvgRect(args.vg, 0, std::floor(box.size.y / 2), box.size.x, 1);
        nvgFillColor(args.vg, theme::colors().line1);
        nvgFill(args.vg);
    }
};

/// The track colours, two rows of eight.
class Swatches : public rack::ui::MenuEntry {
  public:
    std::function<bool(uint32_t)> isCurrent;
    std::function<void(uint32_t)> pick;

    Swatches() { box.size = Vec(2 * metrics::kMenuPadX + kColumns * kCell, 2 * kCell + 6); }

    void draw(const DrawArgs& args) override {
        const theme::Palette& c = theme::colors();
        for (int i = 0; i < 16; i++) {
            Rect cell = cellRect(i);
            draw::roundedRect(args.vg, cell.grow(Vec(-3, -3)), 5, theme::track(kTrackColors[i]));
            if (isCurrent && isCurrent(kTrackColors[i]))
                draw::roundedRectStroke(args.vg, cell.grow(Vec(-1, -1)), 7, c.text0, 1.5f);
            else if (i == hovered)
                draw::roundedRectStroke(args.vg, cell.grow(Vec(-1, -1)), 7, c.text2, 1.5f);
        }
    }

    void onHover(const HoverEvent& e) override {
        hovered = -1;
        for (int i = 0; i < 16; i++)
            if (cellRect(i).contains(e.pos))
                hovered = i;
        MenuEntry::onHover(e);
    }

    void onLeave(const LeaveEvent& e) override {
        hovered = -1;
        MenuEntry::onLeave(e);
    }

    void onDragDrop(const DragDropEvent& e) override {
        if (e.origin != this || hovered < 0)
            return;
        auto chosen = pick;
        uint32_t color = kTrackColors[hovered];
        if (auto* overlay = getAncestorOfType<rack::ui::MenuOverlay>())
            overlay->requestDelete();
        if (chosen)
            chosen(color);
    }

  private:
    static constexpr int kColumns = 8;
    static constexpr float kCell = 24;

    Rect cellRect(int i) const {
        return Rect(metrics::kMenuPadX + float(i % kColumns) * kCell, 3 + float(i / kColumns) * kCell, kCell, kCell);
    }

    int hovered = -1;
};

void PopupMenu::tidySeparators() {
    Widget* waiting = nullptr;
    bool any = false;
    for (Widget* child : children) {
        if (auto* line = dynamic_cast<rack::ui::MenuSeparator*>(child)) {
            line->visible = false;
            if (any)
                waiting = line;
        } else if (child->isVisible()) {
            if (waiting)
                waiting->visible = true;
            waiting = nullptr;
            any = true;
        }
    }
}

void PopupMenu::step() {
    tidySeparators();
    bool column = false;
    for (Widget* child : children)
        if (auto* entry = dynamic_cast<Entry*>(child))
            column = column || entry->usesColumn();
    textX = metrics::kMenuPadX + (column ? metrics::kMenuIcon + metrics::kMenuIconGap : 0);
    Widget::step();
    // Rack's own layout, with room around the rows and text fields kept off the edges.
    float width = metrics::kMenuMinWidth, y = metrics::kMenuPadY;
    for (Widget* child : children) {
        if (!child->isVisible())
            continue;
        bool field = dynamic_cast<rack::ui::TextField*>(child) || dynamic_cast<rack::ui::Slider*>(child);
        float inset = field ? metrics::kMenuPadX : 0;
        child->box.pos = Vec(inset, y + (field ? 2 : 0));
        y += child->box.size.y + (field ? 6 : 0);
        width = std::max(width, child->box.size.x + 2 * inset);
    }
    box.size = Vec(std::ceil(width), y + metrics::kMenuPadY);
    for (Widget* child : children)
        child->box.size.x = box.size.x - 2 * child->box.pos.x;
    // A submenu with no room on the right opens on the left, instead of over its own parent.
    if (!placed && parentMenu && parent && parent->box.size.x > 0) {
        placed = true;
        if (box.getRight() > parent->box.size.x)
            box.pos.x = std::max(0.f, parentMenu->box.pos.x - box.size.x + 3);
    }
    if (anchor) {
        float under = anchor->getBottom() + 2;
        bool fits = under + box.size.y <= APP->scene->box.size.y || anchor->pos.y < box.size.y;
        box.pos = Vec(anchor->pos.x, fits ? under : anchor->pos.y - 2 - box.size.y);
        anchor.reset(); // from here on it may scroll
    }
    // Inside the window. A menu taller than it scrolls between its two ends.
    box = box.nudge(Rect(Vec(), APP->scene->box.size));
}

void PopupMenu::draw(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    constexpr float kBlur = 18, kDrop = 6;
    NVGpaint shadow = nvgBoxGradient(vg, 0, kDrop, box.size.x, box.size.y, metrics::kMenuRadius, kBlur,
                                     nvgRGBAf(0, 0, 0, c.dark ? 0.45f : 0.25f), nvgRGBAf(0, 0, 0, 0));
    nvgBeginPath(vg);
    nvgRect(vg, -kBlur, -kBlur, box.size.x + 2 * kBlur, box.size.y + 2 * kBlur + kDrop);
    nvgFillPaint(vg, shadow);
    nvgFill(vg);
    Rect card(0, 0, box.size.x, box.size.y);
    draw::roundedRect(vg, card, metrics::kMenuRadius, c.dark ? nvgLerpRGBA(c.bg0, c.ground, 0.6f) : c.bg1);
    draw::roundedRectStroke(vg, card.grow(Vec(-0.5f, -0.5f)), metrics::kMenuRadius, c.line2, 1);
    for (Widget* child : children) {
        if (!child->isVisible())
            continue;
        auto* item = dynamic_cast<rack::ui::MenuItem*>(child);
        if (item && !dynamic_cast<Entry*>(item))
            drawRackRow(vg, *item);
        else
            drawChild(child, args);
    }
}

void PopupMenu::drawRackRow(NVGcontext* vg, const rack::ui::MenuItem& item) {
    const theme::Palette& c = theme::colors();
    float mid = item.box.getCenter().y;
    if (!item.disabled && (APP->event->hoveredWidget == &item || activeEntry == &item))
        draw::roundedRect(vg, Rect(4, item.box.pos.y, box.size.x - 8, item.box.size.y), metrics::kRadiusControl,
                          nvgTransRGBAf(c.accent, c.dark ? 0.3f : 0.22f));
    draw::text(vg, textStyle(item.disabled ? c.text2 : c.text0), textX, mid, item.text);
    draw::TextStyle side = textStyle(c.text1);
    side.align = NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE;
    draw::text(vg, side, box.size.x - metrics::kMenuPadX, mid, item.rightText);
}

/// The innermost open menu: the one the arrow keys act on.
PopupMenu* innermost(rack::ui::MenuOverlay* overlay) {
    PopupMenu* found = nullptr;
    for (rack::widget::Widget* child : overlay->children)
        if (auto* menu = dynamic_cast<PopupMenu*>(child); menu && !menu->parentMenu)
            found = menu;
    while (found && found->childMenu) {
        auto* child = dynamic_cast<PopupMenu*>(found->childMenu);
        // A submenu opened by the mouse passing over its row gets the keys only once something in it is picked.
        if (!child || (!child->focused && found->focused))
            break;
        found = child;
    }
    return found;
}

/// The rows the arrow keys stop at.
std::vector<Entry*> rowsOf(PopupMenu* menu) {
    std::vector<Entry*> rows;
    for (rack::widget::Widget* child : menu->children)
        if (auto* entry = dynamic_cast<Entry*>(child); entry && entry->isVisible() && !entry->disabled)
            rows.push_back(entry);
    return rows;
}

} // namespace

namespace {
std::optional<Rect> anchorNow; // UI thread only
}

Anchor::Anchor(Rect control) { anchorNow = control; }
Anchor::~Anchor() { anchorNow.reset(); }

rack::ui::Menu* open() {
    auto* menu = new PopupMenu;
    menu->anchor = anchorNow;
    menu->box.pos = APP->scene->mousePos;
    auto* overlay = new rack::ui::MenuOverlay;
    overlay->addChild(menu);
    APP->scene->addChild(overlay);
    return menu;
}

rack::ui::MenuLabel* label(const std::string& text) {
    auto* l = new Label;
    l->text = text;
    return l;
}

rack::ui::MenuLabel* title(const std::string& text, uint32_t color) {
    auto* l = new Label;
    l->text = text;
    l->color = color;
    return l;
}

rack::ui::MenuLabel* hint(const std::string& text) {
    auto* l = new Label;
    l->text = text;
    l->quiet = true;
    return l;
}

rack::ui::MenuEntry* separator() { return new Separator; }

rack::ui::MenuItem* row(Row row) { return new Entry(std::move(row)); }

rack::ui::MenuItem* item(const char* icon, const std::string& text, const std::string& right,
                         std::function<void()> action, bool disabled) {
    Row r;
    r.icon = icon;
    r.text = text;
    r.right = right;
    r.action = std::move(action);
    r.disabled = disabled;
    return row(std::move(r));
}

rack::ui::MenuItem* item(const std::string& text, const std::string& right, std::function<void()> action,
                         bool disabled) {
    return item(nullptr, text, right, std::move(action), disabled);
}

rack::ui::MenuItem* check(const char* icon, const std::string& text, const std::string& right,
                          std::function<bool()> checked, std::function<void()> action, bool disabled, bool keepOpen) {
    Row r;
    r.icon = icon;
    r.text = text;
    r.right = right;
    r.checked = std::move(checked);
    r.action = std::move(action);
    r.disabled = disabled;
    r.keepOpen = keepOpen;
    return row(std::move(r));
}

rack::ui::MenuItem* check(const std::string& text, const std::string& right, std::function<bool()> checked,
                          std::function<void()> action, bool disabled, bool keepOpen) {
    return check(nullptr, text, right, std::move(checked), std::move(action), disabled, keepOpen);
}

rack::ui::MenuItem* toggle(const char* icon, const std::string& text, const std::string& right,
                           std::function<bool()> isOn, std::function<void(bool)> set) {
    return check(icon, text, right, isOn, [isOn, set] { set(!isOn()); });
}

rack::ui::MenuItem* submenu(const char* icon, const std::string& text, const std::string& right, Build build,
                            bool disabled) {
    Row r;
    r.icon = icon;
    r.text = text;
    r.right = right;
    r.build = std::move(build);
    r.disabled = disabled;
    return row(std::move(r));
}

rack::ui::MenuItem* submenu(const std::string& text, const std::string& right, Build build, bool disabled) {
    return submenu(nullptr, text, right, std::move(build), disabled);
}

rack::ui::MenuItem* dot(const std::string& text, uint32_t color, bool checked, std::function<void()> action,
                        const std::string& right) {
    Row r;
    r.text = text;
    r.right = right;
    r.color = color;
    r.checked = [checked] { return checked; };
    r.action = std::move(action);
    return row(std::move(r));
}

rack::ui::MenuEntry* swatches(std::function<bool(uint32_t)> isCurrent, std::function<void(uint32_t)> pick) {
    auto* s = new Swatches;
    s->isCurrent = std::move(isCurrent);
    s->pick = std::move(pick);
    return s;
}

rack::ui::MenuOverlay* openMenu() {
    for (auto it = APP->scene->children.rbegin(); it != APP->scene->children.rend(); ++it) {
        auto* overlay = dynamic_cast<rack::ui::MenuOverlay*>(*it);
        if (overlay && overlay->isVisible() && *it != APP->scene->browser)
            return overlay;
    }
    return nullptr;
}

bool handleKey(rack::ui::MenuOverlay* overlay, int key) {
    PopupMenu* menu = overlay ? innermost(overlay) : nullptr;
    if (!menu)
        return false;
    std::vector<Entry*> rows = rowsOf(menu);
    auto at = std::find(rows.begin(), rows.end(), menu->focused);
    Entry* current = at == rows.end() ? nullptr : *at;
    auto focus = [&](PopupMenu* in, const Entry* entry) {
        in->focused = entry;
        if (in->activeEntry != entry) {
            in->activeEntry = nullptr;
            in->setChildMenu(nullptr);
        }
    };
    auto enter = [&] {
        current->openChild();
        if (auto* child = dynamic_cast<PopupMenu*>(menu->childMenu)) {
            std::vector<Entry*> inside = rowsOf(child);
            if (!inside.empty())
                child->focused = inside.front();
        }
    };
    switch (key) {
    case GLFW_KEY_DOWN:
    case GLFW_KEY_UP: {
        if (rows.empty())
            return true;
        int count = int(rows.size()), step = key == GLFW_KEY_DOWN ? 1 : -1;
        int now = current ? int(at - rows.begin()) : (step > 0 ? -1 : 0);
        focus(menu, rows[size_t((now + step + count) % count)]);
        return true;
    }
    case GLFW_KEY_HOME:
    case GLFW_KEY_END:
        if (!rows.empty())
            focus(menu, key == GLFW_KEY_HOME ? rows.front() : rows.back());
        return true;
    case GLFW_KEY_RIGHT:
        if (current && current->row.build)
            enter();
        return true;
    case GLFW_KEY_LEFT:
        if (auto* outer = dynamic_cast<PopupMenu*>(menu->parentMenu)) {
            const Entry* from = dynamic_cast<const Entry*>(outer->activeEntry);
            outer->activeEntry = nullptr;
            outer->setChildMenu(nullptr);
            outer->focused = from;
        }
        return true;
    case GLFW_KEY_ENTER:
    case GLFW_KEY_KP_ENTER:
        if (current && current->row.build)
            enter();
        else if (current)
            current->doAction();
        return true;
    default:
        return false;
    }
}

} // namespace tessera::menus
