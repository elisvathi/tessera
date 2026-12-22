#include "TrackActions.hpp"

#include "../../model/DeviceCommands.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/DeviceTypes.hpp"
#include "../../model/LaneModulators.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/TempoMap.hpp"
#include "DeviceActions.hpp"
#include "SendActions.hpp"

#include "../Theme.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/VoltageRangeMenu.hpp"
#include "AudioActions.hpp"
#include "BounceActions.hpp"
#include "ImportMidi.hpp"
#include "Sources.hpp"

#include "../../model/TrackColors.hpp"
#include "../../module/AutoOutModule.hpp"
#include "../../module/TesseraModule.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../interaction/TrackRows.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"

#include <algorithm>

namespace tessera::trackActions {

std::string voicesLabel(const Song& song, const Track& track) {
    std::string total = std::to_string(song.voicesOf(track));
    std::string how =
        track.allocation == VoiceAllocation::Rotate ? "" : std::string(" · ") + allocationName(track.allocation);
    if (track.polyphony == kAutoVoices)
        return "Auto (" + total + ")" + how;
    // With playheads a fixed count is for each channel, so the track sends more in all.
    std::string set = std::to_string(std::clamp(track.polyphony, 1, kMaxVoices));
    return (set == total ? set : set + " per channel (" + total + ")") + how;
}

const char* allocationName(VoiceAllocation a) {
    switch (a) {
    case VoiceAllocation::Reuse:
        return "Reuse";
    case VoiceAllocation::Reset:
        return "Reset";
    case VoiceAllocation::Channel:
        return "Channel";
    case VoiceAllocation::Rotate:
    default:
        return "Rotate";
    }
}

namespace {

bool contains(const std::vector<TrackId>& ids, TrackId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

std::string countTracks(size_t n) { return std::to_string(n) + (n == 1 ? " track" : " tracks"); }

/// Changes one group (name, colour) as an undoable layout change.
void changeGroup(EditorContext& ctx, GroupId id, const std::string& name, const std::function<void(TrackGroup&)>& f) {
    TesseraModule* m = ctx.module();
    TrackLayout before = TrackLayout::of(m->song());
    TrackLayout after = before;
    for (TrackGroup& g : after.groups)
        if (g.id == id)
            f(g);
    if (!(after == before))
        m->perform(std::make_unique<ChangeTrackLayout>(name, before, after));
}

template <typename T>
void setField(EditorContext& ctx, const std::vector<TrackId>& ids, T Track::* field, T value, const std::string& name) {
    TesseraModule* m = ctx.module();
    auto compound = std::make_unique<CompoundCommand>(name);
    for (TrackId id : ids)
        compound->add(setTrackField(m->song(), id, field, value, name));
    if (!compound->empty())
        m->perform(std::move(compound));
}

bool trackFlag(EditorContext& ctx, TrackId id, bool Track::* flag) {
    const Track* t = ctx.module() ? ctx.module()->song().findTrack(id) : nullptr;
    return t && t->*flag;
}

} // namespace

std::vector<TrackId> targets(EditorContext& ctx, TrackId clicked) {
    const std::vector<TrackId>& sel = ctx.state().selectedTracks;
    return contains(sel, clicked) ? sel : std::vector<TrackId>{clicked};
}

std::vector<TrackId> selection(EditorContext& ctx) {
    const EditorState& s = ctx.state();
    if (!s.selectedTracks.empty())
        return s.selectedTracks;
    return s.selectedTrack.valid() ? std::vector<TrackId>{s.selectedTrack} : std::vector<TrackId>{};
}

void click(EditorContext& ctx, TrackId id, bool range, bool toggle) {
    EditorState& s = ctx.state();
    s.inspector.show(InspectorTab::Track);
    const Song& song = ctx.module()->song();
    if (range && s.selectedTrack.valid())
        s.selectedTracks = trackRange(song, s.selectedTrack, id);
    else if (toggle)
        s.selectedTracks =
            toggled(s.selectedTracks.empty() ? std::vector<TrackId>{s.selectedTrack} : s.selectedTracks, id);
    else
        s.selectedTracks = {id};
    // The anchor stays put for Shift ranges; otherwise the clicked track is the one the piano roll shows. A track
    // Ctrl/Cmd+clicked out of the selection hands that over to one still selected, so M or S act on the selection.
    if (range)
        return;
    if (!toggle || contains(s.selectedTracks, id))
        s.selectedTrack = id;
    else if (!s.selectedTracks.empty() && !contains(s.selectedTracks, s.selectedTrack))
        s.selectedTrack = s.selectedTracks.back();
}

bool canAdd(const Song& song, size_t count) { return song.tracks.size() + count <= size_t(kMaxTracks); }

void add(EditorContext& ctx, TrackType type) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    int at = song.trackIndex(ctx.state().selectedTrack);
    at = at < 0 ? int(song.tracks.size()) : at + 1;
    uint64_t first = 0;
    NextId ids = m->ids();
    CommandPtr command = addTrack(song, type, at, [&] {
        uint64_t v = ids();
        if (!first)
            first = v;
        return v;
    });
    if (!command) {
        ctx.toast(kTracksFull);
        return;
    }
    m->perform(std::move(command));
    ctx.state().selectedTrack = TrackId(first);
    ctx.state().selectedTracks = {TrackId(first)};
}

void duplicateSelected(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    std::vector<TrackId> ids = selection(ctx);
    if (!canAdd(m->song(), ids.size())) {
        ctx.toast(kTracksFull);
        return;
    }
    m->perform(duplicateTracks(m->song(), ids, m->ids()));
}

void deleteSelected(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    std::vector<TrackId> doomed = selection(ctx);
    int index = m->song().trackIndex(ctx.state().selectedTrack);
    CommandPtr command = removeTracks(m->song(), doomed);
    if (!command)
        return;
    m->perform(std::move(command));
    // Select the track that took the deleted one's place.
    const Song& song = m->song();
    int next = std::clamp(index, 0, int(song.tracks.size()) - 1);
    ctx.state().selectedTrack = song.tracks[size_t(next)].id;
    ctx.state().selectedTracks = {ctx.state().selectedTrack};
}

void groupSelected(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    std::vector<TrackId> ids = selection(ctx);
    if (ids.empty())
        return;
    const Song& song = m->song();
    const Track* first = song.findTrack(ids.front());
    std::string name = "Group " + std::to_string(song.groups.size() + 1);
    m->perform(groupTracks(song, ids, m->newId<GroupId>(), name, first ? first->color : kTrackColors[0]));
}

void toggleMute(EditorContext& ctx, TrackId clicked) {
    TesseraModule* m = ctx.module();
    std::vector<TrackId> ids = targets(ctx, clicked);
    // Mute all when any is playing, otherwise unmute all.
    bool mute = false;
    for (TrackId id : ids)
        if (const Track* t = m->song().findTrack(id); t && !t->mute)
            mute = true;
    const Track* t = m->song().findTrack(clicked);
    std::string name = (mute ? "Mute " : "Unmute ") + (ids.size() == 1 && t ? t->name : countTracks(ids.size()));
    setField(ctx, ids, &Track::mute, mute, name);
}

namespace {

/// Turns a flag on for `ids` (off for every other track unless `additive`), or off when all of them have it.
/// With `clearOthersWhenOff`, a non-additive toggle clears the other tracks when turning off too.
CommandPtr exclusiveToggle(const Song& song, const std::vector<TrackId>& ids, bool additive, bool Track::* flag,
                           const std::string& on, const std::string& off, bool clearOthersWhenOff = false) {
    if (ids.empty())
        return nullptr;
    bool turningOn = false;
    for (TrackId id : ids)
        if (const Track* t = song.findTrack(id); t && !(t->*flag))
            turningOn = true;
    const Track* first = song.findTrack(ids.front());
    std::string what = ids.size() == 1 && first ? first->name : countTracks(ids.size());
    auto compound = std::make_unique<CompoundCommand>((turningOn ? on : off) + " " + what);
    for (TrackId id : ids)
        compound->add(setTrackField(song, id, flag, turningOn, on));
    if (!additive && (turningOn || clearOthersWhenOff))
        for (const Track& t : song.tracks)
            if (!contains(ids, t.id))
                compound->add(setTrackField(song, t.id, flag, false, off));
    return compound->empty() ? nullptr : std::move(compound);
}

} // namespace

CommandPtr soloCommand(const Song& song, const std::vector<TrackId>& ids, bool additive) {
    return exclusiveToggle(song, ids, additive, &Track::solo, "Solo", "Unsolo", true);
}

void toggleArm(EditorContext& ctx, TrackId clicked, bool additive) {
    TesseraModule* m = ctx.module();
    m->perform(exclusiveToggle(m->song(), targets(ctx, clicked), additive, &Track::armed, "Arm", "Disarm"));
}

AutomationId addAutomationLane(EditorContext& ctx, TrackId track) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t)
        return AutomationId();
    int output = freeLaneOutput(m->song(), track);
    if (output < 0)
        return AutomationId(); // all 8 AUTO channels have a lane
    AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), output, 0);
    m->perform(addLane(m->song(), LaneOwner::ofTrack(track), lane));
    ctx.state().showLaneRows(track.value, false);
    return lane.id;
}

