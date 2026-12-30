#include "ClipActions.hpp"

#include "DeviceActions.hpp"

#include "AudioActions.hpp"
#include "BounceActions.hpp"
#include "ImportMidi.hpp"
#include "NextActionMenu.hpp"

#include "ExportMidi.hpp"
#include "TrackActions.hpp"

#include "../../model/Arrangement.hpp"
#include "../../model/ArrangementEdits.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/DrumKit.hpp"
#include "../../model/LauncherCommands.hpp"
#include "../../model/OpenFile.hpp"
#include "../../model/Serialize.hpp"
#include "../../model/TrackColors.hpp"
#include "../../module/TesseraModule.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "ClipAutomationActions.hpp"
#include "KeyActions.hpp"

#include <osdialog.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace tessera::clipActions {

namespace {

const char* const kQuantizeLabels[] = {"None", "1/16", "1/4", "1 bar", "2 bars", "4 bars"};
constexpr LaunchQuantize kQuantizeChoices[] = {LaunchQuantize::Off,     LaunchQuantize::Sixteenth,
                                               LaunchQuantize::Quarter, LaunchQuantize::Bar,
                                               LaunchQuantize::TwoBars, LaunchQuantize::FourBars};
constexpr const char* kClipFileExtension = ".tessera-clip";

const Clip* clipAt(const Song& song, TrackId track, int slot) {
    const Track* t = song.findTrack(track);
    if (!t || slot < 0 || slot >= int(t->slots.size()) || !t->slots[size_t(slot)].clip)
        return nullptr;
    return song.findClip(*t->slots[size_t(slot)].clip);
}

/// The clip now in a slot, selected after an edit put it there.
void selectSlot(EditorContext& ctx, TrackId track, int slot) {
    if (const Clip* c = clipAt(ctx.module()->song(), track, slot))
        select(ctx, track, c->id);
}

std::string sceneLabel(const Song& song, int scene) {
    const Scene& s = song.scenes[size_t(scene)];
    return s.name.empty() ? "Scene " + std::to_string(scene + 1) : s.name;
}

/// File names keep letters, digits, spaces, dashes and underscores.
std::string fileSafe(const std::string& name) {
    std::string out;
    for (char ch : name)
        out += (std::isalnum((unsigned char)ch) || ch == ' ' || ch == '-' || ch == '_') ? ch : '_';
    return out.empty() ? "clip" : out;
}

std::string pickFile(osdialog_file_action action, const std::string& name) {
    osdialog_filters* filters = osdialog_filters_parse("Tessera clip:tessera-clip");
    char* path = osdialog_file(action, nullptr, name.empty() ? nullptr : name.c_str(), filters);
    osdialog_filters_free(filters);
    std::string result = path ? path : "";
    std::free(path);
    return result;
}

void performScene(EditorContext& ctx, int scene, Scene after, const std::string& name) {
    TesseraModule* m = ctx.module();
    m->perform(setScene(m->song(), scene, std::move(after), name));
}

} // namespace

int slotOf(const Track& track, ClipId clip) {
    if (!clip.valid())
        return -1;
    for (size_t i = 0; i < track.slots.size(); i++)
        if (track.slots[i].clip == clip)
            return int(i);
    return -1;
}

ClipId shownClip(EditorContext& ctx, const Track& track) {
    TesseraModule* m = ctx.module();
    if (!m)
        return ClipId();
    const Song& song = m->song();
    ClipId selected = ctx.state().selectedClip;
    bool onTrack =
        slotOf(track, selected) >= 0 || std::any_of(track.arrangement.begin(), track.arrangement.end(),
                                                    [&](const ArrangerClip& a) { return a.clip == selected; });
    if (onTrack && song.findClip(selected))
        return selected;
    int playing = m->launcherStatus(track.id).playing;
    if (const Clip* c = clipAt(song, track.id, playing))
        return c->id;
    // A track whose clips are on the timeline: the one under the playhead, else the earliest one. They come
    // first while the arranger is showing, so stepping through tracks there opens what the timeline holds.
    auto timelineClip = [&]() -> ClipId {
        if (track.arrangement.empty())
            return ClipId();
        if (const ArrangerClip* a = instanceAt(track, Tick(m->playheadTicks())))
            return a->clip;
        return std::min_element(track.arrangement.begin(), track.arrangement.end(),
                                [](const ArrangerClip& x, const ArrangerClip& y) { return x.position < y.position; })
            ->clip;
    };
    if (m->playMode() == PlayMode::Arranger)
        if (ClipId id = timelineClip(); song.findClip(id))
            return id;
    if (const Clip* first = song.activeClip(track))
        return first->id;
    ClipId id = timelineClip();
    return song.findClip(id) ? id : ClipId();
}

bool fitsTrack(const Song& song, ClipId clip, TrackId track) {
    const Clip* c = song.findClip(clip);
    const Track* t = song.findTrack(track);
    return c && t && c->audio.has_value() == (t->type == TrackType::Audio);
}

void select(EditorContext& ctx, TrackId track, ClipId clip) {
    EditorState& state = ctx.state();
    state.selectedTrack = track;
    state.selectedTracks = {track};
    state.selectedClip = clip;
    state.inspector.show(InspectorTab::Clip);
    ctx.state().mixerOpen = false;
}

