#pragma once

#include "../../model/NoteFields.hpp"
#include "../interaction/InteractiveView.hpp"

#include <rack.hpp>

#include <functional>

namespace tessera {

class NoteTarget;

/// The right-hand panel of the detail pane (EDITOR_UX §4.7, docs/DECISIONS.md §223). Toggle with I.
///
/// Three tabs: Note, Clip and Track. The tab follows what the user selects (InspectorFocus). Under a tab, sections with
/// an icon and a fold arrow; in a section, one row per setting: its name on the left, its control on the right.
///
/// NOTE: start, length, pitch, velocity, release and micro-timing; drum hits add pitch, timbre and pressure (one value
/// each; on a shaped curve the value is where it starts, and editing moves the whole curve). Drag a field (any
/// direction) to move all values together, click to type a value or an edit ("+10", "-5%", "*0.8", "=64"), double-click
/// to reset. With several notes, clicking a field opens its chart (a histogram): how many notes sit at each value, with
/// Mean (drag: move all), Spread (drag: narrow or widen around the mean) and Chaos (drag: scatter). Conditions: a
/// switch per operator (chance, repeats, recurrence) and a list for when the note plays.
class Inspector : public InteractiveView {
  public:
    explicit Inspector(EditorContext& ctx) : InteractiveView(ctx) {}

    /// The editor whose selection the inspector edits: the piano roll (also the drum editor).
    std::function<NoteTarget*()> target;

    void step() override;

    /// One part of the page, laid out each frame. The first kinds edit the selected notes; the rest carry what they
    /// show and what a click or drag does.
    struct Item {
        enum class Kind {
            Field, // a note value: a slider
            Chart, // the notes at each value
            Mean,  // the chart's three controls
            Spread,
            Chaos,
            Pass, // one pass of the recurrence cycle
            Tab,
            Header,  // the name of what the tab shows, and where it is
            Section, // a section's title, icon and fold arrow
            Pick,    // a value with a caret: opens a list
            Edit,    // a value you type
            Fact,    // a value you can only read
            Bar,     // a level: drag it
            Switch,
            Button,
            Dice,
            Words // a line or more of small text
        };
        Kind kind;
        rack::math::Rect rect; // the control; for Section, Header and Words the whole row
        rack::math::Rect hit;  // where the mouse reaches it: its name counts too
        fields::Field field = fields::Field::Count;
        int index = 0; // Pass: the pass; Tab: the InspectorTab; Dice: the draw::DicePart
        std::string label, value;
        const char* icon = nullptr;
        uint32_t color = 0;    // Header: the dot. Pick: the outline. 0 for none
        float amount = 0;      // Bar: how full, 0..1. Switch: 0 off, 1 on, 0.5 some of the notes
        bool centred = false;  // Bar: fills from the middle
        bool enabled = true;   // Tab: there is something to show
        int32_t variation = 0; // Dice
        std::string key;       // Bar: its name while dragged
        std::function<void()> click, reset;
        std::function<std::unique_ptr<DragGesture>(rack::math::Vec)> drag;
    };

    /// What a Bar shows while it is dragged, before the edit lands.
    struct HeldBar {
        std::string key;
        float amount = 0;
        std::string text;
    };

  protected:
    std::unique_ptr<DragGesture> startGesture(rack::math::Vec pos, int button, Modifiers mods) override;
    void click(rack::math::Vec pos, int button, Modifiers mods) override;
    void doubleClick(rack::math::Vec pos, Modifiers mods) override;
    void wheel(rack::math::Vec pos, rack::math::Vec delta, Modifiers mods) override;
    CursorShape hoverCursor(rack::math::Vec pos, Modifiers mods) override;
    void drawView(const DrawArgs& args) override;
    void onLeave(const LeaveEvent& e) override;

  private:
    NoteTarget* editor = nullptr; // target(), refreshed each frame
    // A click on a field opens its typing box or chart only once a double-click (reset) can no longer follow.
    static constexpr double kDoubleClickWait = 0.35;
    std::function<void()> pendingClick;
    double pendingClickAt = 0;
    double doubleClickedAt = -1; // the second click of a double-click is not a click of its own

