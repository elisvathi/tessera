#include "Sources.hpp"

#include "../../model/Arrangement.hpp"
#include "../../model/ArrangementEdits.hpp"
#include "../../model/DeviceCommands.hpp"
#include "../../model/DeviceTypes.hpp"
#include "../../model/Playheads.hpp"

#include "../../module/TesseraModule.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"

#include <cmath>

namespace tessera {

namespace {

/// The instance of `clip` playing at `tick`. Overlapping clips all play, so asking for "the" clip would miss some.
const ArrangerClip* instanceOfClipAt(const Track& track, Tick tick, ClipId clip) {
    for (const ArrangerClip& a : track.arrangement)
        if (a.clip == clip && tick >= a.position && tick < instanceEnd(a))
            return &a;
    return nullptr;
}

constexpr int kSongMarginBars = 8;
constexpr int kMinSongBars = 32;
constexpr int kMinFitBars = 16;
constexpr int kClipMarginBars = 2;

/// Sets loop start and end as one undo step. Either part may be unchanged.
CommandPtr setLoopCommand(CommandPtr start, CommandPtr end, const std::string& name) {
    auto compound = std::make_unique<CompoundCommand>(name);
    if (start)
        compound->add(std::move(start));
    if (end)
        compound->add(std::move(end));
    return compound->empty() ? nullptr : std::move(compound);
}

} // namespace

// ---- Arranger -----------------------------------------------------------------------------------------------

TimeSig ArrangerSource::timeSig() { return ctx.module()->song().timeSig; }

Meter ArrangerSource::meter() { return ctx.module()->song().meter(); }

void ArrangerSource::setMeter(TimeSig first, std::vector<MeterChange> changes, const std::string& undoName) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    normalizeMeterChanges(changes, first);
    auto both = std::make_unique<CompoundCommand>(undoName);
    if (CommandPtr c = setSongField(song, &Song::timeSig, first, undoName))
        both->add(std::move(c));
    if (CommandPtr c = setSongField(song, &Song::meterChanges, std::move(changes), undoName))
        both->add(std::move(c));
    if (!both->empty())
        m->perform(std::move(both));
}

Tick ArrangerSource::songEnd() {
    const Song& song = ctx.module()->song();
    Tick end = song.loopEnd;
    for (const Marker& m : song.markers)
        end = std::max(end, m.position);
    for (const Track& t : song.tracks)
        for (const ArrangerClip& a : t.arrangement)
            end = std::max(end, a.position + a.length);
    return end;
}

Tick ArrangerSource::fitEnd() { return std::max(songEnd(), kMinFitBars * ticksPerBar(timeSig())); }

double ArrangerSource::contentEnd() {
    Tick bar = ticksPerBar(timeSig());
    return double(std::max(songEnd() + kSongMarginBars * bar, kMinSongBars * bar));
}

Tick ArrangerSource::loopStart() { return ctx.module()->song().loopStart; }
Tick ArrangerSource::loopEnd() { return ctx.module()->song().loopEnd; }
bool ArrangerSource::loopOn() { return ctx.module()->loopEnabled(); }

void ArrangerSource::setLoop(Tick start, Tick end) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    m->perform(setLoopCommand(setSongField(song, &Song::loopStart, start, "Set loop start"),
                              setSongField(song, &Song::loopEnd, end, "Set loop end"), "Set loop"));
}

void ArrangerSource::toggleLoop() {
    TesseraModule* m = ctx.module();
    bool on = !m->loopEnabled();
    m->setParamWithUndo(TesseraModule::LOOP_PARAM, on ? 1.f : 0.f, on ? "Loop on" : "Loop off");
}

double ArrangerSource::playhead() { return ctx.module()->playheadTicks(); }

double ArrangerSource::pendingSeek() { return ctx.module()->pendingSeekTicks(); }

void ArrangerSource::seek(double tick, bool play) {
    TesseraModule* m = ctx.module();
    m->requestSeek(tick);
    if (play)
        m->requestTransport(kRequestPlay);
}

std::vector<Marker> ArrangerSource::markers() { return ctx.module()->song().markers; }

void ArrangerSource::setMarkers(std::vector<Marker> markers, const std::string& undoName) {
    TesseraModule* m = ctx.module();
    m->perform(setSongField(m->song(), &Song::markers, std::move(markers), undoName));
}

MarkerId ArrangerSource::newMarkerId() { return ctx.module()->newId<MarkerId>(); }

void ArrangerSource::addMarker(Tick position) {
    std::vector<Marker> list = markers();
    Marker marker;
    marker.id = newMarkerId();
    marker.position = std::max<Tick>(0, position);
    marker.name = "Marker " + std::to_string(list.size() + 1);
    list.push_back(marker);
    std::stable_sort(list.begin(), list.end(),
                     [](const Marker& a, const Marker& b) { return a.position < b.position; });
    setMarkers(std::move(list), "Add marker");
}