void pickSlot(EditorContext& ctx, TrackId track, int scene, bool reveal) {
    TesseraModule* m = ctx.module();
    if (!m || !m->song().findTrack(track))
        return;
    EditorState& state = ctx.state();
    const Clip* clip = clipAt(m->song(), track, scene);
    state.selectedTrack = track;
    state.selectedTracks = {track};
    if (clip)
        state.selectedClip = clip->id;
    state.inspector.show(clip ? InspectorTab::Clip : InspectorTab::Track);
    // A slot's clip has no timeline length, so the timeline's selection goes (the piano roll would show its length).
    state.clipSelection.clear();
    state.songTarget = SongTarget::Slots;
    state.slotCursor = {track, scene, state.selectedClip, reveal};
}

int pickedScene(EditorContext& ctx) {
    const EditorState& state = ctx.state();
    const SlotCursor& cursor = state.slotCursor;
    if (cursor.track == state.selectedTrack && cursor.clip == state.selectedClip)
        return cursor.scene;
    const Track* t = ctx.module() ? ctx.module()->song().findTrack(state.selectedTrack) : nullptr;
    int slot = t && state.selectedClip.valid() ? slotOf(*t, state.selectedClip) : -1;
    return slot >= 0 ? slot : cursor.scene;
}

void editTogether(EditorContext& ctx, const std::vector<ClipId>& clips, TrackId track, ClipId open) {
    std::vector<ClipId> unique;
    for (ClipId id : clips)
        if (std::find(unique.begin(), unique.end(), id) == unique.end())
            unique.push_back(id);
    ctx.state().layered = unique.size() > 1 ? unique : std::vector<ClipId>();
    select(ctx, track, open);
    ctx.state().focus = Pane::Detail;
}

TrackId trackOf(const Song& song, ClipId clip) {
    for (const Track& t : song.tracks) {
        for (const ClipSlot& s : t.slots)
            if (s.clip == clip)
                return t.id;
        for (const ArrangerClip& a : t.arrangement)
            if (a.clip == clip)
                return t.id;
    }
    return TrackId();
}

void create(EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    const Track* onto = song.findTrack(track);
    if (clipAt(song, track, slot) || !onto || onto->type == TrackType::Audio)
        return;
    m->perform(createClip(song, track, slot, ticksPerBar(song.timeSig), m->newId<ClipId>()));
    selectSlot(ctx, track, slot);
    // Trello 14 Oct: on a fresh song, drawing a clip and pressing Play played nothing until its slot was launched.
    // A track that plays nothing takes its new clip, the way a song starts on each track's first clip.
    LauncherStatus status = m->launcherStatus(track);
    if (m->playMode() == PlayMode::Launcher && status.playing == kNoSlot && status.queued == kNothingQueued)
        m->launch({LaunchEvent::Kind::Slot, track.value, slot, false, false});
}

void createInFirstEmpty(EditorContext& ctx, TrackId track) {
    TesseraModule* m = ctx.module();
    const Track* t = m->song().findTrack(track);
    if (!t)
        return;
    for (size_t i = 0; i < t->slots.size(); i++) {
        if (!t->slots[i].clip) {
            create(ctx, track, int(i));
            return;
        }
    }
    int at = int(t->slots.size());
    insertScene(ctx, at);
    create(ctx, track, at);
}

namespace {

constexpr int kNewTimelineClipBars = 4; // what the piano roll shows of a track with no clip

/// The first tick of the bar `tick` is in.
Tick barOf(const Song& song, double tick) { return song.meter().barLineAtOrBefore(Tick(std::max(0.0, tick))); }

/// `at` when `length` ticks fit there on `track`, else the first free bar they fit in.
Tick freeBar(const Song& song, const Track& track, Tick at, Tick length) {
    for (const ArrangerClip& a : track.arrangement)
        if (a.position < at + length && instanceEnd(a) > at)
            return arrange::firstFreeBar(song, track.id, length);
    return at;
}

/// Selects a clip just put on the timeline, so the piano roll shows it from there.
void showPlaced(EditorContext& ctx, TrackId track, ClipId clip, ArrangementId instance) {
    select(ctx, track, clip);
    ctx.state().clipSelection = {instance};
}

} // namespace

void createWherePlayed(EditorContext& ctx, TrackId track, std::optional<double> at) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t || t->type == TrackType::Audio)
        return;
    if (m->playMode() != PlayMode::Arranger) {
        createInFirstEmpty(ctx, track);
        return;
    }
    const Song& song = m->song();
    Tick length = kNewTimelineClipBars * ticksPerBar(song.timeSig);
    ClipId clip = m->newId<ClipId>();
    ArrangementId instance = m->newId<ArrangementId>();
    m->perform(arrange::drawClip(
        song, track, freeBar(song, *t, barOf(song, at.value_or(m->playheadTicks())), length), length, clip, instance,
        [m] { return m->newId<ArrangementId>(); }, ctx.state().stackClips));
    showPlaced(ctx, track, clip, instance);
}

