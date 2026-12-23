#include "EditorHost.hpp"
#include "../module/OutputModuleBase.hpp"
#include "editing/BounceActions.hpp"
#include "editing/ClipAutomationActions.hpp"
#include "editing/ExportAudio.hpp"
#include "editing/NoteCurveActions.hpp"
#include "editing/Sources.hpp"
#include "views/PianoRoll.hpp"

#include "editing/AudioActions.hpp"

#include "../module/TesseraModule.hpp"
#include "Theme.hpp"
#include "editing/DeviceActions.hpp"
#include "editing/ExportMidi.hpp"
#include "editing/FindAnything.hpp"
#include "editing/RecordActions.hpp"
#include "editing/TrackActions.hpp"
#include "interaction/Cursors.hpp"
#include "interaction/InteractiveView.hpp"
#include "views/Arranger.hpp"
#include "views/AutomationEditor.hpp"
#include "views/EditorPane.hpp"
#include "views/LauncherPanel.hpp"
#include "widgets/Draw.hpp"
#include "widgets/Menus.hpp"

namespace tessera {

namespace {

/// The menu showing on top of Rack, if any. Rack's module browser is a menu overlay that stays in the scene while
/// hidden (and plugins such as Leviathan's Deepcache replace it with their own), so only visible overlays count
/// and the browser never does: deleting it crashes Rack.
rack::ui::MenuOverlay* openMenu() {
    for (auto it = APP->scene->children.rbegin(); it != APP->scene->children.rend(); ++it) {
        auto* overlay = dynamic_cast<rack::ui::MenuOverlay*>(*it);
        if (overlay && overlay->isVisible() && *it != APP->scene->browser)
            return overlay;
    }
    return nullptr;
}

bool isModifierKey(int key) {
    switch (key) {
    case GLFW_KEY_LEFT_SHIFT:
    case GLFW_KEY_RIGHT_SHIFT:
    case GLFW_KEY_LEFT_ALT:
    case GLFW_KEY_RIGHT_ALT:
    case GLFW_KEY_LEFT_CONTROL:
    case GLFW_KEY_RIGHT_CONTROL:
    case GLFW_KEY_LEFT_SUPER:
    case GLFW_KEY_RIGHT_SUPER:
        return true;
    default:
        return false;
    }
}

} // namespace

bool EditorHost::handleKey(const rack::widget::Widget::KeyBaseEvent& e) {
    // While a text field has the keyboard (renaming a track), keys are text, not shortcuts.
    if (dynamic_cast<rack::ui::TextField*>(APP->event->getSelectedWidget()))
        return false;
    // The editor has the keyboard even while one of its dropdowns is open: Esc closes the dropdown, not the editor.
    if (e.key == GLFW_KEY_ESCAPE && e.action == GLFW_PRESS) {
        if (rack::ui::MenuOverlay* menu = openMenu()) {
            menu->requestDelete();
            return true;
        }
    }
    // An open menu takes the arrow keys and Enter.
    if (e.action == GLFW_PRESS || e.action == GLFW_REPEAT)
        if (rack::ui::MenuOverlay* menu = openMenu(); menu && menus::handleKey(menu, e.key))
            return true;
    // Any key closes the help.
    if (ctx.showHelp) {
        if (e.action == GLFW_PRESS)
            ctx.showHelp = false;
        return true;
    }
    ctx.mods = Modifiers::fromGlfw(e.mods);
    if (isModifierKey(e.key)) {
        // Shift / Alt / Ctrl pressed or released mid-drag change the gesture at once (EDITOR_UX §2).
        if (ctx.dragging)
            ctx.dragging->refreshGesture();
        return true;
    }
    int mods = ctx.mods.bits();
    if (keyboard.handleKey(ctx, e))
        return true;

    // Space: tap toggles play, hold + drag pans. Z: tap zooms to the selection, hold is the zoom tool.
    // A release only counts when this key's own press started the hold: releasing Z after Ctrl+Z (with Ctrl
    // already up) must not zoom.
    if (e.key == GLFW_KEY_SPACE) {
        // A held key repeats, but Space's actions (play/stop, play from here) must run once per press.
        if (e.action == GLFW_REPEAT)
            return true;
        if (e.action == GLFW_PRESS && mods == 0) {
            ctx.spaceHeld = true;
            spaceUsed = false;
            return true;
        }
        if (e.action == GLFW_RELEASE && ctx.spaceHeld) {
            ctx.spaceHeld = false;
            if (!spaceUsed)
                runAction(Action::PlayStop);
            return true;
        }
    }
    if (e.key == GLFW_KEY_F1) {
        // Fill while held (EDITOR_UX §7).
        if (TesseraModule* m = ctx.module(); m && (e.action == GLFW_PRESS || e.action == GLFW_RELEASE))
            m->setEditorFill(e.action == GLFW_PRESS);
        return true;
    }
    if (e.keyName == "z") {
        if (e.action == GLFW_REPEAT && ctx.zoomToolHeld)
            return true; // the zoom tool is held, not pressed again
        if (e.action == GLFW_PRESS && mods == 0) {
            ctx.zoomToolHeld = true;
            ctx.zoomToolUsed = false;
            return true;
        }
        if (e.action == GLFW_RELEASE && ctx.zoomToolHeld) {
            ctx.zoomToolHeld = false;
            if (!ctx.zoomToolUsed)
                runAction(Action::ZoomToSelection);
            return true;
        }
    }

    if (e.action != GLFW_PRESS && e.action != GLFW_REPEAT)
        return true;
    followMouse();
    std::optional<Action> action = findAction({e.key, e.keyName, mods}, keyPlace());
    if (!action)
        return false;
    if (e.action != GLFW_REPEAT || repeatsWhileHeld(*action))
        // While a shape shows its handles, Enter keeps it, as in any small panel. Space still stops.
        if (*action == Action::Stop && ctx.state().liveShape && !ctx.dragging)
            AutomationEditor::keepShape(ctx);
        else
            runAction(*action);
    return true;
}

void EditorHost::followMouse() {
    if (!ctx.module() || ctx.dragging || openMenu())
        return;
    // How far the mouse goes before it takes the keys back: a nudge on the desk isn't a choice.
    constexpr float kTakesKeys = 24;
    Pane& focus = ctx.state().focus;
    rack::math::Vec mouse = APP->scene->getMousePos();
    if (focus != focusSeen) {
        focusHeld = true;
        focusHeldAt = mouse;
    } else if (focusHeld && mouse.minus(focusHeldAt).norm() > kTakesKeys) {
        focusHeld = false;
    }
    // With focus left on the last clicked pane, Ctrl+A then Ctrl+D over the notes copied every track (Trello, 14 Oct).
    if (!focusHeld)
        if (EditorPane* hovered = paneUnderMouse())
            focus = hovered->pane();
    focusSeen = focus;
}

Scope EditorHost::keyPlace() {
    const EditorState& state = ctx.state();
    if (ArrangerView* song = arrangerPane(); song && state.focus == Pane::Top)
        return state.songTarget == SongTarget::Slots && song->panelView() ? Scope::Clips : Scope::TopPane;
    // The mixer has no keys of its own yet: while the lower pane shows it, only the keys that work everywhere act.
    bool mixerShown = ctx.module() && ctx.module()->makesSound() && state.mixerOpen;
    return mixerShown ? Scope::Everywhere : Scope::DetailPane;
}

bool EditorHost::showsView(EditorView view) {
    EditorState& state = ctx.state();
    ArrangerView* song = arrangerPane();
    bool upper = state.maximized != Pane::Detail, lower = state.maximized != Pane::Top;
    bool onSong = state.focus == Pane::Top;
    switch (view) {
    case EditorView::Clips:
        // Widened with every scene in view already looks the same: then having the keys is what shows it.
        return song && upper && state.clipsWide &&
               (song->clipsWidened() || (onSong && state.songTarget == SongTarget::Slots));
    case EditorView::Timeline:
        return song && upper && !state.clipsWide && onSong && state.songTarget != SongTarget::Slots &&
               state.songTarget != SongTarget::Tracks;
    case EditorView::Notes:
        return lower && !state.mixerOpen && !ctx.devicesFillPane && !onSong;
    case EditorView::Devices:
        return lower && !state.mixerOpen && deviceActions::stripOpen(ctx);
    case EditorView::Mixer:
        return lower && state.mixerOpen;
    }
    return false;
}

void EditorHost::showView(EditorView view) {
    EditorState& state = ctx.state();
    // A view key always shows its view: a folded pane comes back first (docs/DECISIONS.md §190).
    bool inSong = view == EditorView::Clips || view == EditorView::Timeline;
    if (state.maximized == (inSong ? Pane::Detail : Pane::Top))
        state.maximized.reset();
    state.focus = inSong ? Pane::Top : Pane::Detail;
    switch (view) {
    case EditorView::Clips:
        state.clipsWide = true;
        state.songTarget = SongTarget::Slots;
        return;
    case EditorView::Timeline:
        state.clipsWide = false;
        state.songTarget = SongTarget::Clips;
        return;
    case EditorView::Notes:
        state.mixerOpen = false;
        if (ctx.devicesFillPane)
            deviceActions::setStripOpen(ctx, false);
        return;
    case EditorView::Devices:
        state.mixerOpen = false;
        deviceActions::setStripOpen(ctx, true);
        return;
    case EditorView::Mixer:
        state.mixerOpen = true;
        return;
    }
}

void EditorHost::pressViewKey(EditorView view) {
    EditorState& state = ctx.state();
    std::optional<ViewLayout>& back = state.viewBack[size_t(view)];
    if (!showsView(view)) {
        back = state.layout();
        showView(view);
        return;
    }
    if (back) {
        state.restoreLayout(*back);
        back.reset();
        return;
    }
    // Shown without its key (a click, or a patch saved that way): each closes to what lies under it.
    if (view == EditorView::Clips)
        state.clipsWide = false;
    else if (view == EditorView::Devices)
        deviceActions::setStripOpen(ctx, false);
    else if (view == EditorView::Mixer)
        state.mixerOpen = false;
}

EditorPane* EditorHost::pickUnderMouse(std::initializer_list<EditorPane*> panes) {
    rack::math::Vec mouse = APP->scene->getMousePos();
    for (EditorPane* pane : panes) {
        bool showing = true;
        for (rack::widget::Widget* w = pane; w && showing; w = w->parent)
            showing = w->visible;
        if (!showing)
            continue;
        rack::math::Vec p = mouse.minus(pane->getAbsoluteOffset({})).div(pane->getAbsoluteZoom());
        if (rack::math::Rect(rack::math::Vec(), pane->box.size).contains(p))
            return pane;
    }
    return nullptr;
}

void EditorHost::claimKeyboard(rack::widget::Widget* root, bool always) {
    rack::widget::Widget* selected = APP->event->getSelectedWidget();
    // A text field keeps the keys while it is being typed in (renaming a track), and so does anything in an open
    // menu (a transform's settings panel takes Enter and Esc).
    if (selected == root || dynamic_cast<rack::ui::TextField*>(selected) ||
        (selected && selected->getAncestorOfType<rack::ui::MenuOverlay>()))
        return;
    if (always || (selected && selected->isDescendantOf(root)))
        APP->event->setSelectedWidget(root);
}

void EditorHost::trackHolds() {
    if (ctx.spaceHeld && ctx.dragging)
        spaceUsed = true;
}

void EditorHost::showNotices() {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    // A bounce in progress offers Stop, which keeps what was played. An export offers Cancel.
    std::string status = m->captureStatus();
    if (!status.empty() && m->bouncing())
        ctx.toast(status, "Stop", [m] { m->stopBounce(); });
    else if (!status.empty())
        ctx.toast(status, "Cancel", [m] { m->cancelCapture(); });
    else if (!m->takeProblem.empty()) {
        ctx.toast(m->takeProblem);
        m->takeProblem.clear();
    } else if (!m->fileMessage.empty()) {
        ctx.toast(m->fileMessage);
        m->fileMessage.clear();
    } else if (!m->exportResult.empty()) {
        if (m->bounceRoll) {
            std::vector<TrackId> fed = {m->bounceTrack};
            deviceActions::offerKeepRoll(ctx, m->exportResult, m->bounceRoll, fed);
            m->bounceRoll = 0;
        } else {
            ctx.toast(m->exportResult);
        }
        m->exportResult.clear();
    }
    // A new second source plays at once, mixed with the first (§7.8).
    const TesseraModule::NewSource& news = m->newSource();
    bool freshSource = noticesSeen && news.serial != sourceNewsSeen;
    sourceNewsSeen = news.serial;
    if (freshSource)
        if (const Track* t = m->song().findTrack(news.track); t || news.track == m->song().master.id) {
            std::string name = t ? t->name : "Master";
            TrackId track = news.track;
            int64_t newest = news.module;
            ctx.toast(name + " has " + std::to_string(news.count) + " sources now. " +
                          (news.count == 2 ? "Both play" : "All play"),
                      "Use only the new one", [m, track, newest] {
                          for (const sources::Row& r : sources::rowsOf(*m, track))
                              if (!r.countedOnce && (!r.module || r.module->id != newest) && r.level.use)
                                  sources::set(*m, track, r, {r.level.db, false}, "Use only the new source");
                      });
        }
    const TesseraModule::UnlinkedControls& u = m->unlinkedControls();
    // An editor opened after a report doesn't bring up the old news.
    bool fresh = noticesSeen && u.serial != unlinkedSeen;
    noticesSeen = true;
    unlinkedSeen = u.serial;
    if (!fresh)
        return;
    const Track* t = m->song().findTrack(u.track);
    if (!t || u.controls.empty())
        return;
    std::string what = u.controls.size() == 1 ? midiControlName(u.controls[0])
                       : u.controls.size() == 2
                           ? midiControlName(u.controls[0]) + " and " + midiControlName(u.controls[1])
                           : std::to_string(u.controls.size()) + " controls";
    bool one = u.controls.size() == 1;
    if (u.channelsFull) {
        ctx.toast(t->name + ": " + what + " not recorded, all " + std::to_string(kMaxAutomationLanes) +
                  " AUTO channels are in use");
        return;
    }
    EditorContext* c = &ctx;
    ctx.toast(t->name + ": " + what + " not recorded, the track has no lane for " + (one ? "it" : "them"),
              one ? "Add lane" : "Add lanes", [c, track = u.track, controls = u.controls] {
                  for (MidiControl control : controls)
                      trackActions::addMidiLane(*c, track, LaneOwner::ofTrack(track), control);
              });
}

bool EditorHost::clickToast(rack::math::Vec pos) {
    if (!ctx.toastAction || ctx.toastText.empty() || EditorContext::now() > ctx.toastUntil ||
        !ctx.toastButtonBox.contains(pos))
        return false;
    std::function<void()> action = std::move(ctx.toastAction);
    ctx.toastText.clear();
    ctx.toastAction = nullptr;
    action();
    return true;
}

void EditorHost::updateCursor(bool active, std::optional<CursorShape> override) {
    if (active || ctx.dragging) {
        applyCursor(override.value_or(ctx.cursor));
        cursorApplied = true;
    } else if (cursorApplied) {
        resetCursor();
        cursorApplied = false;
    }
}

void EditorHost::runAction(Action action) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    EditorState& state = ctx.state();
    switch (action) {
    case Action::PlayStop:
        m->requestTransport(kRequestToggle);
        return;
    case Action::Stop:
        m->requestTransport(m->playing() ? kRequestStop : kRequestReset);
        return;
    case Action::Record:
        m->toggleRecord();
        return;
    case Action::CaptureMidi:
        recordActions::capture(ctx);
        return;
    case Action::PlayFromMouse:
        if (ArrangerView* arranger = arrangerPane()) {
            double tick = arranger->tickUnderMouse();
            if (std::isfinite(tick))
                m->requestSeek(std::max(0.0, tick));
        }
        m->requestTransport(kRequestPlay);
        return;
    case Action::ToggleLoop:
        song.toggleLoop();
        return;
    case Action::ToggleFollow:
        state.follow = FollowMode((int(state.follow) + 1) % 3);
        return;
    case Action::Undo:
        // The shape on show is the last thing done, though it is not in the history yet.
        if (state.liveShape && !ctx.dragging)
            state.liveShape.reset();
        else
            APP->history->undo();
        return;
    case Action::Redo:
        APP->history->redo();
        return;
    case Action::SwitchPane: {
        if (!arrangerPane())
            return;
        ctx.state().focus = ctx.state().focus == Pane::Top ? Pane::Detail : Pane::Top;
        if (ctx.state().maximized)
            ctx.state().maximized = ctx.state().focus;
        return;
    }
    case Action::WidenClips:
        if (arrangerPane())
            pressViewKey(EditorView::Clips);
        return;
    case Action::ShowTimeline:
        if (arrangerPane())
            pressViewKey(EditorView::Timeline);
        return;
    case Action::FindAnything:
        find::open(ctx, [this](Action chosen) { runAction(chosen); }, pianoRoll());
        return;
    case Action::MaximizePane:
        if (!arrangerPane())
            return;
        if (ctx.state().maximized)
            ctx.state().maximized.reset();
        else
            ctx.state().maximized = ctx.state().focus;
        return;
    case Action::ToggleInspector:
        ctx.state().inspectorOpen = !ctx.state().inspectorOpen;
        return;
    case Action::ToggleClipAutomation: {
        if (state.lowerLane == kClipAutomationLane && state.focus == Pane::Detail && !state.mixerOpen &&
            state.maximized != Pane::Top) {
            AutomationEditor::keepShape(ctx);
            state.lowerLane = 0;
            state.clipLaneFocus = false;
            return;
        }
        showView(EditorView::Notes);
        clipAutomation::show(ctx);
        return;
    }
    case Action::ToggleNoteCurves:
        if (PianoRollView* roll = pianoRoll())
            roll->toggleNoteCurves();
        return;
    case Action::ShowNotes:
        pressViewKey(EditorView::Notes);
        return;
    case Action::ToggleDevices:
        pressViewKey(EditorView::Devices);
        return;
    case Action::ToolPointer:
        AutomationEditor::keepShape(ctx);
        state.tool = Tool::Pointer;
        state.lineTool = false;
        return;
    case Action::ToolDraw:
        AutomationEditor::keepShape(ctx);
        state.tool = Tool::Draw;
        state.lineTool = false;
        return;
    case Action::ToolPaint:
        AutomationEditor::keepShape(ctx);
        state.tool = Tool::Paint;
        return;
    case Action::ToolErase:
        AutomationEditor::keepShape(ctx);
        state.tool = Tool::Erase;
        return;
    case Action::ToolSlice:
        state.tool = Tool::Slice;
        return;
    case Action::ToolMute:
        state.tool = Tool::Mute;
        return;
    case Action::ToolVelocity:
        state.tool = Tool::Velocity;
        return;
    case Action::ToggleAudition:
        state.audition = !state.audition;
        return;
    case Action::GridNarrower:
        state.snapOf(state.focus) = narrower(state.snapOf(state.focus));
        return;
    case Action::GridWider:
        state.snapOf(state.focus) = wider(state.snapOf(state.focus));
        return;
    case Action::GridTriplet:
        state.snapOf(state.focus) = toggledTriplet(state.snapOf(state.focus));
        return;
    case Action::SnapToggle:
        state.snapOf(state.focus) = toggledSnap(state.snapOf(state.focus));
        return;
    case Action::TransformBox:
        state.transformBox = !state.transformBox;
        return;
    case Action::ToolRange:
        state.rangeTool = !state.rangeTool;
        return;
    case Action::ScaleFold:
        state.scaleFold = !state.scaleFold;
        return;
    case Action::NextTrack:
        ctx.selectTrackOffset(+1);
        return;
    case Action::PreviousTrack:
        ctx.selectTrackOffset(-1);
        return;
    case Action::MuteTracks:
        if (state.selectedTrack.valid())
            trackActions::toggleMute(ctx, state.selectedTrack);
        return;
    case Action::SoloTracks:
        if (state.selectedTrack.valid())
            trackActions::toggleSolo(ctx, state.selectedTrack, true);
        return;
    case Action::MutePlayhead:
        deviceActions::togglePlayheadOn(ctx);
        return;
    case Action::AddInstrumentTrack:
        trackActions::add(ctx, TrackType::Instrument);
        return;
    case Action::AddDrumTrack:
        trackActions::add(ctx, TrackType::Drum);
        return;
    case Action::GroupTracks:
        trackActions::groupSelected(ctx);
        return;
    case Action::AddMarker:
        if (ArrangerView* arranger = arrangerPane())
            arranger->handleAction(action);
        else
            song.addMarker(Tick(snapTick(m->playheadTicks(), ticksPerBeat(m->song().timeSig))));
        return;
    case Action::Help:
        ctx.showHelp = true;
        return;
    case Action::ExportMidi:
        exportMidi::openSong(ctx);
        return;
    case Action::ToggleMixer:
        if (m->makesSound())
            pressViewKey(EditorView::Mixer);
        else
            ctx.toast("No track makes sound yet: the mixer has nothing to show");
        return;
    case Action::ExportAudio:
        exportAudio::openDialog(ctx);
        return;
    case Action::Bounce:
        bounceActions::openDialog(ctx, ctx.state().selectedTrack);
        return;
    case Action::ImportAudio:
        audioActions::importDialog(ctx);
        return;
    case Action::KeyboardPlay:
        state.keyboardPlay = !state.keyboardPlay;
        if (!state.keyboardPlay)
            keyboard.releaseAll(ctx);
        return;
    case Action::StepInput:
        state.stepInput = !state.stepInput;
        if (state.stepInput)
            ctx.state().focus = Pane::Detail;
        return;
    case Action::Close:
        // First Esc cancels a drag, then drops a live shape or disarms one, then lets go of a part or points
        // picked on a curve, then leaves a hit's zoomed curve, then step input or keyboard play, then lets go
        // of the part picked on the notes' curve and leaves its toolbox, then lets go of a lane's picked points, then
        // clears the selections (notes, clips, range) and leaves the curve toolbox; after that the surface decides
        // (the overlay closes).
        if (ctx.dragging)
            ctx.dragging->cancelGesture();
        else if (state.liveShape)
            state.liveShape.reset(); // Esc drops a live shape, as its ✕ does; Keep is the way to keep it
        else if (state.armedShape)
            state.armedShape.reset();
        else if (!state.canvasPart.empty()) {
            state.canvasPart = curveEdits::Part();
            if (PianoRollView* roll = pianoRoll())
                roll->letGoOfPoints(); // the part's own points
        } else if (PianoRollView* roll = pianoRoll(); roll && roll->letGoOfPoints()) {
        } else if (state.curveFocusNote.valid()) {
            state.curveFocusNote = NoteId();
            state.curveFocusClip = ClipId();
        } else if (ctx.mappingModulator || ctx.state().openModulator) {
            ctx.mappingModulator = 0;
            ctx.state().openModulator = 0;
        } else if (state.stripSelected()) {
            state.stripDevices.clear();
            state.stripModulators.clear();
            state.stripSections.clear();
            state.selectedDevice = 0;
        } else if (state.stepInput || state.keyboardPlay) {
            state.stepInput = false;
            state.keyboardPlay = false;
            keyboard.releaseAll(ctx);
        } else if (state.noteCurve.editing && !state.noteCurve.part.empty()) {
            state.noteCurve.part = curveEdits::Part();
        } else if (state.noteCurve.editing) {
            noteCurveActions::leave(ctx); // the curve stays drawn on the notes, faint
        } else if (!state.autoSelection.empty() || !state.autoSelection.part.empty()) {
            // Lets go of the picked points and part; the lane stays edited, with the curve toolbox.
            state.autoSelection.points.clear();
            state.autoSelection.part = curveEdits::Part();
        } else if (!state.selection.empty() || !state.clipSelection.empty() || !state.range.empty() ||
                   state.autoSelection.lane.valid()) {
            state.selection = NoteSelection{};
            state.clipSelection.clear();
            state.range = ArrangerRange{};
            state.autoSelection = AutoSelection{};
        } else {
            escape();
        }
        return;
    default:
        // View actions go to the focused pane. Anything not built yet is quietly ignored.
        if (EditorPane* pane = focusedPane())
            pane->handleAction(action);
        return;
    }
}