    // ---- Layout: fills `items` top to bottom, `y` being the next row
    void layout();
    void layoutTabs();
    /// The selected notes' fields, conditions and motion.
    void layoutNote();
    void layoutClip(const Track& track, const Clip& clip);
    /// An audio clip's tempo, sound, level and file.
    void layoutAudio(const Clip& clip);
    /// The clip's one copy selected on the timeline, or null.
    const ArrangerClip* placedCopy(const Track& track, const Clip& clip) const;
    /// What a copy on the timeline changes on top of its clip.
    void layoutPlacement(const Track& track, const Clip& clip, const ArrangerClip& instance);
    /// A launcher clip's next action (docs/DECISIONS.md §184): what, and once it does something when, how often and
    /// which clips it picks from, then a sentence on what will happen.
    void layoutNextAction(const Track& track, const Clip& clip);
    void layoutTrack(const Track& track);
    /// The track's sends, each a level to drag, then the button that adds one, and who sends to it (§7.6).
    void layoutSends(const Track& track);
    /// A track's automation lanes, each opening its curve in the timeline, and the button that adds one.
    void layoutTrackAutomation(const Track& track);

    void header(const std::string& name, const std::string& where, uint32_t color, std::function<void()> rename);
    /// Starts a section; false when it is folded, so its rows are left out.
    bool section(const char* icon, const std::string& title, bool openByDefault = true);
    void endSection();
    /// Adds a row's control, which gets the right part of the row, and moves on to the next row.
    Item& add(Item::Kind kind, const std::string& label, const std::string& value,
              std::function<void()> click = nullptr);
    void toggle(const std::string& label, float on, std::function<void()> click);
    void button(const std::string& text, std::function<void()> click);
    void words(const std::string& text);
    /// A note field's slider; with several notes, its chart when that is open. `beside`: room kept free on its right.
    void field(fields::Field f, float beside = 0);

    /// Runs what a click on `item` does, with its menu opening under the control.
    std::function<void()> under(const Item& item, std::function<void()> act);
    const Item* itemAt(rack::math::Vec pos) const;
    /// Where the scrolled part starts: under the tabs.
    float top() const;
    float controlLeft() const;
    float maxScroll() const;

    // ---- Drawing
    void drawItem(NVGcontext* vg, const Item& item, bool hot);
    void drawField(NVGcontext* vg, const Item& item, bool hot);
    void drawChart(NVGcontext* vg, const Item& item);

    // ---- The selected notes
    void openTyping(fields::Field field);
    /// Opens a box to type one number in; `set` gets it.
    void openNumber(const std::string& title, const std::string& now, std::function<void(float)> set);
    /// The song's time signature, which note starts and lengths are written in (4/4 with no module).
    TimeSig timeSig() const;
    const Track* selectedTrack() const;
    /// The selected track is a drum track: hits get pitch, timbre and pressure rows.
    bool drumTrack() const;
    /// A field's row name: as the field calls itself, except a drum hit's own pitch, which is its "Note".
    std::string fieldLabel(fields::Field f) const;
    /// Opens the field's chart, or closes it when it is the one open.
    void toggleChart(fields::Field field);
    /// How many of the selected notes have an operator on.
    size_t countOn(fields::Operator op);
    /// Turns an operator on for every selected note, or off when all have it.
    void toggleOperator(fields::Operator op);
    void toggleTie();
    /// When the selected notes play (always, first pass, fill, ...): the list.
    void openOccurrenceMenu();
    void clickPass(int pass, bool left);
    /// The Motion device every selected note moves with: invalid when none does; `mixed` when they differ.
    DeviceId sharedMotion(bool* mixed = nullptr);
    /// Which Motion device the selected notes move with (deviceActions::openMotionMenu).
    void openMotionMenu();

    std::vector<Item> items;
    size_t fixedItems = 0; // the tabs: they stay while the rest scrolls
    float y = 0;           // while laying out
    float contentHeight = 0;
    float scroll = 0;
    InspectorTab scrolledTab = InspectorTab::Clip; // another tab starts at its top
    rack::math::Vec mouse{-1, -1};
    edits::IdSet selected; // the selected notes, refreshed each frame
    // The chart: which field it shows (one at a time), and what a Spread or Chaos drag shows while it runs.
    fields::Field chartField = fields::Field::Velocity;
    bool chartOpen = true;
    Item::Kind dragging = Item::Kind::Field;
    std::string dragText;
    HeldBar held;

    friend class ChartDrag;
};

} // namespace tessera