// ---- Clip ---------------------------------------------------------------------------------------------------

const Clip* ClipSource::current() { return ctx.module()->song().findClip(clip); }

const std::vector<DrumLane>* ClipSource::lanes() {
    const Track* t = ctx.module()->song().findTrack(track);
    return t && t->type == TrackType::Drum ? &t->drumLanes : nullptr;
}

TimeSig ClipSource::timeSig() { return ctx.module()->song().timeSig; }

bool ClipSource::showsSong() {
    TesseraModule* m = ctx.module();
    const Track* t = m && !current() ? m->song().findTrack(track) : nullptr;
    return t && t->type != TrackType::Audio && m->playMode() == PlayMode::Arranger;
}

Meter ClipSource::meter() { return showsSong() ? ctx.module()->song().meter() : TimelineSource::meter(); }

double ClipSource::contentEnd() {
    const Clip* c = current();
    Tick bar = ticksPerBar(timeSig());
    if (!c)
        return double(showsSong() ? std::max<Tick>(4 * bar, ArrangerSource(ctx).songEnd()) : 4 * bar);
    Tick end = std::max(c->length, loopEnd());
    for (const Note& n : c->notes)
        end = std::max(end, n.end());
    // Opened from a timeline clip: far enough to see where it stops.
    double stops = instanceEnd();
    if (std::isfinite(stops))
        end = std::max(end, Tick(std::ceil(stops)));
    return double(end + kClipMarginBars * bar);
}

Tick ClipSource::loopStart() {
    const Clip* c = current();
    return c ? c->loopStart : 0;
}

Tick ClipSource::loopEnd() {
    const Clip* c = current();
    if (!c)
        return ticksPerBar(timeSig());
    return loopLocked() ? clipSpan(*c, lanes()).end : c->loopEnd;
}

bool ClipSource::loopOn() {
    const Clip* c = current();
    return c && c->loopMode == LoopMode::Loop;
}

bool ClipSource::loopLocked() {
    const Clip* c = current();
    return c && clipSpan(*c, lanes()).cycles();
}

void ClipSource::setLoop(Tick start, Tick end) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    if (!current() || loopLocked())
        return;
    m->perform(setLoopCommand(setClipField(song, clip, &Clip::loopStart, start, "Set clip loop start"),
                              setClipField(song, clip, &Clip::loopEnd, end, "Set clip loop end"), "Set clip loop"));
}

void ClipSource::toggleLoop() {
    TesseraModule* m = ctx.module();
    const Clip* c = current();
    if (!c)
        return;
    bool on = c->loopMode != LoopMode::Loop;
    m->perform(setClipField(m->song(), clip, &Clip::loopMode, on ? LoopMode::Loop : LoopMode::Off,
                            on ? "Clip loop on" : "Clip loop off"));
}

double ClipSource::playhead() {
    TesseraModule* m = ctx.module();
    if (showsSong())
        return m->playheadTicks();
    const Track* t = m->song().findTrack(track);
    if (!t || !current())
        return NAN;
    LauncherStatus status = m->launcherStatus(track);
    if (status.playing >= 0 && status.playing < int(t->slots.size()) && t->slots[size_t(status.playing)].clip == clip)
        return status.position;
    // Arranger mode: where the timeline plays this clip right now.
    if (status.onTimeline) {
        double song = m->playheadTicks();
        if (const ArrangerClip* a = instanceOfClipAt(*t, Tick(song), clip))
            if (std::optional<double> u = shownTimeAt(*current(), *a, song, lanes()))
                return *u;
    }
    return NAN;
}

double ClipSource::pendingSeek() {
    TesseraModule* m = ctx.module();
    if (showsSong())
        return m->pendingSeekTicks();
    const Track* t = m->song().findTrack(track);
    if (!t || !current())
        return NAN;
    LauncherStatus status = m->launcherStatus(track);
    if (status.queued >= 0 && status.queued < int(t->slots.size()) && t->slots[size_t(status.queued)].clip == clip)
        return status.queuedClipTime;
    if (status.onTimeline) {
        double song = m->pendingSeekTicks();
        if (!std::isfinite(song))
            return NAN;
        if (const ArrangerClip* a = instanceAt(*t, Tick(song)); a && a->clip == clip)
            if (std::optional<double> u = shownTimeAt(*current(), *a, song, lanes()))
                return *u;
    }
    return NAN;
}

