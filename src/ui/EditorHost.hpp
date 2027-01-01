#pragma once

#include "EditorContext.hpp"
#include "editing/LivePlay.hpp"
#include "interaction/Shortcuts.hpp"
#include "views/ShortcutSheetView.hpp"
#include "views/Sources.hpp"

#include <rack.hpp>

namespace tessera {

class EditorPane;
class ArrangerView;
class PianoRollView;

/// What every editor surface does the same way, whether it is the full-window overlay or the editor inside
/// the Tessera panel: keys go through the shortcut table, actions run on the focused pane, Space and Z work
/// as tap-or-hold keys, and the readout pill and mouse cursor follow the active gesture.
class EditorHost {
  public:
    EditorHost(int64_t moduleId, Surface surface) : ctx(moduleId, surface), song(ctx) {}
    virtual ~EditorHost() = default;

    EditorContext ctx;

    /// Returns true when the key was used (and must not reach anything else).
    bool handleKey(const rack::widget::Widget::KeyBaseEvent& e);
    void runAction(Action action);

  protected:
    virtual EditorPane* focusedPane() = 0;
    /// The pane the mouse is over, or nullptr (over the transport, the inspector, or outside the editor).
    virtual EditorPane* paneUnderMouse() = 0;
    /// The first of `panes` that is showing and has the mouse over it, or nullptr. Used by paneUnderMouse().
    static EditorPane* pickUnderMouse(std::initializer_list<EditorPane*> panes);
    /// The piano roll, for the note transforms Find lists.
    virtual PianoRollView* pianoRoll() { return nullptr; }
    /// The arranger, when this surface has one.
    virtual ArrangerView* arrangerPane() { return nullptr; }
    /// Opens the full editor, or closes it when this is it.
    virtual void toggleFullEditor() = 0;
    /// Esc when no drag is running.
    virtual void escape() {}

    /// Call every frame. Makes `root` the widget Rack sends keys to first: always (`always`), or when one of its
    /// views was clicked last. Rack's scene runs some shortcuts (arrows pan the rack) before any hover key
    /// handler sees them, so the editor must take keys through onSelectKey.
    void claimKeyboard(rack::widget::Widget* root, bool always);
    /// Call every frame. Keys act on the pane under the mouse. A pane chosen another way (a view's key, Tab, opening
    /// a clip) keeps them until the mouse really moves, so the blue frame always says where a key goes.
    void followMouse();
    /// The place the keys go now.
    Scope keyPlace();
    /// Call every frame. Keeps Space-to-pan from also toggling play.
    void trackHolds();
    /// Call every frame. Shows what Tessera reported since the last frame, such as CCs a take could not record.
    void showNotices();
    /// A press at `pos` (surface coordinates) on the toast's button: runs it. Returns true when it was there.
    bool clickToast(rack::math::Vec pos);
    /// Sets the OS cursor while `active` (hovered or dragging); restores it once when that ends.
    void updateCursor(bool active, std::optional<CursorShape> override = std::nullopt);
    /// The readout pill near the cursor, kept inside `bounds` (host-local coordinates).
    void drawReadout(NVGcontext* vg, rack::math::Vec bounds);
    void drawToast(NVGcontext* vg, rack::math::Vec bounds);
    void drawHelp(NVGcontext* vg, rack::math::Vec bounds);
    /// Scrolls the shortcut sheet by a turn of the wheel. Returns true when it shows, so nothing under it scrolls.
    bool scrollHelp(float pixels);
    /// A key while the shortcut sheet shows: in a small window the arrows and Page keys scroll it, any
    /// other key closes it.
    bool handleHelpKey(const rack::widget::Widget::KeyBaseEvent& e);

    /// The song timeline, for loop and marker actions that work on every surface.
    ArrangerSource song;

    KeyboardPlay keyboard;

  private:
    ShortcutSheetView shortcutSheet; // the "?" sheet
    /// Shows a view and gives it the keys.
    void showView(EditorView view);
    /// Whether a view shows with the keys on it, so its key goes back.
    bool showsView(EditorView view);
    /// A view's key: shows it, or goes back to where you were.
    void pressViewKey(EditorView view);

    Pane focusSeen = Pane::Detail;
    bool focusHeld = false;      // chosen by a key or an action, not by the mouse
    rack::math::Vec focusHeldAt; // where the mouse was then
    bool spaceUsed = false;
    bool cursorApplied = false;
    uint64_t unlinkedSeen = 0; // the last UnlinkedControls serial shown
    uint64_t sourceNewsSeen = 0; // the last NewSource serial shown
    bool noticesSeen = false;  // showNotices() has run once
};

} // namespace tessera
