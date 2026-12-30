#pragma once

#include <rack.hpp>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

/// Tessera's menus (docs/DECISIONS.md §222): one look in every colour scheme, with an icon or a check mark before each
/// name, dividers between groups, and the arrow keys. The functions mirror Rack's own menu helpers. Inside one of
/// Rack's menus (a module's right-click menu) the same rows draw the way Rack does, so both kinds stay whole.
namespace tessera::menus {

using Build = std::function<void(rack::ui::Menu*)>;

/// Everything a row can have. The helpers below fill in the usual kinds.
struct Row {
    const char* icon = nullptr; // icons::
    std::string text;
    std::string right;                                                      // its shortcut, or a word on its state
    std::function<std::string()> rightNow{};                                // the same, read every frame
    std::optional<uint32_t> color{};                                        // a colour dot in the icon's place
    std::function<void(NVGcontext*, rack::math::Rect, NVGcolor)> picture{}; // or a drawing there
    std::function<void(NVGcontext*, rack::math::Rect)> meter{};             // drawn before `right`, kMenuMeter wide
    std::function<bool()> checked{};                                        // ticked while true
    std::function<void()> action{};
    Build build{};         // opens a submenu
    bool disabled = false; // greyed out
    bool keepOpen = false; // a click leaves the menu open
};
rack::ui::MenuItem* row(Row row);

/// Opens an empty menu at the mouse.
rack::ui::Menu* open();

/// While it lives, menus open under `control` (in window coordinates) like a dropdown, or above it when there is no
/// room, instead of at the mouse: they never cover what was clicked.
class Anchor {
  public:
    explicit Anchor(rack::math::Rect control);
    ~Anchor();
    Anchor(const Anchor&) = delete;
    Anchor& operator=(const Anchor&) = delete;
};

/// A line of text. The first one in a menu is its title; later ones head a group.
rack::ui::MenuLabel* label(const std::string& text);
/// A menu's title with the colour of the track or clip it belongs to.
rack::ui::MenuLabel* title(const std::string& text, uint32_t color);
/// A quiet sentence that explains the rows near it. Long ones wrap.
rack::ui::MenuLabel* hint(const std::string& text);

/// A divider. One at an end of the menu, or next to another, hides itself.
rack::ui::MenuEntry* separator();

/// A command. `right` is its shortcut, or a word on its state.
rack::ui::MenuItem* item(const std::string& text, const std::string& right, std::function<void()> action,
                         bool disabled = false);
rack::ui::MenuItem* item(const char* icon, const std::string& text, const std::string& right,
                         std::function<void()> action, bool disabled = false);

/// A choice or a switch, ticked while `checked` is true. With `keepOpen` a click leaves the menu open.
rack::ui::MenuItem* check(const std::string& text, const std::string& right, std::function<bool()> checked,
                          std::function<void()> action, bool disabled = false, bool keepOpen = false);
rack::ui::MenuItem* check(const char* icon, const std::string& text, const std::string& right,
                          std::function<bool()> checked, std::function<void()> action, bool disabled = false,
                          bool keepOpen = false);

/// A switch: `set` gets the opposite of what `isOn` says.
rack::ui::MenuItem* toggle(const char* icon, const std::string& text, const std::string& right,
                           std::function<bool()> isOn, std::function<void(bool)> set);

/// A row that opens a menu of its own, filled by `build`. `right` says what is set in there.
rack::ui::MenuItem* submenu(const std::string& text, const std::string& right, Build build, bool disabled = false);
rack::ui::MenuItem* submenu(const char* icon, const std::string& text, const std::string& right, Build build,
                            bool disabled = false);

/// A row with a colour dot, such as a track in a list.
rack::ui::MenuItem* dot(const std::string& text, uint32_t color, bool checked, std::function<void()> action,
                        const std::string& right = "");

/// The sixteen track colours as swatches, the current one ringed.
rack::ui::MenuEntry* swatches(std::function<bool(uint32_t)> isCurrent, std::function<void(uint32_t)> pick);

/// The menu showing on top of Rack, if any. Rack's module browser is a menu overlay that stays in the scene while
/// hidden (and plugins such as Leviathan's Deepcache replace it with their own), so only visible overlays count
/// and the browser never does: deleting it crashes Rack.
rack::ui::MenuOverlay* openMenu();

/// Moves through the open menu with the arrow keys, Enter and Home / End. False when the key means nothing to it.
bool handleKey(rack::ui::MenuOverlay* overlay, int key);

} // namespace tessera::menus