double ClipSource::elapsed() {
    TesseraModule* m = ctx.module();
    const Track* track = m ? m->song().findTrack(this->track) : nullptr;
    const Clip* clip = current();
    if (!track || !clip)
        return NAN;
    LauncherStatus status = m->launcherStatus(track->id);
    bool launched = status.playing >= 0 && status.playing < int(track->slots.size()) &&
                    track->slots[size_t(status.playing)].clip == clip->id;
    if (launched)
        return status.elapsed;
    if (status.onTimeline) {
        // A timeline clip: it starts where it begins the clip, and runs slower when it is stretched.
        double song = m->playheadTicks();
        if (const ArrangerClip* a = instanceOfClipAt(*track, Tick(song), clip->id)) {
            double stretch = a->stretch > 0 ? double(a->stretch) : 1.0;
            return double(normalizeOffset(*clip, a->offset) - clipSpan(*clip).start) +
                   (song - double(a->position)) / stretch;
        }
    }
    return NAN;
}

int ClipSource::seekSlot() {
    TesseraModule* m = ctx.module();
    const Track* t = m->song().findTrack(track);
    if (!t || !current())
        return -1;
    LauncherStatus status = m->launcherStatus(track);
    bool launched =
        status.playing >= 0 && status.playing < int(t->slots.size()) && t->slots[size_t(status.playing)].clip == clip;
    if (launched)
        return status.playing;
    if (m->playMode() != PlayMode::Launcher)
        return -1;
    for (size_t i = 0; i < t->slots.size(); i++)
        if (t->slots[i].clip == clip)
            return int(i);
    return -1;
}

const ArrangerClip* ClipSource::seekInstance() {
    TesseraModule* m = ctx.module();
    const Track* t = m->song().findTrack(track);
    if (!t || !current() || m->playMode() != PlayMode::Arranger)
        return nullptr;
    if (const ArrangerClip* a = instance())
        return a;
    if (const ArrangerClip* a = instanceOfClipAt(*t, Tick(m->playheadTicks()), clip))
        return a;
    for (const ArrangerClip& a : t->arrangement)
        if (a.clip == clip)
            return &a;
    return nullptr;
}

bool ClipSource::canSeek() { return ctx.module() && (showsSong() || seekSlot() >= 0 || seekInstance()); }

void ClipSource::explainNoSeek() {
    TesseraModule* m = ctx.module();
    const Clip* c = current();
    if (!m || !c)
        return;
    if (m->playMode() != PlayMode::Arranger) {
        ctx.toast("This clip is only on the timeline, and the clips are playing");
        return;
    }
    EditorContext* e = &ctx;
    ctx.toast("This clip is not on the timeline, so it has no playhead", "Place on timeline",
              [e, track = track, clip = clip] { clipActions::placeOnTimeline(*e, track, clip); });
}

void ClipSource::seek(double tick, bool play) {
    TesseraModule* m = ctx.module();
    if (m && showsSong()) {
        ArrangerSource(ctx).seek(tick, play);
        return;
    }
    const Clip* c = current();
    if (!m || !c)
        return;
    int slot = seekSlot();
    if (slot >= 0) {
        LaunchEvent e;
        e.kind = LaunchEvent::Kind::Slot;
        e.track = track.value;
        e.index = slot;
        e.start = play;
        ClipSpan span = clipSpan(*c, lanes());
        Tick start = span.looping ? span.start : 0;
        Tick end = span.looping ? span.end : c->playEnd();
        e.clipTime = std::clamp(tick, double(start), std::max(double(start), double(end) - 1));
        m->launch(e);
        return;
    }
    if (const ArrangerClip* a = seekInstance()) {
        m->requestSeek(seekTickAt(*c, *a, tick, m->playheadTicks(), lanes()));
        if (play)
            m->requestTransport(kRequestPlay);
    }
}

const ArrangerClip* ClipSource::instance() {
    const arrange::IdSet& selected = ctx.state().clipSelection;
    if (selected.size() != 1 || !current())
        return nullptr;
    for (const Track& t : ctx.module()->song().tracks)
        for (const ArrangerClip& a : t.arrangement)
            if (a.id == *selected.begin() && a.clip == clip)
                return &a;
    return nullptr;
}

double ClipSource::instanceEnd() {
    const ArrangerClip* a = instance();
    if (!a)
        return NAN;
    if (std::isfinite(endPreview))
        return endPreview;
    double stretch = a->stretch > 0 ? double(a->stretch) : 1.0;
    return double(a->offset) + double(a->length) / stretch;
}

double ClipSource::instanceStart() {
    const ArrangerClip* a = instance();
    return a ? double(a->offset) : NAN;
}

