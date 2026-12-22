#pragma once

#include "../../model/TrackCommands.hpp"
#include "../EditorContext.hpp"

#include <rack.hpp>

/// Track operations shared by header clicks, context menus and keyboard shortcuts, so each exists once.
/// Operations on "the clicked track" act on the whole selection when the clicked track is part of it
/// (EDITOR_UX §6.2: select several headers to mute, solo or colour them together).
namespace tessera::trackActions {

/// "Auto (3)", "3", or "4 per channel (12)" with playheads: the track's voice setting, and the channel count it
/// sends when that differs from the setting.
std::string voicesLabel(const Song& song, const Track& track);
/// "Rotate", "Reuse", "Reset" or "Channel".
const char* allocationName(VoiceAllocation a);

/// The tracks an operation on `clicked` applies to: the selection if `clicked` is in it, else just `clicked`.
std::vector<TrackId> targets(EditorContext& ctx, TrackId clicked);
/// The selected tracks, or the track the piano roll shows when nothing is multi-selected.
std::vector<TrackId> selection(EditorContext& ctx);

/// Selects one track (header click), a range (Shift) or toggles one (Ctrl/Cmd).
void click(EditorContext& ctx, TrackId id, bool range, bool toggle);

/// Adds a track after the selected one (or at the end) and selects it.
/// A song holds at most kMaxTracks tracks; adding past that does nothing and says so.
constexpr const char* kTracksFull = "A song holds at most 64 tracks";
bool canAdd(const Song& song, size_t count);
void add(EditorContext& ctx, TrackType type);
void duplicateSelected(EditorContext& ctx);
void deleteSelected(EditorContext& ctx);
void groupSelected(EditorContext& ctx);

/// "Automate in the timeline" on a fader or pan (docs/design/AUDIO_MIXER.md §7.3): adds the track's fader lane
/// (`pan` false) or pan lane, starting at the strip's current value, and opens its lanes. A track that has one already
/// just opens it.
void automateMix(EditorContext& ctx, TrackId track, bool pan, SendFrom part = {});
/// Adds the song's Tempo lane under the Master row (flat at the TEMPO knob, so nothing changes until points are
/// drawn) and opens it; a song that has one just opens it.
void automateTempo(EditorContext& ctx);

void toggleMute(EditorContext& ctx, TrackId clicked);
/// Toggles solo, keeping the other soloed tracks with `additive` (a click on S) or un-soloing them (Shift+click).
void toggleSolo(EditorContext& ctx, TrackId clicked, bool additive);
/// Solos `track` and un-solos every other track, whether or not it was soloed already. Shift+click on an input's S
/// uses it, so its track ends up the only one heard.
void soloOnly(EditorContext& ctx, TrackId track);
/// Arms for recording the same way as solo: exclusive, or added with `additive`.
void toggleArm(EditorContext& ctx, TrackId clicked, bool additive);
/// A new automation lane on the track's first free AUTO channel; shows the track's lanes. Returns its ID, invalid
/// when every channel has a lane.
AutomationId addAutomationLane(EditorContext& ctx, TrackId track);
/// The MIDI controls offered by name when adding a lane or picking what it records from.
const std::vector<MidiControl>& commonMidiControls();
/// A control's name in a menu: its lane name, with where pitch bend and pressure play.
std::string midiControlMenuName(MidiControl control);
/// A new lane on `owner` (a track or one of `track`'s clips) that records `control`: pitch bend and pressure play
/// into the voices, a CC on the next free AUTO channel. If the owner already has one, that lane is shown instead.
void addMidiLane(EditorContext& ctx, TrackId track, LaneOwner owner, MidiControl control);
/// The MIDI controls a lane can record and send, by name or CC number; picking one adds its lane and shows it.
void appendMidiLaneItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, LaneOwner owner);
/// The "add a lane" items: an empty lane to draw, a lane a modulator moves and a knob to automate (track lanes), and
/// a MIDI control by name or CC number.
void appendAddLaneItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, LaneOwner owner);
/// A new lane that waits for a knob touched in the rack: it maps the knob, takes its name, and records it when the
/// track records.
void automateKnob(EditorContext& ctx, TrackId track);
/// A new lane moved by a new track modulator of `type` and named after it, as one undo step; the modulator's settings
/// open (docs/DECISIONS.md §211). Mapping a knob to the lane is left to the lane menu.
void addModulatorLane(EditorContext& ctx, TrackId track, ModulatorType type);
/// A new note curve on the track (docs/DECISIONS.md §212), shown in the lower lane. A toast says why when there is
/// no room.
void addNoteCurve(EditorContext& ctx, TrackId track);
/// Opens a field to rename note curve `slot` of the track.
void startRenameNoteCurve(EditorContext& ctx, TrackId track, int slot);
/// Rename, its AUTO channel and delete, for note curve `slot` of the track.
void appendNoteCurveItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot);
/// Arm, input, MIDI channel and monitoring items for a track menu.
void appendRecordMenu(rack::ui::Menu* menu, EditorContext& ctx, const std::vector<TrackId>& ids);
/// The voice counts (Auto, 1..16) for the track menu and the inspector.
void appendVoicesItems(rack::ui::Menu* menu, EditorContext& ctx, const std::vector<TrackId>& ids);
/// What a track plays besides its clips: nothing, the external inputs, or another track's notes after or before
/// its devices. Tracks that would make a loop are greyed out.
void appendInputItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId id);
/// "None", "External (MIDI)", "MELODY (after devices)".
std::string inputLabel(const Song& song, const Track& track);
void rename(EditorContext& ctx, TrackId id, const std::string& name);
void renameGroup(EditorContext& ctx, GroupId id, const std::string& name);

/// Moves tracks (drag in the headers). See moveTracks() for `before` and `group`.
void move(EditorContext& ctx, const std::vector<TrackId>& ids, int before, std::optional<GroupId> group);

/// Context menus. `startRename` opens the inline name field in the headers.
void appendTrackMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId clicked, std::function<void()> startRename);
void appendGroupMenu(rack::ui::Menu* menu, EditorContext& ctx, GroupId group, std::function<void()> startRename);

/// Solo command for a set of tracks: toggles them, and un-soloes every other track unless `additive`.
CommandPtr soloCommand(const Song& song, const std::vector<TrackId>& ids, bool additive);

} // namespace tessera::trackActions