void EditorHost::drawReadout(NVGcontext* vg, rack::math::Vec bounds) {
    drawToast(vg, bounds);
    drawHelp(vg, bounds);
    if (ctx.readout.empty())
        return;
    const theme::Palette& c = theme::colors();
    draw::TextStyle style{theme::fonts::mono(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float w = draw::textWidth(vg, style, ctx.readout) + 16;
    float h = 22;
    // Offset from the cursor so the pill never covers what is being dragged; keep it inside the surface.
    rack::math::Vec p =
        ctx.readoutPos.plus(rack::math::Vec(theme::metrics::kReadoutOffset, theme::metrics::kReadoutOffset));
    p.x = std::max(4.f, std::min(p.x, bounds.x - w - 4));
    p.y = std::max(4.f, std::min(p.y, bounds.y - h - 4));
    rack::math::Rect r(p, rack::math::Vec(w, h));
    draw::roundedRect(vg, r, h / 2, nvgTransRGBAf(c.bg2, 0.95f));
    draw::roundedRectStroke(vg, r, h / 2, c.line2, 1);
    draw::text(vg, style, p.x + 8, p.y + h / 2, ctx.readout);
}

void EditorHost::drawHelp(NVGcontext* vg, rack::math::Vec bounds) {
    if (!ctx.showHelp) {
        helpPlace = keyPlace();
        return;
    }
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, bounds.x, bounds.y);
    nvgFillColor(vg, nvgTransRGBAf(c.bg0, 0.95f));
    nvgFill(vg);

    // First the keys that work only where the keys were going, then the groups in table order, each a heading and
    // "label .... keys" rows, flowed into as many columns as fit.
    struct Row {
        std::string label, keys;
        bool heading;
    };
    std::vector<Row> rows;
    auto addRow = [&](const ActionInfo& info) {
        std::string keys;
        for (const KeyChord& chord : info.chords)
            keys += (keys.empty() ? "" : " / ") + chordLabel(chord) + (chord.hold ? " (hold)" : "");
        rows.push_back({info.label, keys, false});
    };
    auto isHere = [&](const ActionInfo& info) {
        return info.scope != Scope::Everywhere && !info.chords.empty() && worksIn(info.scope, helpPlace);
    };
    static const std::pair<Scope, const char*> kPlaces[] = {{Scope::Clips, "In the clips panel"},
                                                            {Scope::TopPane, "In the tracks and timeline"},
                                                            {Scope::DetailPane, "In the clip editor"}};
    for (const auto& [scope, name] : kPlaces) {
        size_t before = rows.size();
        for (const ActionInfo& info : actionTable()) {
            if (info.scope != scope || !isHere(info))
                continue;
            // The clips panel's own keys win there over the song pane's.
            bool taken = std::any_of(info.chords.begin(), info.chords.end(), [&](const KeyChord& chord) {
                return std::any_of(actionTable().begin(), actionTable().end(), [&](const ActionInfo& other) {
                    return scope != Scope::Clips && other.scope == Scope::Clips && isHere(other) &&
                           std::find(other.chords.begin(), other.chords.end(), chord) != other.chords.end();
                });
            });
            if (taken)
                continue;
            if (rows.size() == before)
                rows.push_back({name, "", true});
            addRow(info);
        }
    }
    // Each group once, in the order groups first appear in the table.
    std::vector<std::string> groups;
    for (const ActionInfo& info : actionTable())
        if (std::find(groups.begin(), groups.end(), info.group) == groups.end())
            groups.push_back(info.group);
    for (const std::string& group : groups) {
        size_t before = rows.size();
        for (const ActionInfo& info : actionTable()) {
            if (info.chords.empty() || info.group != group || isHere(info))
                continue;
            if (rows.size() == before)
                rows.push_back({group, "", true});
            addRow(info);
        }
    }
    static const char* const kMouse[][2] = {
        {"Bypass snap while dragging", "Alt"},
        {"One axis, or fine values", "Shift + drag"},
        {"Fine values on a shape's handles", "Ctrl/Cmd + drag"},
        {"Duplicate what you drag", "Ctrl/Cmd + drag"},
        {"Add to / toggle in the selection", "Shift / Ctrl/Cmd + click"},
        {"Velocity of a note", "Alt + drag it"},
        {"Audio clip gain back to 0 dB", "Double-click its level line"},
        {"Open, or create", "Double-click"},
        {"Cancel a drag", "Esc"},
    };
    rows.push_back({"Mouse", "", true});
    for (const auto& m : kMouse)
        rows.push_back({m[0], m[1], false});

    const float rowH = 16.5f, colW = 300, top = 60, margin = 24;
    int perColumn = std::max(4, int((bounds.y - top - margin) / rowH));
    int columns = int((rows.size() + size_t(perColumn) - 1) / size_t(perColumn));
    float total = float(columns) * colW;
    float left = std::max(margin, (bounds.x - total) / 2);
    draw::TextStyle title{theme::fonts::uiStrong(), 18, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, title, left, 32, "Shortcuts");
    draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextUi, c.text2, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    draw::text(vg, hint, std::min(bounds.x - margin, left + total - 16), 32, "Press any key or click to close");
    draw::TextStyle heading{theme::fonts::uiStrong(), theme::metrics::kTextRuler, c.accent,
                            NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, theme::metrics::kPanelLabelSpacing};
    draw::TextStyle label{theme::fonts::ui(), theme::metrics::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle keys{theme::fonts::mono(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    for (size_t i = 0; i < rows.size(); i++) {
        float x = left + float(i / size_t(perColumn)) * colW;
        float y = top + float(i % size_t(perColumn)) * rowH;
        if (x + colW > bounds.x + colW / 2)
            break; // narrower than all the columns: the rest is cut off rather than overlapping
        const Row& r = rows[i];
        if (r.heading) {
            std::string upper = r.label;
            for (char& ch : upper)
                ch = char(std::toupper(static_cast<unsigned char>(ch)));
            draw::text(vg, heading, x, y + 3, upper);
            continue;
        }
        float keyWidth = std::min(130.f, draw::textWidth(vg, keys, r.keys));
        draw::text(vg, keys, x + colW - 16, y, draw::ellipsize(vg, keys, r.keys, 130));
        draw::text(vg, label, x, y, draw::ellipsize(vg, label, r.label, colW - 28 - keyWidth));
    }
}

void EditorHost::drawToast(NVGcontext* vg, rack::math::Vec bounds) {
    if (ctx.toastText.empty() || EditorContext::now() > ctx.toastUntil)
        return;
    const theme::Palette& c = theme::colors();
    draw::TextStyle style{theme::fonts::ui(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle buttonStyle{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.bg0,
                                NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    bool button = ctx.toastAction && !ctx.toastButton.empty();
    float buttonW = button ? draw::textWidth(vg, buttonStyle, ctx.toastButton) + 20 : 0;
    std::string text = draw::ellipsize(vg, style, ctx.toastText, bounds.x - 60 - buttonW);
    float w = draw::textWidth(vg, style, text) + 24 + (button ? buttonW + 8 : 0);
    float h = 28;
    rack::math::Rect r((bounds.x - w) / 2, bounds.y - h - 24, w, h);
    draw::roundedRect(vg, r, h / 2, nvgTransRGBAf(c.bg2, 0.97f));
    draw::roundedRectStroke(vg, r, h / 2, c.play, 1);
    draw::text(vg, style, r.pos.x + 12, r.getCenter().y, text);
    ctx.toastButtonBox = rack::math::Rect();
    if (!button)
        return;
    rack::math::Rect b(r.getRight() - buttonW - 4, r.pos.y + 4, buttonW, h - 8);
    draw::roundedRect(vg, b, b.size.y / 2, c.play);
    draw::text(vg, buttonStyle, b.getCenter().x, b.getCenter().y, ctx.toastButton);
    ctx.toastButtonBox = b;
}

} // namespace tessera