const std::vector<MidiControl>& commonMidiControls() {
    using K = MidiControl::Kind;
    static const std::vector<MidiControl> controls = {{K::PitchBend, 0}, {K::Pressure, 0}, {K::Cc, 1},
                                                      {K::Cc, 2},        {K::Cc, 4},       {K::Cc, 7},
                                                      {K::Cc, 11},       {K::Cc, 64},      {K::Cc, 74}};
    return controls;
}

std::string midiControlMenuName(MidiControl control) {
    std::string name = midiControlName(control);
    if (control.kind == MidiControl::Kind::PitchBend)
        return name + " (on V/OCT)";
    if (control.kind == MidiControl::Kind::Pressure)
        return "Pressure, channel aftertouch (on PRESS)";
    return name;
}

void addMidiLane(EditorContext& ctx, TrackId track, LaneOwner owner, MidiControl control) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    const std::vector<AutomationEnvelope>* lanes = m ? lanesOf(m->song(), owner) : nullptr;
    if (!t || !lanes || !control.valid())
        return;
    auto show = [&](AutomationId id) {
        if (owner.clip.valid())
            ctx.state().lowerLane = id.value;
        else
            ctx.state().showLaneRows(track.value, false);
    };
    for (const AutomationEnvelope& l : *lanes)
        if (l.midi == control) {
            show(l.id);
            return;
        }
    int output = 0;
    if (control.kind == MidiControl::Kind::Cc) {
        output = midiLaneOutput(m->song(), *t, control, *lanes);
        if (output < 0) {
            ctx.toast("All 8 AUTO channels are in use on this track");
            return;
        }
    }
    AutomationEnvelope lane = makeMidiLane(m->newId<AutomationId>(), control, output, 0);
    m->perform(addLane(m->song(), owner, lane));
    show(lane.id);
}

void appendMidiLaneItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, LaneOwner owner) {
    EditorContext* c = &ctx;
    menu->addChild(menus::hint("Records it when the track records"));
    for (MidiControl control : commonMidiControls())
        menu->addChild(menus::item(midiControlMenuName(control), "",
                                   [c, track, owner, control] { addMidiLane(*c, track, owner, control); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::hint("Other CC: type its number, then Enter"));
    menu->addChild(new MenuTextField("", [c, track, owner](const std::string& text) {
        char* end = nullptr;
        long n = std::strtol(text.c_str(), &end, 10);
        if (end != text.c_str() && n >= 0 && n <= 127)
            addMidiLane(*c, track, owner, {MidiControl::Kind::Cc, uint8_t(n)});
        else
            c->toast("A CC number is 0 to 127");
    }));
}

void appendAddLaneItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, LaneOwner owner) {
    EditorContext* c = &ctx;
    menu->addChild(menus::item(icons::kDraw, "Empty lane (draw it)", "", [c, track, owner] {
        if (owner.track.valid()) {
            addAutomationLane(*c, track);
            return;
        }
        TesseraModule* m = c->module();
        const Clip* clip = m ? m->song().findClip(owner.clip) : nullptr;
        int output = clip ? freeOutput(clip->automation) : -1;
        if (output < 0)
            return;
        AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), output, 0);
        m->perform(addLane(m->song(), owner, lane));
        c->state().lowerLane = lane.id.value;
    }));
    if (TesseraModule* m = ctx.module(); m && owner.track.valid() && track != m->song().master.id)
        menu->addChild(menus::submenu(icons::kWobble, "Modulator", "", [c, track](rack::ui::Menu* sub) {
            for (ModulatorType type : {ModulatorType::Lfo, ModulatorType::Steps, ModulatorType::Random,
                                       ModulatorType::Curve, ModulatorType::Ramp})
                sub->addChild(menus::item(devices::modulatorInfo(type).name, "",
                                          [c, track, type] { addModulatorLane(*c, track, type); }));
        }));
    if (owner.track.valid())
        menu->addChild(menus::item(icons::kTurnKnob, "Automate a knob: touch it in the rack", "",
                                   [c, track] { automateKnob(*c, track); }));
    // A track that makes sound can move its own fader and pan (§7.3).
    if (TesseraModule* m = ctx.module(); m && owner.track.valid() && m->soundIndex(track) >= 0) {
        menu->addChild(
            menus::item(icons::kVolume, "Volume (the fader)", "", [c, track] { automateMix(*c, track, false); }));
        menu->addChild(menus::item(icons::kPan, "Pan", "", [c, track] { automateMix(*c, track, true); }));
    }
    menu->addChild(menus::submenu(icons::kMidi, "MIDI control", "", [c, track, owner](rack::ui::Menu* sub) {
        appendMidiLaneItems(sub, *c, track, owner);
    }));
}

void automateMix(EditorContext& ctx, TrackId track, bool pan, SendFrom part) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    const Song& song = m->song();
    const Track* t = song.findTrack(track);
    bool master = track == song.master.id;
    if (!t && !(master && !pan))
        return;
    if (master && !part.whole())
        return;
    LaneDrive drive = pan ? LaneDrive::Pan : LaneDrive::Volume;
    ctx.state().showLaneRows(track.value, master, part.key());
    for (const AutomationEnvelope& l : *lanesOf(song, LaneOwner::ofTrack(track)))
        if (l.drive == drive && l.part == part.key())
            return;
    AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), 0, t ? t->color : theme::kMasterColor);
    std::string what = pan ? "Pan" : "Volume";
    lane.name = part.whole() ? what : sendActions::partName(*m, *t, part) + " " + (pan ? "pan" : "volume");
    lane.drive = drive;
    lane.part = part.key();
    lane.rangeMin = 0;
    lane.rangeMax = 1;
    // It starts where the control is now, so adding it changes nothing until points are drawn.
    Channel now = t ? t->channel : Channel{song.master.volumeDb, 0};
    if (t && part.kind == SendFrom::Kind::Lane && part.lane >= 0 && part.lane < kDrumInputs)
        now = t->drumInputs[size_t(part.lane)];
    else if (t && part.kind == SendFrom::Kind::Clips)
        now = {t->clips.db, t->clips.pan};
    else if (t && part.kind == SendFrom::Kind::Input) {
        SourceLevel level = sources::inputLevel(ctx, track, part.module);
        now = {level.db, level.pan};
    }
    lane.points = {{0, pan ? (now.pan + 1) / 2 : faderPosOfDb(now.volumeDb)}};
    m->perform(addLane(song, LaneOwner::ofTrack(track), lane));
}

void automateTempo(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    const Song& song = m->song();
    ctx.state().showLaneRows(song.master.id.value, true);
    ctx.state().focus = Pane::Top;
    if (tempoLane(song))
        return;
    AutomationEnvelope lane = makeTempoLane(m->newId<AutomationId>());
    lane.color = 0;
    lane.points = {{0, 0.5f}};
    m->perform(addLane(song, LaneOwner::ofTrack(song.master.id), lane));
    ctx.toast("Tempo lane: draw tempo changes; the TEMPO knob moves the whole lane");
}