void placeOnTimeline(EditorContext& ctx, TrackId track, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    const Clip* c = m ? m->song().findClip(clip) : nullptr;
    if (!t || !c)
        return;
    const Song& song = m->song();
    Tick at = freeBar(song, *t, barOf(song, m->playheadTicks()), std::max(c->length, c->playEnd() - c->playStart()));
    m->perform(
        arrange::placeClip(song, track, clip, at, [m] { return m->newId<ArrangementId>(); }, ctx.state().stackClips));
    if (const Track* now = m->song().findTrack(track))
        for (const ArrangerClip& a : now->arrangement)
            if (a.clip == clip && a.position == at)
                showPlaced(ctx, track, clip, a.id);
}

void duplicate(EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    m->perform(duplicateSlotClip(m->song(), track, slot, m->ids()));
    selectSlot(ctx, track, slot + 1);
}

void remove(EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    m->perform(deleteSlotClip(m->song(), track, slot));
}

void move(EditorContext& ctx, TrackId fromTrack, int fromSlot, TrackId toTrack, int toSlot, bool copy) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    if (const Clip* moved = clipAt(song, fromTrack, fromSlot); moved && !fitsTrack(song, moved->id, toTrack)) {
        ctx.toast(moved->audio ? "An audio clip can only go on an audio track"
                               : "A note clip can't go on an audio track");
        return;
    }
    m->perform(copy ? copySlotClip(song, fromTrack, fromSlot, toTrack, toSlot, m->ids())
                    : moveSlotClip(song, fromTrack, fromSlot, toTrack, toSlot));
    selectSlot(ctx, toTrack, toSlot);
}

void rename(EditorContext& ctx, ClipId clip, const std::string& name) {
    TesseraModule* m = ctx.module();
    m->perform(setClipField(m->song(), clip, &Clip::name, name, "Rename clip"));
}

void appendColorMenu(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips) {
    TesseraModule* m = ctx.module();
    std::optional<uint32_t> shared; // the clips' colour when they all have the same one
    for (size_t i = 0; i < clips.size(); i++)
        if (const Clip* clip = m->song().findClip(clips[i]))
            shared = i == 0 || (shared && *shared == clip->ownColor) ? std::optional<uint32_t>(clip->ownColor)
                                                                     : std::nullopt;
    EditorContext* c = &ctx;
    auto setColor = [c, clips](uint32_t color) {
        TesseraModule* mod = c->module();
        std::string name =
            clips.size() == 1 ? "Change clip colour" : "Change colour of " + std::to_string(clips.size()) + " clips";
        auto all = std::make_unique<CompoundCommand>(name);
        for (ClipId id : clips)
            all->add(setClipField(mod->song(), id, &Clip::ownColor, color, name));
        if (!all->empty())
            mod->perform(std::move(all));
    };
    menu->addChild(menus::submenu(
        icons::kColour, "Colour", shared && *shared == 0 ? "Track colour" : "",
        [shared, setColor](rack::ui::Menu* sub) {
            sub->addChild(menus::check(
                "Track colour", "", [shared] { return shared && *shared == 0; }, [setColor] { setColor(0); }));
            sub->addChild(menus::separator());
            sub->addChild(menus::swatches([shared](uint32_t color) { return shared && *shared == color; }, setColor));
        }));
}

namespace {

/// The clips among `clips` that hold notes: audio clips have no devices.
std::vector<ClipId> noteClips(const Song& song, std::vector<ClipId> clips) {
    clips.erase(std::remove_if(clips.begin(), clips.end(),
                               [&](ClipId id) {
                                   const Clip* c = song.findClip(id);
                                   return !c || c->isAudio();
                               }),
                clips.end());
    return clips;
}

/// How many of the clips play through their own devices, and how many keep some.
struct OwnChains {
    int own = 0, kept = 0;
};
OwnChains ownChains(const Song& song, const std::vector<ClipId>& clips) {
    OwnChains n;
    for (ClipId id : clips) {
        const Clip* c = song.findClip(id);
        n.own += c->usesOwnChain();
        n.kept += c->hasOwnChain;
    }
    return n;
}

} // namespace

