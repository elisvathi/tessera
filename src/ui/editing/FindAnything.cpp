#include "FindAnything.hpp"

#include "../../model/DeviceTypes.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../widgets/Icons.hpp"
#include "ClipActions.hpp"
#include "DeviceActions.hpp"
#include "KeyActions.hpp"
#include "TransformMenu.hpp"

#include <algorithm>

namespace tessera::find {

namespace {

constexpr const char* kClipsAndTracks = "Clips and tracks";
constexpr const char* kCommands = "Commands";
constexpr const char* kDevicesAndAutomation = "Devices and automation";

/// Unfolds the group a track is in, so its row can show.
void unfoldGroupOf(EditorContext& ctx, TrackId track) {
    for (const TrackGroup& g : ctx.module()->song().groups)
        if (std::find(g.tracks.begin(), g.tracks.end(), track) != g.tracks.end())
            ctx.state().foldedGroups.erase(g.id.value);
}

/// Shows a track's row in the song pane, with the keys on it.
void showTrack(EditorContext& ctx, TrackId track) {
    EditorState& state = ctx.state();
    if (state.maximized == Pane::Detail)
        state.maximized.reset();
    unfoldGroupOf(ctx, track);
    state.selectedTrack = track;
    state.selectedTracks = {track};
    state.inspector.show(InspectorTab::Track);
    state.songTarget = SongTarget::Tracks;
    state.focus = Pane::Top;
}

/// Opens a clip in the lower pane, and shows where it sits in the song pane: its slot, or its place on the timeline.
void showClip(EditorContext& ctx, TrackId track, ClipId clip, int scene, ArrangementId placed) {
    EditorState& state = ctx.state();
    const Track* t = ctx.module()->song().findTrack(track);
    if (!t || !ctx.module()->song().findClip(clip))
        return;
    unfoldGroupOf(ctx, track);
    if (state.maximized == Pane::Top)
        state.maximized.reset();
    clipActions::select(ctx, track, clip);
    if (scene >= 0) {
        clipActions::pickSlot(ctx, track, scene, true);
    } else {
        state.clipsWide = false;
        state.clipSelection = {placed};
        state.songTarget = SongTarget::Clips;
        for (const ArrangerClip& a : t->arrangement)
            if (a.id == placed)
                state.revealSpan = {a.position, a.position + a.length};
    }
    if (ctx.devicesFillPane)
        deviceActions::setStripOpen(ctx, false);
    state.focus = Pane::Detail;
}

void addClipsAndTracks(std::vector<SearchItem>& out, EditorContext& ctx) {
    EditorContext* c = &ctx;
    const Song& song = ctx.module()->song();
    // Tracks and clips under the names people gave them; a clip with no name goes by its track.
    for (size_t i = 0; i < song.tracks.size(); i++) {
        const Track& t = song.tracks[i];
        SearchItem track;
        track.group = kClipsAndTracks;
        track.name = t.name;
        track.description = "Track " + std::to_string(i + 1);
        track.color = theme::track(t.color);
        track.pick = [c, id = t.id](int) {
            if (c->module() && c->module()->song().findTrack(id))
                showTrack(*c, id);
        };
        out.push_back(std::move(track));
        auto addClip = [&](const Clip& clip, const std::string& where, int scene, ArrangementId placed) {
            SearchItem item;
            item.group = kClipsAndTracks;
            item.name = clip.name.empty() ? t.name : clip.name;
            item.description = t.name + " · " + where;
            item.color = theme::track(clip.shownColor(t.color));
            item.pick = [c, track = t.id, id = clip.id, scene, placed](int) {
                if (c->module())
                    showClip(*c, track, id, scene, placed);
            };
            out.push_back(std::move(item));
        };
        for (size_t s = 0; s < t.slots.size(); s++)
            if (const Clip* clip = t.slots[s].clip ? song.findClip(*t.slots[s].clip) : nullptr)
                addClip(*clip, "clip " + std::to_string(s + 1), int(s), ArrangementId());
        for (const ArrangerClip& a : t.arrangement)
            if (const Clip* clip = song.findClip(a.clip))
                addClip(*clip, "timeline, bar " + std::to_string(song.meter().barIndex(a.position) + 1), -1, a.id);
    }
}

/// The icon of a command: its own where it has one, else its group's.
const char* iconOf(const ActionInfo& info) {
    switch (info.action) {
    case Action::WidenClips:
        return icons::kClips;
    case Action::ShowTimeline:
        return icons::kTimeline;
    case Action::ShowNotes:
        return icons::kNotes;
    case Action::ToggleDevices:
        return icons::kDevices;
    case Action::ToggleMixer:
        return icons::kMixer;
    case Action::ToggleNoteCurves:
        return icons::kNoteCurve;
    case Action::ToggleClipAutomation:
        return icons::kAutomation;
    case Action::ToggleInspector:
        return icons::kInspector;
    case Action::MaximizePane:
        return icons::kFullSize;
    case Action::PlayStop:
        return icons::kLaunch;
    case Action::Stop:
        return icons::kStop;
    case Action::Record:
        return icons::kRecording;
    case Action::ToggleLoop:
    case Action::LoopToSelection:
        return icons::kLoop;
    case Action::Copy:
        return icons::kCopy;
    case Action::Cut:
        return icons::kCut;
    case Action::Paste:
    case Action::PasteAtOriginalTime:
        return icons::kPaste;
    case Action::Duplicate:
        return icons::kDuplicate;
    case Action::Delete:
    case Action::DeleteClosingGap:
    case Action::DeleteTime:
        return icons::kDelete;
    case Action::Undo:
        return icons::kReset;
    case Action::Split:
        return icons::kSplit;
    case Action::Glue:
        return icons::kJoin;
    case Action::Tie:
        return icons::kLink;
    case Action::Quantize:
    case Action::QuantizeDialog:
        return icons::kQuantize;
    case Action::Bounce:
        return icons::kBounce;
    case Action::SelectAll:
        return icons::kSelectAll;
    case Action::ToolPointer:
        return icons::kSelect;
    case Action::ToolErase:
        return icons::kErase;
    case Action::ToolMute:
    case Action::MuteTracks:
        return icons::kMute;
    case Action::GridNarrower:
    case Action::GridWider:
    case Action::GridTriplet:
    case Action::SnapToggle:
        return icons::kSnap;
    case Action::ScaleFold:
        return icons::kKey;
    case Action::AddInstrumentTrack:
        return icons::kAdd;
    case Action::AddDrumTrack:
    case Action::ToggleDrumView:
        return icons::kDrum;
    case Action::GroupTracks:
        return icons::kGroup;
    case Action::AddMarker:
        return icons::kMarker;
    case Action::Help:
        return icons::kHelp;
    case Action::ExportMidi:
    case Action::ExportAudio:
        return icons::kExport;
    case Action::ImportAudio:
        return icons::kImport;
    default:
        break;
    }
    std::string group = info.group;
    return group == "Transport"                           ? icons::kTime
           : group == "Tools"                             ? icons::kDraw
           : group == "Views" || group == "Zoom and grid" ? icons::kView
           : group == "Tracks"                            ? icons::kLanes
                                                          : icons::kEdit;
}

/// Whether a command makes sense picked from a list: not a key to hold, not one that acts at the mouse, not one that
/// needs an open curve, and not the small steps the arrow keys make.
bool listed(const ActionInfo& info) {
    if (isCurveAction(info.action) || info.chords.empty() || info.chords.front().hold || info.scope == Scope::Clips)
        return false;
    switch (info.action) {
    case Action::FindAnything:
    case Action::PlayFromMouse:
    case Action::PasteAtMouse:
    case Action::Close:
    case Action::SwitchPane:
        return false;
    default:
        break;
    }
    int key = info.chords.front().key;
    return key != GLFW_KEY_UP && key != GLFW_KEY_DOWN && key != GLFW_KEY_LEFT && key != GLFW_KEY_RIGHT;
}

void addCommands(std::vector<SearchItem>& out, EditorContext& ctx, const std::function<void(Action)>& run,
                 PianoRollView* roll) {
    EditorContext* c = &ctx;
    auto add = [&](const char* icon, std::string name, std::string right, std::string keywords,
                   std::function<void()> action) {
        SearchItem item;
        item.group = kCommands;
        item.name = std::move(name);
        item.keywords = std::move(keywords);
        item.icon = icon;
        item.right = std::move(right);
        item.pick = [action = std::move(action)](int) { action(); };
        out.push_back(std::move(item));
    };
    for (const ActionInfo& info : actionTable()) {
        if (!listed(info))
            continue;
        std::string name = info.label;
        // The remarks in brackets are about the key or the button, not the command.
        if (size_t note = name.find(" ("); note != std::string::npos)
            name.erase(note);
        add(iconOf(info), name, shortcutLabel(info.action), info.group,
            [c, run, action = info.action, scope = info.scope] {
                if (!c->module())
                    return;
                if (scope == Scope::TopPane || scope == Scope::DetailPane)
                    c->state().focus = scope == Scope::TopPane ? Pane::Top : Pane::Detail;
                run(action);
            });
    }
    add(icons::kKey, "Song key…", "", "scale root minor major",
        [c] { keyActions::openKeyPicker(*c, std::nullopt, false); });
    if (roll)
        for (transformMenu::Command& t : transformMenu::commands(*roll))
            add(icons::kChange, t.name, "", "change notes transform", std::move(t.run));
}

void addDevicesAndAutomation(std::vector<SearchItem>& out, EditorContext& ctx) {
    EditorContext* c = &ctx;
    const Song& song = ctx.module()->song();
    const Track* t = deviceActions::track(ctx);
    ChainOwner owner = deviceActions::shownChain(ctx);
    const std::vector<Device>* chain = t && t->type != TrackType::Audio ? devicesOf(song, owner) : nullptr;
    if (chain) {
        const Clip* clip = owner.isClip() ? song.findClip(owner.clip) : nullptr;
        std::string to = " · add to " + (clip && !clip->name.empty() ? clip->name : t->name);
        if (int(chain->size()) < kMaxDevices)
            for (int i = 0; i < kDeviceTypeCount; i++) {
                const devices::TypeInfo& info = devices::deviceInfo(DeviceType(i));
                SearchItem item;
                item.group = kDevicesAndAutomation;
                item.name = info.name;
                item.description = "Note device" + to;
                item.keywords = std::string(info.description) + " " + info.keywords;
                item.icon = icons::kDevices;
                item.pick = [c, owner, type = DeviceType(i)](int) { deviceActions::addDeviceTo(*c, owner, type, -1); };
                out.push_back(std::move(item));
            }
        ModulatorPlace place{clip ? ModLevel::Clip : ModLevel::Track, t->id, DeviceId(), clip ? clip->id : ClipId()};
        for (int i = 0; i < kModulatorTypeCount; i++) {
            const devices::TypeInfo& info = devices::modulatorInfo(ModulatorType(i));
            SearchItem item;
            item.group = kDevicesAndAutomation;
            item.name = info.name;
            item.description = "Modulator" + to;
            item.keywords = std::string(info.description) + " " + info.keywords;
            item.icon = icons::kWobble;
            item.pick = [c, place, type = ModulatorType(i)](int) { deviceActions::addModulatorTo(*c, place, type); };
            out.push_back(std::move(item));
        }
    }
    auto addLanes = [&](const std::vector<AutomationEnvelope>& lanes, LaneOwner laneOwner, TrackId track,
                        const std::string& where) {
        for (const AutomationEnvelope& lane : lanes) {
            SearchItem item;
            item.group = kDevicesAndAutomation;
            item.name = lane.name;
            item.description = "Automation in " + where;
            item.icon = icons::kAutomation;
            item.pick = [c, laneOwner, track, id = lane.id](int) {
                TesseraModule* m = c->module();
                if (!m || !findLane(m->song(), laneOwner, id))
                    return;
                bool onTrack = laneOwner.track.valid();
                if (onTrack && track != m->song().master.id)
                    showTrack(*c, track);
                c->state().mixerOpen = false;
                deviceActions::showLane(*c, laneOwner, id);
                c->state().focus = onTrack ? Pane::Top : Pane::Detail;
            };
            out.push_back(std::move(item));
        }
    };
    addLanes(song.master.automation, LaneOwner::ofTrack(song.master.id), song.master.id, "the song");
    for (const Track& track : song.tracks) {
        addLanes(track.automation, LaneOwner::ofTrack(track.id), track.id, track.name);
        auto clipLanes = [&](ClipId id) {
            if (const Clip* clip = song.findClip(id))
                addLanes(clip->automation, LaneOwner::ofClip(id), track.id,
                         clip->name.empty() ? track.name : clip->name);
        };
        for (const ClipSlot& slot : track.slots)
            if (slot.clip)
                clipLanes(*slot.clip);
        // A clip placed many times on the timeline has its lanes once.
        std::vector<ClipId> seen;
        for (const ArrangerClip& a : track.arrangement)
            if (std::find(seen.begin(), seen.end(), a.clip) == seen.end()) {
                seen.push_back(a.clip);
                clipLanes(a.clip);
            }
    }
}

} // namespace

std::vector<SearchItem> items(EditorContext& ctx, std::function<void(Action)> run, PianoRollView* roll) {
    std::vector<SearchItem> out;
    if (!ctx.module())
        return out;
    addClipsAndTracks(out, ctx);
    addCommands(out, ctx, run, roll);
    addDevicesAndAutomation(out, ctx);
    return out;
}

void open(EditorContext& ctx, std::function<void(Action)> run, PianoRollView* roll) {
    SearchListOptions options;
    options.palette = true;
    options.placeholder = "Clip, track, command, device or automation";
    options.pickVerb = "open";
    openSearchList(items(ctx, std::move(run), roll), options);
}

} // namespace tessera::find