void addModulatorLane(EditorContext& ctx, TrackId track, ModulatorType type) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t)
        return;
    int output = freeLaneOutput(m->song(), track);
    if (output < 0) {
        ctx.toast("All 8 AUTO channels have a lane");
        return;
    }
    AutomationEnvelope lane = makeLane(m->newId<AutomationId>(), output, 0);
    // A Curve goes both ways around the line, so the lane rests in the middle.
    if (type == ModulatorType::Curve)
        lane.points = {{0, 0.5f, CurveType::Linear, 0}};
    // The modulator first, so the lane can take its name ("LFO 2").
    Song work = m->song();
    auto all = std::make_unique<CompoundCommand>(std::string("Add ") + devices::modulatorInfo(type).name + " lane");
    ModulatorId added;
    CommandPtr mod = addLaneModulator(work, track, output, type, m->ids(), &added);
    if (!mod) {
        ctx.toast("This track has " + std::to_string(kMaxTrackModulators) + " modulators, the most it can hold");
        return;
    }
    mod->apply(work);
    all->add(std::move(mod));
    if (const Modulator* made = findModulator(work, added))
        lane.name = made->name;
    CommandPtr add = addLane(work, LaneOwner::ofTrack(track), lane);
    if (!add)
        return;
    all->add(std::move(add));
    m->perform(std::move(all));
    ctx.state().showLaneRows(track.value, false);
    deviceActions::showModulator(ctx, added);
}

void addNoteCurve(EditorContext& ctx, TrackId track) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    if (!t)
        return;
    int slot = -1;
    CommandPtr add = tessera::addNoteCurve(m->song(), track, &slot);
    if (!add) {
        ctx.toast(int(t->noteCurves.size()) >= kMaxNoteCurves
                      ? "A track holds " + std::to_string(kMaxNoteCurves) + " note curves at most"
                      : "All 8 AUTO channels are taken");
        return;
    }
    m->perform(std::move(add));
    ctx.state().lowerLane = 0;
    ctx.state().noteLane = curveLane(slot);
}

void startRenameNoteCurve(EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Note curve name"));
    auto* field = new MenuTextField(curve->name, [c, track, slot](const std::string& name) {
        // The curve may be gone by the time the field closes (an undo meanwhile).
        if (TesseraModule* m2 = c->module())
            if (CommandPtr rename = renameNoteCurve(m2->song(), track, slot, name))
                m2->perform(std::move(rename));
    });
    menu->addChild(field);
    APP->event->setSelectedWidget(field);
}

void appendNoteCurveItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int slot) {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    const NoteCurveDef* curve = t ? findNoteCurve(*t, slot) : nullptr;
    if (!curve)
        return;
    EditorContext* c = &ctx;
    menu->addChild(
        menus::item(icons::kRename, "Rename…", "", [c, track, slot] { startRenameNoteCurve(*c, track, slot); }));
    menu->addChild(
        menus::submenu(icons::kOutput, "Output", "AUTO " + std::to_string(curve->outputIndex + 1) + ", per voice",
                       [c, track, slot](rack::ui::Menu* sub) {
                           TesseraModule* m2 = c->module();
                           const Track* t2 = m2 ? m2->song().findTrack(track) : nullptr;
                           const NoteCurveDef* now = t2 ? findNoteCurve(*t2, slot) : nullptr;
                           if (!now)
                               return;
                           for (int o = 0; o < kMaxAutomationLanes; o++) {
                               bool mine = now->outputIndex == o;
                               auto* item = menus::check(
                                   "AUTO channel " + std::to_string(o + 1), "", [mine] { return mine; },
                                   [c, track, slot, o] {
                                       if (TesseraModule* m3 = c->module())
                                           if (CommandPtr move = setNoteCurveOutput(m3->song(), track, slot, o))
                                               m3->perform(std::move(move));
                                   });
                               item->disabled = !mine && autoChannelTaken(*t2, o);
                               sub->addChild(item);
                           }
                       }));
    menu->addChild(menus::submenu(
        icons::kRange, "Voltage range", voltageRangeText(curve->rangeMin, curve->rangeMax),
        [c, track, slot, lo = curve->rangeMin, hi = curve->rangeMax](rack::ui::Menu* sub) {
            appendVoltageRangeItems(
                sub, lo, hi,
                [c, track, slot](std::optional<float> bottom, std::optional<float> top, const std::string&) {
                    TesseraModule* m3 = c->module();
                    const Track* t3 = m3 ? m3->song().findTrack(track) : nullptr;
                    const NoteCurveDef* now = t3 ? findNoteCurve(*t3, slot) : nullptr;
                    if (!now)
                        return;
                    if (CommandPtr set = setNoteCurveRange(m3->song(), track, slot, bottom.value_or(now->rangeMin),
                                                           top.value_or(now->rangeMax)))
                        m3->perform(std::move(set));
                });
        }));
    // A note curve only leaves through Auto Out (Track Out's AUTO carries one voice); say so before it seems broken.
    bool heard = false;
    for (OutputModuleBase* o : audioActions::outputsFor(m, track))
        heard |= dynamic_cast<AutoOutModule*>(o) != nullptr;
    if (!heard)
        menu->addChild(menus::hint("No Auto Out follows this track"));
    menu->addChild(menus::item(icons::kDelete, "Delete note curve", "", [c, track, slot] {
        if (TesseraModule* m2 = c->module())
            if (CommandPtr remove = deleteNoteCurve(m2->song(), track, slot))
                m2->perform(std::move(remove));
    }));
}