void appendDevicesItems(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips) {
    if (!ctx.module())
        return;
    clips = noteClips(ctx.module()->song(), std::move(clips));
    if (clips.empty())
        return;
    auto [own, kept] = ownChains(ctx.module()->song(), clips);
    EditorContext* c = &ctx;
    // One undo step for all the clips.
    auto each = [c, clips](const std::string& name, auto make) {
        TesseraModule* mod = c->module();
        if (!mod)
            return;
        // Each made on the song as the ones before left it.
        Song work = mod->song();
        auto all = std::make_unique<CompoundCommand>(name);
        for (ClipId id : clips) {
            CommandPtr one = make(work, id, mod);
            if (one) {
                one->apply(work);
                all->add(std::move(one));
            }
        }
        if (!all->empty())
            mod->perform(std::move(all));
        c->trackChainOpened = false;
    };
    int n = int(clips.size());
    menu->addChild(menus::check(
        "Play through the track's devices", "", [own = own] { return own == 0; },
        [each] {
            each("Play through the track's devices",
                 [](const Song& song, ClipId id, TesseraModule*) { return playTrackChain(song, id); });
        }));
    menu->addChild(menus::check(
        "Play through its own devices", kept < n ? "a copy of the track's" : "", [own = own, n] { return own == n; },
        [each, c] {
            each("Play through own devices",
                 [](const Song& song, ClipId id, TesseraModule* mod) { return playOwnChain(song, id, mod->ids()); });
            deviceActions::setStripOpen(*c, true);
        }));
    menu->addChild(menus::separator());
    if (n == 1 && kept == 1)
        menu->addChild(menus::item(icons::kDevices, "Use its devices for the whole track", "", [c, clips] {
            TesseraModule* mod = c->module();
            if (!mod)
                return;
            TrackId track = trackUsing(mod->song(), clips[0]);
            CommandPtr command = useOwnChainForTrack(mod->song(), clips[0], track, mod->ids());
            if (!command) {
                c->toast("The track has no room for the clip's modulators");
                return;
            }
            mod->perform(std::move(command));
        }));
    auto* drop =
        menus::item(icons::kDelete, n == 1 ? "Delete its own devices" : "Delete their own devices", "", [each] {
            each("Delete own devices",
                 [](const Song& song, ClipId id, TesseraModule*) { return deleteOwnChain(song, id); });
        });
    drop->disabled = kept == 0;
    menu->addChild(drop);
}

void appendDevicesMenu(rack::ui::Menu* menu, EditorContext& ctx, std::vector<ClipId> clips) {
    if (!ctx.module())
        return;
    clips = noteClips(ctx.module()->song(), std::move(clips));
    if (clips.empty())
        return;
    int own = ownChains(ctx.module()->song(), clips).own;
    std::string state = own == int(clips.size()) ? "Own" : own == 0 ? "Track's" : "Mixed";
    EditorContext* c = &ctx;
    menu->addChild(menus::submenu(icons::kDevices, "Devices", state,
                                  [c, clips](rack::ui::Menu* sub) { appendDevicesItems(sub, *c, clips); }));
}

void appendScaleMenu(rack::ui::Menu* menu, EditorContext& ctx, ClipId clip) {
    EditorContext* c = &ctx;
    auto scale = [c, clip](double factor) {
        if (TesseraModule* m = c->module())
            m->perform(arrange::scaleClip(m->song(), clip, factor));
    };
    menu->addChild(menus::submenu(icons::kLength, "Length", "", [scale](rack::ui::Menu* sub) {
        sub->addChild(menus::item("\u00d72 longer", "half speed", [scale] { scale(2); }));
        sub->addChild(menus::item("\u00d7\u00bd shorter", "double speed", [scale] { scale(0.5); }));
        sub->addChild(menus::separator());
        sub->addChild(menus::label("Custom length, % (Enter)"));
        sub->addChild(new MenuTextField("150", [scale](const std::string& text) {
            char* end = nullptr;
            double percent = std::strtod(text.c_str(), &end);
            if (end != text.c_str() && percent >= 1 && percent <= 1600)
                scale(percent / 100);
        }));
    }));
}

void startRename(EditorContext& ctx, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Clip* c = m ? m->song().findClip(clip) : nullptr;
    if (!c)
        return;
    EditorContext* cx = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Clip name"));
    auto* field = new MenuTextField(c->name, [cx, clip](const std::string& name) {
        // The clip may be gone by the time the field closes (an undo meanwhile).
        if (cx->module() && cx->module()->song().findClip(clip))
            rename(*cx, clip, name);
    });
    menu->addChild(field);
    APP->event->setSelectedWidget(field);
}

void exportClip(EditorContext& ctx, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Clip* c = m ? m->song().findClip(clip) : nullptr;
    if (!c)
        return;
    std::string path = pickFile(OSDIALOG_SAVE, fileSafe(c->name) + kClipFileExtension);
    if (path.empty())
        return;
    if (!rack::string::endsWith(path, kClipFileExtension))
        path += kClipFileExtension;
    json_t* fileJ = clipFileToJson(*c);
    char* dumped = json_dumps(fileJ, JSON_INDENT(2));
    bool saved = dumped && writeWholeFile(path, dumped);
    std::free(dumped);
    if (!saved)
        WARN("Tessera: could not write clip file %s", path.c_str());
    json_decref(fileJ);
}

void importClip(EditorContext& ctx, TrackId track, int slot) {
    std::string path = pickFile(OSDIALOG_OPEN, "");
    TesseraModule* m = ctx.module(); // the dialog blocks; the module may be gone when it returns
    if (path.empty() || !m)
        return;
    json_error_t error;
    std::string text;
    json_t* fileJ = readWholeFile(path, text) ? json_loadb(text.data(), text.size(), 0, &error) : nullptr;
    std::optional<Clip> clip = fileJ ? clipFileFromJson(fileJ) : std::nullopt;
    if (fileJ)
        json_decref(fileJ);
    if (!clip) {
        WARN("Tessera: %s is not a Tessera clip file", path.c_str());
        return;
    }
    m->perform(importClipToSlot(m->song(), track, slot, *clip, m->ids()));
    selectSlot(ctx, track, slot);
}