void ClipSource::setInstanceEnd(double end) {
    endPreview = NAN;
    const ArrangerClip* a = instance();
    if (!a)
        return;
    TesseraModule* m = ctx.module();
    double stretch = a->stretch > 0 ? double(a->stretch) : 1.0;
    Tick length = std::max<Tick>(1, Tick(std::llround((end - double(a->offset)) * stretch)));
    arrange::Layout before = arrange::layoutOf(m->song());
    arrange::Layout after = before;
    for (arrange::Placed& p : after)
        if (p.clip.id == a->id)
            p.clip.length = length;
    m->perform(arrange::replaceArrangement(m->song(), "Timeline clip length", before, after));
}

namespace {

/// Where on the piano roll a playhead's region starts and how long it is, from its knobs, as the engine reads them.
std::pair<double, double> regionOf(const Playhead& p, std::pair<Tick, Tick> span) {
    const devices::TypeInfo& info = devices::playheadInfo();
    return playheads::regionFrom(
        devices::display(info.params[playheads::knob::kRegionStart], p.params[playheads::knob::kRegionStart]),
        devices::display(info.params[playheads::knob::kRegionLength], p.params[playheads::knob::kRegionLength]),
        double(span.first), double(span.second));
}

} // namespace

std::vector<TimelineSource::PlayheadSegment> ClipSource::playheadSegments() {
    TesseraModule* m = ctx.module();
    const Track* t = m ? m->song().findTrack(track) : nullptr;
    const Clip* c = current();
    const Device* device = t && c ? activePlayheads(*t, c) : nullptr;
    if (!device)
        return {};
    const Playhead* shown = deviceActions::shownPlayhead(ctx);
    std::pair<Tick, Tick> span = playheadSpan(*c, lanes());
    std::vector<PlayheadSegment> segments;
    for (const Playhead& p : device->playheads) {
        auto [regionStart, regionLength] = regionOf(p, span);
        if (regionLength <= 0)
            continue;
        segments.push_back(
            {p.id.value, regionStart, regionStart + regionLength, p.color, shown && shown->id == p.id, p.name});
    }
    return segments;
}

void ClipSource::setPlayheadSegment(uint64_t id, double start, double end) {
    TesseraModule* m = ctx.module();
    const Clip* c = current();
    if (!m || !c)
        return;
    std::pair<Tick, Tick> follows = playheadSpan(*c, lanes());
    double step = double(kPpq) / 4;
    using namespace playheads::knob;
    const devices::TypeInfo& info = devices::playheadInfo();
    int from = std::clamp(int(std::lround(start / step)), 0, playheads::kMaxRegionSteps);
    int length = std::clamp(int(std::lround((end - start) / step)), 1, playheads::kMaxRegionSteps);
    // Covering exactly what "follow the clip" covers is stored as that, so it moves with the loop. Any other span must
    // stay as dragged, so this compares with the same span the segment shows when it follows.
    if (std::abs(start - double(follows.first)) < 1 && std::abs(end - double(follows.first + follows.second)) < 1)
        from = length = 0;
    Song work = m->song();
    auto both = std::make_unique<CompoundCommand>("Move playhead segment");
    for (auto [k, v] : {std::pair<int, int>{kRegionStart, from}, {kRegionLength, length}}) {
        CommandPtr command = setParam(work, {ParamRef::Kind::Playhead, id, uint16_t(k)},
                                      devices::normalize(info.params[size_t(k)], float(v)));
        if (command)
            command->apply(work);
        both->add(std::move(command));
    }
    if (!both->empty())
        m->perform(std::move(both));
}

void ClipSource::openPlayheadSegmentMenu(uint64_t id) {
    TesseraModule* m = ctx.module();
    const Playhead* p = m ? findPlayhead(m->song(), PlayheadId(id)) : nullptr;
    if (!p)
        return;
    using namespace playheads::knob;
    EditorContext* c = &ctx;
    ParamRef start{ParamRef::Kind::Playhead, id, uint16_t(kRegionStart)};
    ParamRef length{ParamRef::Kind::Playhead, id, uint16_t(kRegionLength)};
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(p->name + "'s segment"));
    // A modulator on its start moves the segment as the song plays; one on its length makes it longer or shorter.
    menu->addChild(menus::item(icons::kAutomation, "Modulate, automate its start…", "",
                               [c, start] { deviceActions::openKnobMenu(*c, start); }));
    menu->addChild(menus::item(icons::kAutomation, "Modulate, automate its length…", "",
                               [c, length] { deviceActions::openKnobMenu(*c, length); }));
    menu->addChild(menus::separator());
    PlayheadId playhead(id);
    menu->addChild(menus::item(icons::kLoop, "Follow the clip's loop", "", [c, playhead] {
        deviceActions::setPlayheadValues(*c, playhead, {{kRegionStart, 0}, {kRegionLength, 0}},
                                         "Segment follows the clip");
    }));
}

} // namespace tessera