void automateKnob(EditorContext& ctx, TrackId track) {
    AutomationId lane = addAutomationLane(ctx, track);
    TesseraModule* m = ctx.module();
    if (!m || !lane.valid()) {
        ctx.toast("All 8 AUTO channels have a lane");
        return;
    }
    m->startLearn(track, lane);
    ctx.toast("Touch a knob in the rack: the new lane turns it and records it");
}

namespace {

/// Sets what a track listens to (and, for the external inputs, which of them) as one undo step.
void setListen(EditorContext& ctx, TrackId id, ListenSource listen, TrackId from, std::optional<RecordInput> input) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    auto compound = std::make_unique<CompoundCommand>("Set track input");
    compound->add(setTrackField(m->song(), id, &Track::listen, listen, "Set track input"));
    compound->add(setTrackField(m->song(), id, &Track::listenTrack, from, "Set track input"));
    if (input)
        compound->add(setTrackField(m->song(), id, &Track::recordInput, *input, "Set track input"));
    if (!compound->empty())
        m->perform(std::move(compound));
}

/// True when `from` already listens to `to`, directly or through other tracks: listening back would loop.
bool listensTo(const Song& song, TrackId from, TrackId to) {
    TrackId at = from;
    for (int step = 0; step < kMaxTracks; step++) {
        const Track* t = song.findTrack(at);
        if (!t || (t->listen != ListenSource::TrackAfter && t->listen != ListenSource::TrackBefore))
            return false;
        if (t->listenTrack == to)
            return true;
        at = t->listenTrack;
    }
    return true;
}

} // namespace

std::string inputLabel(const Song& song, const Track& track) {
    static const char* const external[] = {"External (any)", "External (REC CV)", "External (MIDI)"};
    switch (track.listen) {
    case ListenSource::External:
        return external[int(track.recordInput)];
    case ListenSource::TrackAfter:
    case ListenSource::TrackBefore: {
        const Track* from = song.findTrack(track.listenTrack);
        if (!from)
            return "Missing track";
        return from->name + (track.listen == ListenSource::TrackAfter ? " (after devices)" : " (before devices)");
    }
    case ListenSource::None:
    default:
        return "None";
    }
}

void appendInputItems(rack::ui::Menu* menu, EditorContext& ctx, TrackId id) {
    TesseraModule* m = ctx.module();
    const Track* track = m ? m->song().findTrack(id) : nullptr;
    if (!track)
        return;
    EditorContext* c = &ctx;
    auto is = [c, id](ListenSource listen, TrackId from, std::optional<RecordInput> input) {
        const Track* t = c->module() ? c->module()->song().findTrack(id) : nullptr;
        return t && t->listen == listen && (!from.valid() || t->listenTrack == from) &&
               (!input || t->recordInput == *input);
    };
    menu->addChild(menus::hint("Plays besides its clips, through its devices (no arming)"));
    menu->addChild(menus::check(
        "Nothing", "", [is] { return is(ListenSource::None, TrackId(), std::nullopt); },
        [c, id] { setListen(*c, id, ListenSource::None, TrackId(), std::nullopt); }));
    static const std::pair<RecordInput, const char*> externals[] = {
        {RecordInput::Any, "External: any input (CV and MIDI)"},
        {RecordInput::Cv, "External: the REC CV inputs"},
        {RecordInput::Midi, "External: MIDI"}};
    for (const auto& [input, name] : externals) {
        RecordInput in = input;
        menu->addChild(menus::check(
            name, in == RecordInput::Midi ? "channel: Recording menu" : "",
            [is, in] { return is(ListenSource::External, TrackId(), in); },
            [c, id, in] { setListen(*c, id, ListenSource::External, TrackId(), in); }));
    }
    menu->addChild(menus::separator());
    menu->addChild(menus::label("Another track's notes"));
    for (const Track& other : m->song().tracks) {
        if (other.id == id || other.type == TrackType::Audio)
            continue; // audio tracks have no notes to take
        TrackId from = other.id;
        bool loops = listensTo(m->song(), from, id);
        std::string current = track->listenTrack == from && track->listen == ListenSource::TrackAfter ? "after devices"
                              : track->listenTrack == from && track->listen == ListenSource::TrackBefore
                                  ? "before devices"
                                  : "";
        auto* item =
            menus::submenu(other.name, loops ? "listens to this one" : current, [c, id, from, is](rack::ui::Menu* sub) {
                sub->addChild(menus::check(
                    "After its devices: what it plays", "",
                    [is, from] { return is(ListenSource::TrackAfter, from, std::nullopt); },
                    [c, id, from] { setListen(*c, id, ListenSource::TrackAfter, from, std::nullopt); }));
                sub->addChild(menus::check(
                    "Before its devices: its clips as written", "",
                    [is, from] { return is(ListenSource::TrackBefore, from, std::nullopt); },
                    [c, id, from] { setListen(*c, id, ListenSource::TrackBefore, from, std::nullopt); }));
            });
        item->disabled = loops;
        menu->addChild(item);
    }
}