void insertScene(EditorContext& ctx, int index) {
    TesseraModule* m = ctx.module();
    m->perform(tessera::insertScene(m->song(), index));
}

std::string quantizeLabel(LaunchQuantize q) { return kQuantizeLabels[int(q)]; }

namespace {

Tick playedLength(const Clip& clip) { return clip.playEnd() - clip.playStart(); }

/// A clip that doesn't loop, on a drum track with a lane that has its own steps: the lane repeats until the clip's
/// length, so the clip has a length to show and set, not only its last note.
bool lanesRepeat(const Song& song, const Clip& clip) {
    if (clip.loopMode == LoopMode::Loop)
        return false;
    const Track* t = song.findTrack(trackOf(song, clip.id));
    return t && t->type == TrackType::Drum &&
           std::any_of(t->drumLanes.begin(), t->drumLanes.end(),
                       [&](const DrumLane& l) { return hasOwnLoop(l, clip); });
}

} // namespace

Tick shownLength(const Song& song, const Clip& clip) {
    return lanesRepeat(song, clip) ? laneLoopsEnd(clip) : playedLength(clip);
}

std::string lengthLabel(const Song& song, const Clip& clip) {
    Tick length = shownLength(song, clip);
    Tick bar = ticksPerBar(song.timeSig), beat = ticksPerBeat(song.timeSig);
    char text[32];
    if (length % bar == 0)
        snprintf(text, sizeof(text), "%lld %s", (long long)(length / bar), length == bar ? "bar" : "bars");
    else
        snprintf(text, sizeof(text), "%.4g beats", double(length) / double(beat));
    return text;
}

void openLengthMenu(EditorContext& ctx, ClipId clipId) {
    if (ctx.module() && ctx.module()->song().findClip(clipId))
        appendLengthItems(menus::open(), ctx, clipId);
}

void appendLengthItems(rack::ui::Menu* menu, EditorContext& ctx, ClipId clipId) {
    TesseraModule* m = ctx.module();
    const Clip* clip = m ? m->song().findClip(clipId) : nullptr;
    if (!clip)
        return;
    EditorContext* c = &ctx;
    Tick bar = ticksPerBar(m->song().timeSig);
    Tick current = shownLength(m->song(), *clip);
    bool looping = clip->loopMode == LoopMode::Loop;
    bool repeats = lanesRepeat(m->song(), *clip);
    menu->addChild(menus::label(looping   ? "Loop length"
                                : repeats ? "Clip length: lanes with their own steps repeat to here"
                                          : "Clip length: up to its last note"));
    for (int bars : {1, 2, 4, 8, 16}) {
        if (!looping && !repeats)
            break; // without a loop the notes set the length
        Tick length = bars * bar;
        menu->addChild(menus::check(
            std::to_string(bars) + (bars == 1 ? " bar" : " bars"), "", [current, length] { return current == length; },
            [c, clipId, length, looping] {
                if (TesseraModule* m = c->module())
                    m->perform(looping ? setLoopLength(m->song(), clipId, length)
                                       : setClipLength(m->song(), clipId, length));
            }));
    }
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kLength, "Double", "copies the notes", [c, clipId] {
        if (TesseraModule* m = c->module())
            m->perform(doubleLoop(m->song(), clipId, m->ids()));
    }));
    auto* halve = menus::item(icons::kLength, "Halve", "", [c, clipId, current] {
        if (TesseraModule* m = c->module())
            m->perform(setLoopLength(m->song(), clipId, current / 2));
    });
    halve->disabled = current < 2 || !looping;
    menu->addChild(halve);
}

std::string chipText(EditorContext& ctx, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(ctx.state().selectedTrack) : nullptr;
    const Clip* cl = m ? m->song().findClip(clip) : nullptr;
    if (cl && !cl->name.empty())
        return cl->name;
    return t ? t->name : "No track";
}

std::string statusText(EditorContext& ctx, ClipId clip) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(ctx.state().selectedTrack) : nullptr;
    const Clip* cl = m ? m->song().findClip(clip) : nullptr;
    if (!t || !cl)
        return "";
    std::string text = cl->name.empty() || cl->name == t->name ? "" : t->name + "  ·  ";
    text += lengthLabel(m->song(), *cl);
    if (cl->usesOwnChain())
        text += "  ·  own devices";
    if (const Device* d = activePlayheads(*t, cl)) {
        size_t n = d->playheads.size();
        text += "  ·  read by " + std::to_string(n) + (n == 1 ? " playhead" : " playheads");
    }
    return text;
}

