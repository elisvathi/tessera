#pragma once

#include "../../model/Song.hpp"
#include "../EditorContext.hpp"

#include <rack.hpp>

#include <functional>
#include <optional>
#include <string>

/// Clip-launcher operations shared by clicks, context menus and keyboard shortcuts (DESIGN.md §10), so each
/// exists once. Slots are addressed by track and scene index.
namespace tessera::clipActions {

/// The clip the detail editor shows for a track: the selected clip when it sits on that track (in a slot or
/// on the timeline), else the clip the launcher plays on it, else its first clip. Invalid when the track has none.
ClipId shownClip(EditorContext& ctx, const Track& track);
/// The scene index holding `clip` on `track`, or -1.
int slotOf(const Track& track, ClipId clip);

/// Whether a clip may go on a track: audio clips only on audio tracks, note clips only on note tracks.
bool fitsTrack(const Song& song, ClipId clip, TrackId track);

/// Selects a clip (and its track) for the detail editor, and shows that editor if the mixer had the pane.
void select(EditorContext& ctx, TrackId track, ClipId clip);
/// Creates a one-bar clip in an empty slot and selects it.
/// Gives the clips panel the keys, on this slot: its track is selected, and its clip opens when it has one. The lower
/// pane stays on what it shows (the mixer, say), so moving from slot to slot never changes the layout. `reveal` scrolls
/// the slot into view.
void pickSlot(EditorContext& ctx, TrackId track, int scene, bool reveal = false);
/// The scene of the slot the clips panel's keys act on, on the selected track: the slot picked there, the open clip's
/// slot when a clip was picked some other way, or the same scene on a track selected since.
int pickedScene(EditorContext& ctx);

void create(EditorContext& ctx, TrackId track, int slot);
/// Creates a clip in the track's first empty slot (adding a scene when all are full).
void createInFirstEmpty(EditorContext& ctx, TrackId track);
/// Creates a clip on a track that has none, where it will be heard: on the timeline while that plays, at the bar of
/// song tick `at` (the playhead without one), else in the first empty slot.
void createWherePlayed(EditorContext& ctx, TrackId track, std::optional<double> at = std::nullopt);
/// Puts a clip of the clips panel on the timeline too: at the playhead's bar, or the first free bar when another clip
/// is in the way. Nothing there is cut.
void placeOnTimeline(EditorContext& ctx, TrackId track, ClipId clip);
void duplicate(EditorContext& ctx, TrackId track, int slot);
void remove(EditorContext& ctx, TrackId track, int slot);
void move(EditorContext& ctx, TrackId fromTrack, int fromSlot, TrackId toTrack, int toSlot, bool copy);
void rename(EditorContext& ctx, ClipId clip, const std::string& name);
/// "Length ▸": makes the clip twice as long, half as long, or a typed percentage (notes, loop, automation and
/// every timeline use), as one undo step.
void appendScaleMenu(rack::ui::Menu* menu, EditorContext& ctx, ClipId clip);
/// "Next actions": on, clips with a next action move on by themselves; off, every clip holds where it is.
void appendNextActionsSwitch(rack::ui::Menu* menu, EditorContext& ctx);
/// "Colour": Track colour (the default, which follows the track) or one of the 16 colours, for every clip in `clips`
/// as one undo step.
void appendColorMenu(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips);
/// "Devices ▸": whether the note clips play through their track's devices or their own (docs/DECISIONS.md §157), and
/// throwing their own away; for one clip, making its own the track's too.
void appendDevicesMenu(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips);
/// What the Devices submenu holds: the track's devices or the clips' own.
void appendDevicesItems(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips);
/// When a launched clip starts: the song's setting, or its own.
void appendClipQuantizeItems(rack::ui::Menu* menu, EditorContext& ctx, ClipId clip);
/// What a launcher clip can move, ticked where it has a curve; picking one opens the clip on it, ready to draw.
void appendAutomationItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, ClipId clip);
/// Loops the clip, or lets it play once.
void setLoop(EditorContext& ctx, ClipId clip, bool on);
/// Opens a name field for the clip under the mouse; Enter or closing it renames the clip (one undo step).
void startRename(EditorContext& ctx, ClipId clip);

void exportClip(EditorContext& ctx, ClipId clip);
void importClip(EditorContext& ctx, TrackId track, int slot);

void insertScene(EditorContext& ctx, int index);

/// "Length: 2 bars" for a clip's loop (or the clip, when it doesn't loop).
std::string lengthLabel(const Song& song, const Clip& clip);
/// The clip's length as the chip and the inspector show it: its loop, or without one its last note, or its own
/// length when drum lanes with their own steps repeat in it.
Tick shownLength(const Song& song, const Clip& clip);
/// Loop length choices for a clip: whole bars, double (copying the notes) and halve.
void openLengthMenu(EditorContext& ctx, ClipId clip);
/// The length menu's items (loop lengths, Double, Halve), for a menu of its own or the notes header's clip chip.
void appendLengthItems(rack::ui::Menu* menu, EditorContext& ctx, ClipId clip);

/// The clip chip's text: the clip's name, or its track's when it has none.
std::string chipText(EditorContext& ctx, ClipId clip);
/// What stands beside the chip, quieter: the track, the clip's length, and what plays it when that isn't plain ("own
/// devices", "read by 3 playheads").
std::string statusText(EditorContext& ctx, ClipId clip);
/// The clip chip's menu: which track shows, then rename, loop, length, save and export for `clip` (on
/// `track`), or "Create a clip" when there is none.
void openChipMenu(EditorContext& ctx, TrackId track, ClipId clip);

/// "1/16", "1 bar", ... for menus and buttons.
std::string quantizeLabel(LaunchQuantize q);

/// Context menus. The scene menu's `startRename` opens the scene's name field.
void appendClipMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot);
void appendEmptySlotMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot);
void appendSceneMenu(rack::ui::Menu* menu, EditorContext& ctx, int scene, std::function<void()> startRename);
/// The song's launch quantize choices.
void appendQuantizeMenu(rack::ui::Menu* menu, EditorContext& ctx);

/// Opens several clips together in the piano roll (EDITOR_UX §4.9, layered editing): `open` is
/// edited, the others show behind it in their colours, one click away.
void editTogether(EditorContext& ctx, const std::vector<ClipId>& clips, TrackId track, ClipId open);
/// The track a clip is on (in a slot or on the timeline), or an invalid ID.
TrackId trackOf(const Song& song, ClipId clip);

} // namespace tessera::clipActions