void appendVoicesItems(rack::ui::Menu* menu, EditorContext& ctx, const std::vector<TrackId>& ids) {
    EditorContext* c = &ctx;
    auto has = [c, ids](int voices) {
        const Track* t = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
        return t && t->polyphony == voices;
    };
    menu->addChild(menus::check(
        "Auto", "", [has] { return has(kAutoVoices); },
        [c, ids] { setField(*c, ids, &Track::polyphony, kAutoVoices, "Set voices to auto"); }));
    menu->addChild(menus::separator());
    for (int v = 1; v <= kMaxVoices; v++) {
        rack::ui::MenuItem* item = menus::check(
            std::to_string(v), v == 1 ? "mono: legato keys record as ties" : "", [has, v] { return has(v); },
            [c, ids, v] { setField(*c, ids, &Track::polyphony, v, "Set voices to " + std::to_string(v)); });
        menu->addChild(item);
    }
    menu->addChild(menus::separator());
    const Track* first = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
    menu->addChild(menus::submenu(
        icons::kVoices, "Allocation", first ? allocationName(first->allocation) : "", [c, ids](rack::ui::Menu* sub) {
            struct Choice {
                VoiceAllocation a;
                const char* hint;
            };
            static const Choice choices[] = {{VoiceAllocation::Rotate, "next free voice: release tails ring out"},
                                             {VoiceAllocation::Reuse, "each pitch keeps its voice"},
                                             {VoiceAllocation::Reset, "lowest free voice; chords low to high"},
                                             {VoiceAllocation::Channel, "note channel N plays on poly channel N"}};
            for (const Choice& ch : choices) {
                VoiceAllocation a = ch.a;
                sub->addChild(menus::check(
                    allocationName(a), ch.hint,
                    [c, ids, a] {
                        const Track* t = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
                        return t && t->allocation == a;
                    },
                    [c, ids, a] {
                        setField(*c, ids, &Track::allocation, a,
                                 std::string("Set voice allocation to ") + allocationName(a));
                    }));
            }
        }));
}

void appendRecordMenu(rack::ui::Menu* menu, EditorContext& ctx, const std::vector<TrackId>& ids) {
    EditorContext* c = &ctx;
    const Track* track = c->module()->song().findTrack(ids.front());
    if (!track)
        return;
    menu->addChild(menus::separator());
    menu->addChild(menus::check(
        "Armed for recording", "", [c, ids] { return trackFlag(*c, ids.front(), &Track::armed); },
        [c, ids] { toggleArm(*c, ids.front(), true); }));
    if (track->type == TrackType::Audio) {
        static const std::pair<RecordInput, const char*> sources[] = {{RecordInput::Any, "Its Track Out IN"},
                                                                      {RecordInput::RollIn, "Roll IN L and R"}};
        std::string now = track->recordInput == RecordInput::RollIn ? "Roll IN" : "Track Out IN";
        if (track->recordInput == RecordInput::OtherTrack) {
            const Song& song = c->module()->song();
            const Track* from = song.findTrack(track->recordFrom);
            now = from ? from->name : track->recordFrom == song.master.id ? "Master mix" : "Missing track";
        }
        menu->addChild(menus::submenu(icons::kInput, "Record from", now, [c, ids](rack::ui::Menu* sub) {
            for (const auto& [input, name] : sources) {
                RecordInput value = input;
                sub->addChild(menus::check(
                    name, "",
                    [c, ids, value] {
                        const Track* t = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
                        return t && t->recordInput == value;
                    },
                    [c, ids, value] { setField(*c, ids, &Track::recordInput, value, "Set record input"); }));
            }
            sub->addChild(menus::separator());
            sub->addChild(menus::label("Another track, before its fader"));
            TrackId self = ids.front();
            auto addSource = [c, sub, self](TrackId from, const std::string& name) {
                sub->addChild(menus::check(
                    name, "",
                    [c, self, from] {
                        const Track* t = c->module() ? c->module()->song().findTrack(self) : nullptr;
                        return t && t->recordInput == RecordInput::OtherTrack && t->recordFrom == from;
                    },
                    [c, self, from] {
                        TesseraModule* m = c->module();
                        if (!m)
                            return;
                        auto compound = std::make_unique<CompoundCommand>("Set record input");
                        compound->add(setTrackField(m->song(), self, &Track::recordInput, RecordInput::OtherTrack,
                                                    "Set record input"));
                        compound->add(setTrackField(m->song(), self, &Track::recordFrom, from, "Set record input"));
                        if (!compound->empty())
                            m->perform(std::move(compound));
                    }));
            };
            TesseraModule* module = c->module();
            for (const Track& other : module->song().tracks)
                if (other.id != self && module->soundIndex(other.id) >= 0)
                    addSource(other.id, other.name);
            addSource(module->song().master.id, "Master mix");
        }));
    }
    if (track->type != TrackType::Audio) {
        static const char* const inputs[] = {"Any (CV and MIDI)", "REC CV inputs", "MIDI"};
        std::string channel =
            track->midiChannel == 0 ? "all channels" : "channel " + std::to_string(track->midiChannel);
        menu->addChild(menus::submenu(
            icons::kInput, "Record from", inputs[int(track->recordInput)], [c, ids](rack::ui::Menu* sub) {
                for (int i = 0; i < 3; i++) {
                    RecordInput input = RecordInput(i);
                    sub->addChild(menus::check(
                        inputs[i], "",
                        [c, ids, input] {
                            const Track* t = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
                            return t && t->recordInput == input;
                        },
                        [c, ids, input] { setField(*c, ids, &Track::recordInput, input, "Set record input"); }));
                }
            }));
        menu->addChild(menus::submenu(icons::kMidi, "MIDI channel", channel, [c, ids](rack::ui::Menu* sub) {
            for (int ch = 0; ch <= 16; ch++) {
                sub->addChild(menus::check(
                    ch == 0 ? "All channels" : "Channel " + std::to_string(ch), "",
                    [c, ids, ch] {
                        const Track* t = c->module() ? c->module()->song().findTrack(ids.front()) : nullptr;
                        return t && t->midiChannel == ch;
                    },
                    [c, ids, ch] { setField(*c, ids, &Track::midiChannel, int8_t(ch), "Set MIDI channel"); }));
            }
        }));
    }
    menu->addChild(menus::check(
        "Monitor while armed", "", [c, ids] { return trackFlag(*c, ids.front(), &Track::monitor); },
        [c, ids] {
            bool on = !trackFlag(*c, ids.front(), &Track::monitor);
            setField(*c, ids, &Track::monitor, on, on ? "Monitor on" : "Monitor off");
        }));
}