void openChipMenu(EditorContext& ctx, TrackId track, ClipId clip) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    const Clip* cl = m->song().findClip(clip);
    if (!cl) {
        TrackId selected = ctx.state().selectedTrack;
        menu->addChild(menus::item(icons::kAdd, "Create a clip", "double-click", [c, selected] {
            if (c->module() && c->module()->song().findTrack(selected))
                createWherePlayed(*c, selected);
        }));
        return;
    }
    ClipId id = cl->id;
    // Which track's notes show: the mouse way to switch, also when the notes are maximized (Ctrl+Up / Ctrl+Down).
    const Track* shown = m->song().findTrack(ctx.state().selectedTrack);
    menu->addChild(menus::submenu(icons::kLanes, "Track", shown ? shown->name : "", [c](rack::ui::Menu* sub) {
        TesseraModule* mod = c->module();
        if (!mod)
            return;
        sub->addChild(menus::item(icons::kUp, "Previous track", shortcutLabel(Action::PreviousTrack),
                                  [c] { c->selectTrackOffset(-1); }));
        sub->addChild(menus::item(icons::kDown, "Next track", shortcutLabel(Action::NextTrack),
                                  [c] { c->selectTrackOffset(+1); }));
        sub->addChild(menus::separator());
        for (const Track& t : mod->song().tracks) {
            TrackId id = t.id;
            sub->addChild(menus::check(
                t.name, "", [c, id] { return c->state().selectedTrack == id; },
                [c, id] { trackActions::click(*c, id, false, false); }));
        }
    }));
    menu->addChild(menus::separator());
    menu->addChild(menus::label(cl->name.empty() ? "Clip" : cl->name));
    menu->addChild(menus::item(icons::kRename, "Rename…", "", [c, id] { startRename(*c, id); }));
    menu->addChild(menus::toggle(
        icons::kLoop, "Loop", "",
        [c, id] {
            const Clip* x = c->module() ? c->module()->song().findClip(id) : nullptr;
            return x && x->loopMode == LoopMode::Loop;
        },
        [c, id](bool on) {
            if (TesseraModule* mod = c->module())
                mod->perform(setClipField(mod->song(), id, &Clip::loopMode, on ? LoopMode::Loop : LoopMode::Off,
                                          on ? "Loop clip" : "Play clip once"));
        }));
    // An audio clip gets its audio settings here, as in the timeline; length, Double and the files below are for notes.
    if (cl->isAudio()) {
        audioActions::appendAudioClipMenu(menu, ctx, id);
        return;
    }
    appendDevicesMenu(menu, ctx, {id});
    menu->addChild(menus::separator());
    appendLengthItems(menu, ctx, id);
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kSave, "Save as Tessera clip file…", "", [c, id] { exportClip(*c, id); }));
    menu->addChild(menus::item(icons::kExport, "Export as MIDI…", "",
                               [c, track, id] { exportMidi::openClips(*c, {{track, id}}); }));
}

void appendClipQuantizeItems(rack::ui::Menu* menu, EditorContext& ctx, ClipId id) {
    EditorContext* c = &ctx;
    auto set = [c, id](std::optional<LaunchQuantize> q) {
        TesseraModule* mod = c->module();
        mod->perform(setClipField(mod->song(), id, &Clip::launchQuantize, q, "Set clip launch quantize"));
    };
    auto isSet = [c, id](std::optional<LaunchQuantize> q) {
        const Clip* cl = c->module()->song().findClip(id);
        return cl && cl->launchQuantize == q;
    };
    menu->addChild(
        menus::check("Song setting", "", [isSet] { return isSet(std::nullopt); }, [set] { set(std::nullopt); }));
    for (LaunchQuantize q : kQuantizeChoices)
        menu->addChild(menus::check(quantizeLabel(q), "", [isSet, q] { return isSet(q); }, [set, q] { set(q); }));
}

void setLoop(EditorContext& ctx, ClipId clip, bool on) {
    if (TesseraModule* m = ctx.module())
        m->perform(setClipField(m->song(), clip, &Clip::loopMode, on ? LoopMode::Loop : LoopMode::Off,
                                on ? "Loop clip" : "Play clip once"));
}

void appendAutomationItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, ClipId clip) {
    EditorContext* c = &ctx;
    for (const ClipControl& control : clipAutomation::controls(ctx, track, clip))
        menu->addChild(menus::check(
            control.like.name, "", [on = control.curved] { return on; },
            [c, track, clip, control] {
                if (!c->module() || !c->module()->song().findClip(clip))
                    return;
                select(*c, track, clip);
                clipAutomation::showControl(*c, control);
            }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kTurnKnob, "Map a knob…", "", [c, track, clip] {
        if (!c->module() || !c->module()->song().findClip(clip))
            return;
        select(*c, track, clip);
        c->module()->startLearnForClip(track);
    }));
}

void appendClipMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    const Clip* clip = clipAt(m->song(), track, slot);
    if (!clip)
        return;
    EditorContext* c = &ctx;
    ClipId id = clip->id;
    // Every clip and track menu has the same order: do it, the thing itself, how it plays, what is in it, where it goes
    // (DECISIONS §222).
    const Track* owner = m->song().findTrack(track);
    menu->addChild(menus::title(clip->name.empty() ? "Clip" : clip->name, clip->ownColor ? clip->ownColor
                                                                          : owner        ? owner->color
                                                                                         : clip->color));
    menu->addChild(
        menus::item(icons::kLaunch, "Launch", "", [c, track, slot] { c->module()->launchSlot(track, slot); }));
    std::vector<ClipId> scene;
    for (const Track& t : m->song().tracks)
        if (t.type == TrackType::Instrument)
            if (const Clip* other = clipAt(m->song(), t.id, slot))
                scene.push_back(other->id);
    if (scene.size() > 1 && !clip->isAudio())
        menu->addChild(menus::item(icons::kTogether, "Edit this scene's clips together", "",
                                   [c, scene, track, id] { editTogether(*c, scene, track, id); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kRename, "Rename", "", [c, id] { startRename(*c, id); }));
    appendColorMenu(menu, ctx, {id});
    menu->addChild(menus::item(icons::kDuplicate, "Duplicate", shortcutLabel(Action::Duplicate),
                               [c, track, slot] { duplicate(*c, track, slot); }));
    menu->addChild(menus::item(icons::kDelete, "Delete", shortcutLabel(Action::Delete),
                               [c, track, slot] { remove(*c, track, slot); }));

    menu->addChild(menus::separator());
    menu->addChild(menus::toggle(
        icons::kLoop, "Loop", "",
        [c, id] {
            const Clip* cl = c->module()->song().findClip(id);
            return cl && cl->loopMode == LoopMode::Loop;
        },
        [c, id](bool on) {
            TesseraModule* mod = c->module();
            mod->perform(setClipField(mod->song(), id, &Clip::loopMode, on ? LoopMode::Loop : LoopMode::Off,
                                      on ? "Loop clip" : "Play clip once"));
        }));

    std::string current = clip->launchQuantize ? quantizeLabel(*clip->launchQuantize) : "Song";
    menu->addChild(menus::submenu(icons::kLaunchQuantize, "Launch quantize", current,
                                  [c, id](rack::ui::Menu* sub) { appendClipQuantizeItems(sub, *c, id); }));
    menu->addChild(menus::submenu(icons::kNext, "Next action", nextActionMenu::shortLabel(clip->next),
                                  [c, id](rack::ui::Menu* sub) { nextActionMenu::appendMenu(sub, *c, id); }));

    if (!clip->isAudio())
        appendScaleMenu(menu, ctx, id);
    menu->addChild(menus::separator());
    if (!clip->isAudio()) {
        if (owner && owner->type == TrackType::Instrument)
            menu->addChild(
                menus::item(icons::kKey, "Key\u2026",
                            clip->scaleOverride ? keyActions::keyLabel(m->song(), *clip->scaleOverride) : "Song",
                            [c, id] { keyActions::openKeyPicker(*c, id); }));
        appendDevicesMenu(menu, ctx, {id});
        size_t drawn = 0;
        for (const ClipControl& control : clipAutomation::controls(ctx, track, id))
            drawn += control.curved;
        menu->addChild(
            menus::submenu(icons::kAutomation, "Automation", drawn ? std::to_string(drawn) : "",
                           [c, track, id](rack::ui::Menu* sub) { appendAutomationItems(sub, *c, track, id); }));
    }
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kPlace, "Place on the timeline at the playhead", "", [c, track, id] {
        TesseraModule* mod = c->module();
        Tick bar = ticksPerBar(mod->song().timeSig);
        Tick at = Tick(mod->playheadTicks() / double(bar)) * bar;
        mod->perform(arrange::placeClip(
            mod->song(), track, id, at, [mod] { return mod->newId<ArrangementId>(); }, c->state().stackClips));
    }));
    if (!clip->isAudio())
        menu->addChild(menus::item(icons::kBounce, "Bounce notes to a new track…", "",
                                   [c, track, id, slot] { bounceActions::openClipDialog(*c, track, id, slot); }));
    // A clip file holds notes; an audio clip's sound lives in the patch.
    if (!clip->isAudio())
        menu->addChild(menus::submenu(icons::kFile, "Files", "", [c, track, slot, id](rack::ui::Menu* sub) {
            sub->addChild(menus::item(icons::kExport, "Export as MIDI\u2026", "",
                                      [c, track, id] { exportMidi::openClips(*c, {{track, id}}); }));
            sub->addChild(
                menus::item(icons::kSave, "Save as Tessera clip file\u2026", "", [c, id] { exportClip(*c, id); }));
            sub->addChild(menus::item(icons::kImport, "Replace with Tessera clip file\u2026", "",
                                      [c, track, slot] { importClip(*c, track, slot); }));
        }));
    audioActions::appendAudioClipMenu(menu, ctx, id);
}

void appendEmptySlotMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot) {
    EditorContext* c = &ctx;
    menu->addChild(menus::label("Empty slot"));
    const Track* t = c->module()->song().findTrack(track);
    bool audioTrack = t && t->type == TrackType::Audio;
    if (!audioTrack)
        menu->addChild(
            menus::item(icons::kAdd, "Create clip", "double-click", [c, track, slot] { create(*c, track, slot); }));
    // Tessera clip files and MIDI files hold notes, so an audio track offers only audio files.
    if (!audioTrack)
        menu->addChild(menus::item(icons::kImport, "Load a Tessera clip file…", "",
                                   [c, track, slot] { importClip(*c, track, slot); }));
    if (!audioTrack)
        menu->addChild(menus::item(icons::kImport, "Import MIDI file…", "",
                                   [c, track, slot] { importMidi::toSlot(*c, track, slot); }));
    if (audioTrack)
        menu->addChild(menus::item(icons::kImport, "Import audio file…", "",
                                   [c, track, slot] { audioActions::importToSlot(*c, track, slot); }));
    menu->addChild(menus::item(icons::kStop, "Stop the track now", "", [c, track] { c->module()->stopTrack(track); }));
    bool stop = !t || slot < 0 || slot >= int(t->slots.size()) || t->slots[size_t(slot)].stop;
    menu->addChild(menus::separator());
    menu->addChild(menus::check(
        icons::kStop, "Has a stop button", "its scene stops the track", [stop] { return stop; },
        [c, track, slot, stop] { c->module()->perform(std::make_unique<SetSlotStop>(track, slot, !stop)); }));
}

void appendSceneMenu(rack::ui::Menu* menu, EditorContext& ctx, int scene, std::function<void()> startRename) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    if (scene < 0 || scene >= int(song.scenes.size()))
        return;
    EditorContext* c = &ctx;
    menu->addChild(menus::label(sceneLabel(song, scene)));
    menu->addChild(menus::item(icons::kLaunch, "Launch", "", [c, scene] { c->module()->launchScene(scene); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kRename, "Rename", "double-click", std::move(startRename)));

    menu->addChild(menus::submenu(icons::kColour, "Colour", "", [c, scene](rack::ui::Menu* sub) {
        const Song& s = c->module()->song();
        if (scene >= int(s.scenes.size()))
            return;
        Scene current = s.scenes[size_t(scene)];
        auto setColor = [c, scene, current](uint32_t color) {
            Scene after = current;
            after.color = color;
            performScene(*c, scene, after, "Change scene colour");
        };
        sub->addChild(menus::check("None", "", [current] { return current.color == 0; }, [setColor] { setColor(0); }));
        sub->addChild(menus::separator());
        sub->addChild(menus::swatches([current](uint32_t color) { return current.color == color; }, setColor));
    }));

    menu->addChild(menus::separator());
    const Scene& s = song.scenes[size_t(scene)];
    char tempoText[16] = "";
    if (s.tempo)
        snprintf(tempoText, sizeof(tempoText), "%.2f", *s.tempo);
    menu->addChild(
        menus::submenu(icons::kTempo, "Tempo", s.tempo ? tempoText : "None", [c, scene](rack::ui::Menu* sub) {
            const Song& song = c->module()->song();
            if (scene >= int(song.scenes.size()))
                return;
            Scene current = song.scenes[size_t(scene)];
            sub->addChild(menus::hint("Tempo when the scene launches (BPM)"));
            char text[16] = "";
            if (current.tempo)
                snprintf(text, sizeof(text), "%.2f", *current.tempo);
            sub->addChild(new MenuTextField(text, [c, scene, current](const std::string& value) {
                Scene after = current;
                char* end = nullptr;
                double bpm = std::strtod(value.c_str(), &end);
                if (value.empty() || end == value.c_str())
                    after.tempo.reset();
                else
                    after.tempo = std::clamp(bpm, Engine::kMinBpm, Engine::kMaxBpm);
                performScene(*c, scene, after, after.tempo ? "Set scene tempo" : "Clear scene tempo");
            }));
            sub->addChild(menus::item("No tempo change", "", [c, scene, current] {
                Scene after = current;
                after.tempo.reset();
                performScene(*c, scene, after, "Clear scene tempo");
            }));
        }));

    menu->addChild(menus::separator());
    bool full = int(song.scenes.size()) >= kMaxScenes;
    menu->addChild(menus::item(icons::kAdd, "Insert scene above", "", [c, scene] { insertScene(*c, scene); }, full));
    menu->addChild(
        menus::item(icons::kAdd, "Insert scene below", "", [c, scene] { insertScene(*c, scene + 1); }, full));
    menu->addChild(menus::item(
        icons::kDelete, "Delete scene", "",
        [c, scene] {
            TesseraModule* mod = c->module();
            mod->perform(removeScene(mod->song(), scene));
        },
        song.scenes.size() <= 1));
}

void appendNextActionsSwitch(rack::ui::Menu* menu, EditorContext& ctx) {
    EditorContext* c = &ctx;
    menu->addChild(menus::check(
        icons::kNext, "Next actions", "clips move on by themselves",
        [c] { return c->module() && c->module()->nextActionsOn(); },
        [c] {
            if (TesseraModule* m = c->module())
                m->setNextActionsOn(!m->nextActionsOn());
        }));
}

void appendQuantizeMenu(rack::ui::Menu* menu, EditorContext& ctx) {
    EditorContext* c = &ctx;
    menu->addChild(menus::label("Launch quantize"));
    for (LaunchQuantize q : kQuantizeChoices) {
        menu->addChild(menus::check(
            quantizeLabel(q), "", [c, q] { return c->module() && c->module()->song().launchQuantize == q; },
            [c, q] {
                TesseraModule* m = c->module();
                m->perform(
                    setSongField(m->song(), &Song::launchQuantize, q, "Set launch quantize to " + quantizeLabel(q)));
            }));
    }
}

} // namespace tessera::clipActions