void toggleSolo(EditorContext& ctx, TrackId clicked, bool additive) {
    TesseraModule* m = ctx.module();
    m->perform(soloCommand(m->song(), targets(ctx, clicked), additive));
}

void soloOnly(EditorContext& ctx, TrackId track) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    const Track* t = song.findTrack(track);
    if (!t)
        return;
    auto compound = std::make_unique<CompoundCommand>("Solo only " + t->name);
    for (const Track& other : song.tracks)
        if (other.solo != (other.id == track))
            compound->add(setTrackField(song, other.id, &Track::solo, other.id == track, "Solo"));
    if (!compound->empty())
        m->perform(std::move(compound));
}

void rename(EditorContext& ctx, TrackId id, const std::string& name) {
    TesseraModule* m = ctx.module();
    if (name.empty())
        return;
    m->perform(setTrackField<std::string>(m->song(), id, &Track::name, name, "Rename track to " + name));
}

void renameGroup(EditorContext& ctx, GroupId id, const std::string& name) {
    if (!name.empty())
        changeGroup(ctx, id, "Rename group to " + name, [&](TrackGroup& g) { g.name = name; });
}

void move(EditorContext& ctx, const std::vector<TrackId>& ids, int before, std::optional<GroupId> group) {
    TesseraModule* m = ctx.module();
    m->perform(moveTracks(m->song(), ids, before, group));
}

void appendTrackMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId clicked, std::function<void()> startRename) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    const Track* track = song.findTrack(clicked);
    if (!track)
        return;
    std::vector<TrackId> ids = targets(ctx, clicked);
    EditorContext* c = &ctx;
    std::string what = ids.size() == 1 ? track->name : countTracks(ids.size());
    menu->addChild(menus::title(what, track->color));

    // This track first (name, colour, copy, delete), then how it plays and records, its lanes, where its sound goes,
    // grouping, and adding new tracks last.
    bool full = !canAdd(song, 1);
    if (ids.size() == 1)
        menu->addChild(menus::item(icons::kRename, "Rename", "double-click", startRename));
    menu->addChild(menus::submenu(icons::kColour, "Colour", "", [c, ids](rack::ui::Menu* sub) {
        const Track* t = c->module()->song().findTrack(ids.front());
        sub->addChild(
            menus::swatches([now = t ? t->color : 0](uint32_t color) { return now == color; },
                            [c, ids](uint32_t color) { setField(*c, ids, &Track::color, color, "Change colour"); }));
    }));
    menu->addChild(menus::item(
        icons::kDuplicate, "Duplicate", shortcutLabel(Action::Duplicate), [c] { duplicateSelected(*c); },
        !canAdd(song, ids.size())));
    menu->addChild(menus::item(
        icons::kDelete, "Delete", shortcutLabel(Action::Delete), [c] { deleteSelected(*c); },
        ids.size() >= song.tracks.size()));

    menu->addChild(menus::item(icons::kGroup, "Group", shortcutLabel(Action::GroupTracks), [c] { groupSelected(*c); }));
    if (const TrackGroup* g = groupOf(song, clicked)) {
        GroupId gid = g->id;
        menu->addChild(menus::item(icons::kUngroup, "Remove from group", "", [c, ids, gid] {
            const Song& s = c->module()->song();
            const TrackGroup* group = groupOf(s, ids.front());
            if (!group)
                return;
            // Out of the group, right after it.
            int after = 0;
            for (TrackId member : group->tracks)
                after = std::max(after, s.trackIndex(member) + 1);
            move(*c, ids, after, std::nullopt);
        }));
        menu->addChild(menus::item(icons::kUngroup, "Ungroup", "", [c, gid] {
            TesseraModule* mod = c->module();
            mod->perform(ungroup(mod->song(), gid));
        }));
    }
    menu->addChild(menus::separator());
    if (track->type == TrackType::Instrument) {
        menu->addChild(menus::submenu(icons::kVoices, "Voices", voicesLabel(song, *track),
                                      [c, ids](rack::ui::Menu* sub) { appendVoicesItems(sub, *c, ids); }));
    }
    if (track->type != TrackType::Audio)
        menu->addChild(
            menus::submenu(icons::kInput, "Input", inputLabel(song, *track),
                           [c, first = ids.front()](rack::ui::Menu* sub) { appendInputItems(sub, *c, first); }));
    menu->addChild(menus::submenu(icons::kRecording, "Recording", track->armed ? "Armed" : "",
                                  [c, ids](rack::ui::Menu* sub) { appendRecordMenu(sub, *c, ids); }));

    TrackId first = ids.front();
    menu->addChild(menus::separator());
    menu->addChild(menus::check(
        icons::kLanes, "Show lanes, parts and sends", "",
        [c, first] { return c->state().openMix.count({first.value, 0}) > 0; },
        [c, first] {
            std::set<std::pair<uint64_t, uint64_t>>& open = c->state().openMix;
            if (!open.erase({first.value, 0}))
                open.insert({first.value, 0});
        }));
    menu->addChild(menus::submenu(icons::kAutomation, "Add automation lane", "", [c, first](rack::ui::Menu* sub) {
        appendAddLaneItems(sub, *c, first, LaneOwner::ofTrack(first));
    }));

    menu->addChild(menus::separator());
    if (ids.size() == 1) {
        TrackId id = clicked;
        std::vector<OutputModuleBase*> outputs = audioActions::outputsFor(m, id);
        if (outputs.empty()) {
            audioActions::appendOutputItems(menu, *c, id);
        } else {
            std::string now =
                outputs.size() == 1 ? audioActions::outputName(outputs.front()) : std::to_string(outputs.size());
            menu->addChild(menus::submenu(icons::kOutput, "Output", now, [c, id](rack::ui::Menu* sub) {
                audioActions::appendOutputItems(sub, *c, id);
            }));
        }
        // Sends here too, not only in the mixer: what it sends, and Send to ▸ (DECISIONS §164).
        if (m->soundIndex(id) >= 0 || track->type == TrackType::Audio)
            menu->addChild(
                menus::submenu(icons::kSend, "Sends", track->sends.empty() ? "" : std::to_string(track->sends.size()),
                               [c, id](rack::ui::Menu* sub) { sendActions::appendTrackSends(sub, *c, id); }));
        if (m->soundIndex(id) >= 0)
            menu->addChild(menus::item(icons::kBounce, "Bounce audio to a new track…", shortcutLabel(Action::Bounce),
                                       [c, id] { bounceActions::openAudioDialog(*c, id); }));
        if (track->type != TrackType::Audio)
            menu->addChild(menus::item(icons::kBounce, "Bounce notes to a new track…", "",
                                       [c, id] { bounceActions::openNotes(*c, id); }));
    }
    if (track->type == TrackType::Audio)
        menu->addChild(menus::item(icons::kImport, "Import audio file…", "",
                                   [c, clicked] { audioActions::importToTrack(*c, clicked); }));
    else if (ids.size() == 1)
        menu->addChild(menus::item(icons::kImport, "Import MIDI file…", "first empty bars",
                                   [c, clicked] { importMidi::toTrack(*c, clicked); }));
    // Shown only when the track has copies to link: greyed out, it was noise in nearly every menu.
    if (arrange::linkIdenticalClips(song, clicked))
        menu->addChild(menus::item(icons::kLink, "Link identical clips", "", [c, clicked] {
            if (TesseraModule* mod = c->module())
                if (CommandPtr command = arrange::linkIdenticalClips(mod->song(), clicked))
                    mod->perform(std::move(command));
        }));

    menu->addChild(menus::separator());
    menu->addChild(menus::submenu(icons::kAdd, "Add track", full ? "full" : "", [c, full](rack::ui::Menu* sub) {
        sub->addChild(menus::item(
            icons::kNotes, "Instrument track", shortcutLabel(Action::AddInstrumentTrack),
            [c] { add(*c, TrackType::Instrument); }, full));
        sub->addChild(menus::item(
            icons::kDrum, "Drum track", shortcutLabel(Action::AddDrumTrack), [c] { add(*c, TrackType::Drum); }, full));
        sub->addChild(menus::item(icons::kAudio, "Audio track", "", [c] { add(*c, TrackType::Audio); }, full));
        if (full)
            sub->addChild(menus::label(kTracksFull));
    }));
}

void appendGroupMenu(rack::ui::Menu* menu, EditorContext& ctx, GroupId group, std::function<void()> startRename) {
    const Song& song = ctx.module()->song();
    const TrackGroup* g = nullptr;
    for (const TrackGroup& candidate : song.groups)
        if (candidate.id == group)
            g = &candidate;
    if (!g)
        return;
    EditorContext* c = &ctx;
    menu->addChild(menus::title(g->name, g->color));
    menu->addChild(menus::item(icons::kRename, "Rename", "double-click", startRename));
    bool folded = ctx.state().foldedGroups.count(group.value) > 0;
    menu->addChild(menus::item(icons::kLanes, folded ? "Unfold" : "Fold", "", [c, group] {
        std::set<uint64_t>& f = c->state().foldedGroups;
        if (!f.erase(group.value))
            f.insert(group.value);
    }));
    menu->addChild(menus::submenu(icons::kColour, "Colour", "", [c, group](rack::ui::Menu* sub) {
        const TrackGroup* g = c->module() ? c->module()->song().findGroup(group) : nullptr;
        uint32_t now = g ? g->color : 0;
        sub->addChild(menus::swatches([now](uint32_t color) { return now == color; },
                                      [c, group](uint32_t color) {
                                          changeGroup(*c, group, "Change group colour",
                                                      [&](TrackGroup& g) { g.color = color; });
                                      }));
    }));
    menu->addChild(menus::item(icons::kUngroup, "Ungroup", "", [c, group] {
        TesseraModule* mod = c->module();
        mod->perform(ungroup(mod->song(), group));
    }));
}

} // namespace tessera::trackActions
