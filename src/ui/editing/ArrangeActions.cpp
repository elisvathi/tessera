#include "ArrangeActions.hpp"

#include <set>
#include "BounceActions.hpp"

#include "AudioActions.hpp"
#include "ImportMidi.hpp"

#include "ExportMidi.hpp"
#include "TrackActions.hpp"

#include "../../model/ArrangementEdits.hpp"
#include "../../model/AudioEdits.hpp"
#include "../../model/LauncherCommands.hpp"
#include "../../model/TrackCommands.hpp"
#include "../../module/TesseraModule.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../views/Arranger.hpp"
#include "../views/ArrangerLanes.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "ClipActions.hpp"
#include "NoteClipboard.hpp"
#include "PasteActions.hpp"

#include <cmath>

namespace tessera::arrangeActions {

using arrange::IdSet;
using arrange::Layout;

namespace {

/// Instances copied with Ctrl/Cmd+C: positions relative to the earliest, tracks relative to the topmost.
struct Clipboard {
    std::vector<std::pair<int, ArrangerClip>> items; // (track offset in display order, instance)
    // The clips they play, as they were: cutting a clip's last instance removes the clip, and paste brings it back.
    std::vector<Clip> clips;
};
Clipboard clipboard;

TesseraModule* moduleOf(ArrangerLanes& lanes) { return lanes.context().module(); }

/// Runs `edit` on the committed layout and commits the result under `name`, keeping the selection.
template <typename F>
void editSelected(ArrangerLanes& lanes, const std::string& name, F edit) {
    const Layout& before = lanes.committed();
    IdSet ids = lanes.selection();
    if (ids.empty())
        return;
    Layout after = edit(before, ids);
    lanes.commit(name, before, after, ids);
}

std::vector<TrackId> songOrder(const Song& song) {
    std::vector<TrackId> order;
    for (const Track& t : song.tracks)
        order.push_back(t.id);
    return order;
}

arrange::IdSource idSource(ArrangerLanes& lanes) {
    return [&lanes] { return lanes.newInstanceId(); };
}

} // namespace

void deleteSelected(ArrangerLanes& lanes) {
    size_t n = lanes.selection().size();
    editSelected(lanes, "Delete " + arrange::countClips(n), [](const Layout& before, const IdSet& ids) {
        Layout out;
        for (const arrange::Placed& p : before)
            if (!ids.count(p.clip.id))
                out.push_back(p);
        return out;
    });
    lanes.selection().clear();
}

void duplicateSelected(ArrangerLanes& lanes) {
    const Layout& before = lanes.committed();
    IdSet ids = lanes.selection();
    auto [start, end] = arrange::span(before, ids);
    if (end <= start)
        return;
    IdSet added;
    Layout after =
        arrange::duplicate(before, ids, end - start, songOrder(moduleOf(lanes)->song()), 0, idSource(lanes), &added);
    after = lanes.settle(after, added, idSource(lanes));
    std::vector<Clip> copies;
    NextId next = moduleOf(lanes)->ids();
    for (arrange::Placed& p : after) {
        const Clip* c = added.count(p.clip.id) ? moduleOf(lanes)->song().findClip(p.clip.clip) : nullptr;
        if (!c)
            continue;
        copies.push_back(copyClip(*c, next));
        p.clip.clip = copies.back().id;
    }
    lanes.commit("Duplicate " + arrange::countClips(ids.size()), before, after, added, std::move(copies));
}

void split(ArrangerLanes& lanes, Tick at) {
    TesseraModule* m = moduleOf(lanes);
    const Layout& before = lanes.committed();
    IdSet ids = lanes.selection();
    if (ids.empty()) {
        // Nothing selected: the clips under that time on the selected track.
        for (const arrange::Placed& p : before)
            if (p.track == lanes.context().state().selectedTrack)
                ids.insert(p.clip.id);
    }
    IdSet right;
    Layout after = arrange::split(before, ids, at, m->song().clips, idSource(lanes), &right);
    if (right.empty())
        return;
    IdSet select = lanes.selection();
    select.insert(right.begin(), right.end());
    lanes.commit("Split " + arrange::countClips(right.size()), before, after, select);
}

namespace {

/// The hits of one timeline audio clip, in song ticks, and their loudness 0..1; empty while its file decodes.
struct Hits {
    TrackId track;
    const ArrangerClip* at = nullptr;
    std::vector<Tick> ticks;
    std::vector<float> level;
};

Hits hitsOf(TesseraModule& m, ArrangementId instance) {
    Hits h;
    for (const Track& t : m.song().tracks)
        for (const ArrangerClip& a : t.arrangement)
            if (a.id == instance) {
                h.track = t.id;
                h.at = &a;
            }
    const Clip* clip = h.at ? m.song().findClip(h.at->clip) : nullptr;
    AudioStore* store = m.audioStore();
    if (!clip || !clip->audio || !store)
        return h;
    // Every take this clip plays has its own file, so its own hits.
    regions::Files files = regions::filesOf(m.song(), *clip->audio);
    regions::List parts = regions::of(*clip, files);
    std::set<int> takes;
    for (const AudioRegion& r : parts)
        takes.insert(r.take);
    double tempo = m.tempo() > 0 ? m.tempo() : 120;
    std::vector<std::pair<Tick, float>> found;
    for (int take : takes) {
        SourceStatus status = store->status(takeContent(*clip->audio, take).source);
        if (!status.transients || status.sampleRate <= 0)
            continue;
        for (Tick t : hitTicks(*clip, *h.at, *status.transients, status.sampleRate, tempo, take)) {
            // Loudness: the waveform's peak just after each hit, against the loudest of them.
            float peak = 0.8f;
            double clipTick = double(h.at->offset) + double(t - h.at->position);
            if (clip->loopMode == LoopMode::Loop && clip->loopEnd > clip->loopStart)
                clipTick = double(clip->loopStart) + std::fmod(clipTick, double(clip->loopEnd - clip->loopStart));
            if (const AudioRegion* r = regions::at(parts, clipTick); r && status.peaks) {
                double frame = regions::frameAt(*clip->audio, *r, clipTick, files);
                float lo = 0, hi = 0;
                status.peaks->range(0, frame, frame + 0.02 * status.sampleRate, lo, hi);
                peak = std::max(std::fabs(lo), std::fabs(hi));
            }
            found.push_back({t, peak});
        }
    }
    std::sort(found.begin(), found.end());
    for (const auto& [t, peak] : found) {
        h.ticks.push_back(t);
        h.level.push_back(peak);
    }
    float most = h.level.empty() ? 1.f : *std::max_element(h.level.begin(), h.level.end());
    for (float& l : h.level)
        l = most > 0 ? std::clamp(l / most, 0.2f, 1.f) : 0.8f;
    return h;
}

} // namespace

void splitAtTransients(ArrangerLanes& lanes, ArrangementId instance) {
    TesseraModule* m = moduleOf(lanes);
    Hits hits = hitsOf(*m, instance);
    if (!hits.at) {
        return;
    }
    if (hits.ticks.empty()) {
        lanes.context().toast("No hits found in this clip (or its file is still loading)");
        return;
    }
    const Layout& before = lanes.committed();
    Layout after = before;
    IdSet ids{instance}, made;
    // Cut from left to right, each time the part on the right; not right at the clip's edges.
    Tick start = hits.at->position, edge = kPpq / 32;
    for (Tick t : hits.ticks) {
        if (t <= start + edge)
            continue;
        IdSet right;
        after = arrange::split(after, ids, t, m->song().clips, idSource(lanes), &right);
        if (right.empty())
            continue;
        made.insert(right.begin(), right.end());
        ids = right;
    }
    if (made.empty())
        return;
    made.insert(instance);
    lanes.commit("Split at transients", before, after, made);
}

void makeTriggers(ArrangerLanes& lanes, ArrangementId instance) {
    TesseraModule* m = moduleOf(lanes);
    Hits hits = hitsOf(*m, instance);
    if (!hits.at)
        return;
    if (hits.ticks.empty()) {
        lanes.context().toast("No hits found in this clip (or its file is still loading)");
        return;
    }
    const Song& song = m->song();
    const Track* source = song.findTrack(hits.track);
    const Clip* audio = song.findClip(hits.at->clip);
    int index = song.trackIndex(hits.track) + 1;
    CommandPtr add = addTrack(song, TrackType::Drum, index, m->ids());
    if (!add) {
        lanes.context().toast(trackActions::kTracksFull);
        return;
    }
    Song preview = song;
    add->apply(preview);
    Track& drums = preview.tracks[size_t(index)];
    // A new drum track starts with no lanes: the hits get one, on the first trigger output.
    std::vector<DrumLane> lanesBefore = drums.drumLanes;
    if (drums.drumLanes.empty()) {
        DrumLane hitsLane;
        hitsLane.name = "Hits";
        hitsLane.pitch = 36;
        hitsLane.outputIndex = 0;
        drums.drumLanes.push_back(hitsLane);
    }
    int8_t pitch = drums.drumLanes.front().pitch;
    double k = songTicksPerClipTick(*audio->audio, m->tempo() > 0 ? m->tempo() : 120);
    Tick span = Tick(std::llround(double(hits.at->length) * k));
    Clip clip;
    clip.id = m->newId<ClipId>();
    clip.name = (audio->name.empty() ? source->name : audio->name) + " triggers";
    clip.length = span;
    clip.loopMode = LoopMode::Off;
    for (size_t i = 0; i < hits.ticks.size(); i++) {
        Note n;
        n.id = m->newId<NoteId>();
        n.start = hits.ticks[i] - hits.at->position;
        n.length = kPpq / 8;
        n.pitch = pitch;
        n.velocity = hits.level[i];
        if (n.start >= 0 && n.start < span)
            clip.notes.push_back(n);
    }
    std::sort(clip.notes.begin(), clip.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    TrackId drumId = drums.id;
    CommandPtr place = arrange::placeNewClip(preview, drumId, hits.at->position, clip, ArrangementId(m->newId<ArrangementId>()),
                                    idSource(lanes), false, clip.name);
    auto all = std::make_unique<CompoundCommand>("Make triggers from audio");
    all->add(std::move(add));
    if (drums.drumLanes != lanesBefore)
        all->add(std::make_unique<SetTrackField<std::vector<DrumLane>>>("Add lane", drums.id, &Track::drumLanes,
                                                                         lanesBefore, drums.drumLanes));
    // The new track is named after the audio track.
    if (CommandPtr rename = setTrackField(preview, drumId, &Track::name, source->name + " triggers", "Rename"))
        all->add(std::move(rename));
    all->add(std::move(place));
    m->perform(std::move(all));
    lanes.context().state().selectedTrack = drumId;
    lanes.context().toast("Added " + source->name + " triggers: " + std::to_string(clip.notes.size()) +
                          " hits on its first lane");
}

void glueSelected(ArrangerLanes& lanes) {
    TesseraModule* m = moduleOf(lanes);
    IdSet ids = lanes.selection();
    CommandPtr command = arrange::glue(m->song(), ids, m->ids());
    if (!command) {
        // Audio from different files, or with gaps: render them into one new file.
        std::vector<arrange::Placed> picked = arrange::pick(lanes.committed(), ids);
        bool audio = !picked.empty(), oneTrack = true;
        std::vector<ArrangementId> instances;
        for (const arrange::Placed& p : picked) {
            const Clip* c = m->song().findClip(p.clip.clip);
            audio &= c && c->audio;
            oneTrack &= p.track == picked.front().track;
            instances.push_back(p.clip.id);
        }
        if (audio && picked.size() > 1) {
            if (!oneTrack)
                lanes.context().toast("Audio clips glue on one track at a time");
            else if (m->glueAudio(picked.front().track, instances))
                lanes.context().toast("Gluing " + std::to_string(picked.size()) + " audio clips into one file");
        }
        return;
    }
    IdSet old = arrange::idsOf(lanes.committed());
    m->perform(std::move(command));
    // Select the glued instance: the one that wasn't there before.
    lanes.selection().clear();
    for (const arrange::Placed& p : lanes.committed())
        if (!old.count(p.clip.id))
            lanes.selection().insert(p.clip.id);
}

void makeUniqueSelected(ArrangerLanes& lanes) {
    TesseraModule* m = moduleOf(lanes);
    m->perform(arrange::makeUnique(m->song(), lanes.selection(), m->ids()));
}

void setMuted(ArrangerLanes& lanes, bool muted) {
    editSelected(lanes, muted ? "Mute clips" : "Unmute clips",
                 [muted](const Layout& l, const IdSet& ids) { return arrange::setMuted(l, ids, muted); });
}

void transpose(ArrangerLanes& lanes, int semitones) {
    editSelected(lanes, "Transpose clips",
                 [semitones](const Layout& l, const IdSet& ids) { return arrange::transpose(l, ids, semitones); });
}

void resetLevel(ArrangerLanes& lanes) {
    TesseraModule* m = moduleOf(lanes);
    if (!m)
        return;
    std::vector<ClipId> audio;
    for (const arrange::Placed& p : lanes.committed()) {
        if (!lanes.selection().count(p.clip.id))
            continue;
        const Clip* c = m->song().findClip(p.clip.clip);
        if (c && c->audio && c->audio->gainDb != 0 && std::find(audio.begin(), audio.end(), c->id) == audio.end())
            audio.push_back(c->id);
    }
    if (audio.empty())
        return;
    auto all = std::make_unique<CompoundCommand>("Reset clip gain");
    for (ClipId id : audio)
        all->add(editAudio(m->song(), id, [](AudioContent& a) { a.gainDb = 0; }, "Reset clip gain"));
    m->perform(std::move(all));
}

void resetStretch(ArrangerLanes& lanes) {
    editSelected(lanes, "Reset stretch", [](const Layout& l, const IdSet& ids) {
        Layout out = l;
        for (arrange::Placed& p : out) {
            if (!ids.count(p.clip.id) || p.clip.stretch == 1.f)
                continue;
            p.clip.length = std::max<Tick>(1, Tick(std::llround(double(p.clip.length) / double(p.clip.stretch))));
            p.clip.stretch = 1.f;
        }
        return out;
    });
}

void nudge(ArrangerLanes& lanes, Tick ticks) {
    TesseraModule* m = moduleOf(lanes);
    const Layout& before = lanes.committed();
    IdSet ids = lanes.selection();
    Layout after = arrange::move(before, ids, ticks, songOrder(m->song()), 0);
    after = lanes.settle(after, ids, idSource(lanes));
    lanes.commit("Nudge " + arrange::countClips(ids.size()), before, after, ids);
}

void changeLength(ArrangerLanes& lanes, Tick ticks) {
    const Layout& before = lanes.committed();
    IdSet ids = lanes.selection();
    Layout after = arrange::resizeEnd(before, ids, ticks, std::max<Tick>(1, std::abs(ticks)));
    after = lanes.settle(after, ids, idSource(lanes));
    lanes.commit("Resize " + arrange::countClips(ids.size()), before, after, ids);
}

void selectAll(ArrangerLanes& lanes) {
    lanes.selection() = arrange::idsOf(lanes.committed());
    lanes.context().state().songTarget = SongTarget::Clips;
}

void selectNone(ArrangerLanes& lanes) { lanes.selection().clear(); }

void selectInvert(ArrangerLanes& lanes) {
    IdSet inverted;
    for (const arrange::Placed& p : lanes.committed())
        if (!lanes.selection().count(p.clip.id))
            inverted.insert(p.clip.id);
    lanes.selection() = inverted;
}

void copy(ArrangerLanes& lanes) {
    TesseraModule* m = moduleOf(lanes);
    Layout chosen = arrange::pick(lanes.committed(), lanes.selection());
    if (chosen.empty())
        return;
    std::vector<TrackId> order = songOrder(m->song());
    auto [start, end] = arrange::span(chosen, lanes.selection());
    int top = int(order.size());
    for (const arrange::Placed& p : chosen)
        top = std::min(top, int(std::find(order.begin(), order.end(), p.track) - order.begin()));
    clipboard.items.clear();
    clipboard.clips.clear();
    NoteClipboard::get().clipsCopied();
    for (const arrange::Placed& p : chosen) {
        ArrangerClip a = p.clip;
        a.position -= start;
        int row = int(std::find(order.begin(), order.end(), p.track) - order.begin());
        clipboard.items.push_back({row - top, a});
        bool kept =
            std::any_of(clipboard.clips.begin(), clipboard.clips.end(), [&](const Clip& c) { return c.id == a.clip; });
        if (const Clip* clip = m->song().findClip(a.clip); clip && !kept)
            clipboard.clips.push_back(*clip);
    }
}

void cut(ArrangerLanes& lanes) {
    copy(lanes);
    deleteSelected(lanes);
}

void paste(ArrangerLanes& lanes, bool atMouse) {
    TesseraModule* m = moduleOf(lanes);
    if (!atMouse && pasteActions::notesCopiedLast()) {
        pasteActions::onSelectedTrack(lanes.context());
        return;
    }
    if (clipboard.items.empty())
        return;
    const Song& song = m->song();
    std::vector<TrackId> order = songOrder(song);
    int base = song.trackIndex(lanes.context().state().selectedTrack);
    if (base < 0)
        base = 0;
    double mouse = lanes.mouseTick();
    Tick at =
        atMouse && std::isfinite(mouse) ? lanes.snapTick(mouse, false, {}) : Tick(std::llround(m->playheadTicks()));
    const Layout& before = lanes.committed();
    Layout after = before;
    IdSet added;
    std::vector<Clip> restored;
    NextId next = m->ids();
    for (const auto& [rowOffset, item] : clipboard.items) {
        int row = base + rowOffset;
        if (row >= int(order.size()))
            continue; // past the last track
        const Clip* pasted = song.findClip(item.clip);
        for (const Clip& c : clipboard.clips)
            if (!pasted && c.id == item.clip)
                pasted = &c;
        const Track* onto = song.findTrack(order[size_t(row)]);
        if (pasted && onto && pasted->audio.has_value() != (onto->type == TrackType::Audio))
            continue; // a clip only goes on a track of its own kind
        if (!song.findClip(item.clip)) {
            auto kept = std::find_if(clipboard.clips.begin(), clipboard.clips.end(),
                                     [&](const Clip& c) { return c.id == item.clip; });
            if (kept == clipboard.clips.end())
                continue;
            bool once = std::none_of(restored.begin(), restored.end(), [&](const Clip& c) { return c.id == kept->id; });
            if (once)
                restored.push_back(*kept);
        }
        arrange::Placed p{order[size_t(row)], item};
        if (const Clip* source = song.findClip(item.clip)) {
            restored.push_back(copyClip(*source, next));
            p.clip.clip = restored.back().id;
        }
        p.clip.id = lanes.newInstanceId();
        p.clip.position = std::max<Tick>(0, at + item.position);
        after.push_back(p);
        added.insert(p.clip.id);
    }
    after = lanes.settle(after, added, idSource(lanes));
    lanes.commit("Paste " + arrange::countClips(added.size()), before, after, added, std::move(restored));
}

void openInEditor(ArrangerLanes& lanes, ArrangementId id) {
    EditorContext& ctx = lanes.context();
    const arrange::Placed* p = arrange::find(lanes.committed(), id);
    if (!p)
        return;
    bool alreadyOpen =
        ctx.state().selectedClip == p->clip.clip && ctx.state().focus == Pane::Detail && !ctx.state().mixerOpen;
    // Opening a clip shows its editor, also when the lower pane was showing the mixer.
    ctx.state().mixerOpen = false;
    lanes.selection() = {id};
    clipActions::select(ctx, p->track, p->clip.clip);
    ctx.state().focus = Pane::Detail;
    if (ctx.state().maximized == Pane::Top)
        ctx.state().maximized.reset();
    else if (alreadyOpen)
        ctx.state().maximized = Pane::Detail; // double-click again: the piano roll fills the editor
}

void appendClipMenu(rack::ui::Menu* menu, ArrangerLanes& lanes, ArrangementId clicked, Tick at) {
    TesseraModule* m = moduleOf(lanes);
    const Song& song = m->song();
    const arrange::Placed* placed = arrange::find(lanes.committed(), clicked);
    const Clip* clip = placed ? song.findClip(placed->clip.clip) : nullptr;
    if (!clip)
        return;
    ArrangerLanes* l = &lanes;
    ClipId clipId = clip->id;
    size_t n = lanes.selection().size();
    int uses = song.clipUses(clipId);
    std::string title = n > 1 ? arrange::countClips(n) : (clip->name.empty() ? "Clip" : clip->name);
    if (n == 1 && uses > 1)
        title += "  (" + std::to_string(uses) + " linked copies)";
    const Track* holder = song.findTrack(placed->track);
    menu->addChild(menus::title(title, clip->ownColor ? clip->ownColor : holder ? holder->color : clip->color));

    // The order every clip and track menu has (DECISIONS §222).
    bool audio = clip->isAudio();
    menu->addChild(menus::item(audio ? icons::kAudio : icons::kNotes,
                               audio ? "Open in the audio editor" : "Open in piano roll", "double-click",
                               [l, clicked] { openInEditor(*l, clicked); }));
    if (n > 1 && !audio) {
        std::vector<ClipId> together;
        for (const arrange::Placed& p : lanes.committed())
            if (lanes.selection().count(p.clip.id))
                together.push_back(p.clip.clip);
        TrackId track = placed->track;
        menu->addChild(
            menus::item(icons::kTogether, "Edit together in the piano roll", "", [l, together, track, clipId] {
                clipActions::editTogether(l->context(), together, track, clipId);
            }));
    }
    EditorContext* c = &lanes.context();
    menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kRename, "Rename", "", [c, clipId] { clipActions::startRename(*c, clipId); }));
    {
        // Every selected clip takes the colour, the one clicked too.
        std::vector<ClipId> coloured{clipId};
        for (const arrange::Placed& p : lanes.committed())
            if (lanes.selection().count(p.clip.id) &&
                std::find(coloured.begin(), coloured.end(), p.clip.clip) == coloured.end())
                coloured.push_back(p.clip.clip);
        clipActions::appendColorMenu(menu, *c, coloured);
    }
    menu->addChild(
        menus::item(icons::kDuplicate, "Duplicate", shortcutLabel(Action::Duplicate), [l] { duplicateSelected(*l); }));
    menu->addChild(menus::item(
        icons::kUnlink, "Make unique", shortcutLabel(Action::MakeUnique), [l] { makeUniqueSelected(*l); }, uses <= 1));
    menu->addChild(menus::item(icons::kDelete, "Delete", shortcutLabel(Action::Delete), [l] { deleteSelected(*l); }));
    menu->addChild(menus::separator());
    // This copy on the timeline.
    menu->addChild(menus::item(icons::kSplit, "Split here", shortcutLabel(Action::Split), [l, at] { split(*l, at); }));
    menu->addChild(menus::item(icons::kJoin, "Glue", shortcutLabel(Action::Glue), [l] { glueSelected(*l); }));
    bool muted = placed->clip.muted;
    menu->addChild(menus::item(icons::kMute, muted ? "Unmute" : "Mute", "", [l, muted] { setMuted(*l, !muted); }));
    // Overlapping clips stack in rows; these swap it with the clip in the row above or below. Where they share an
    // AUTO channel the clip on the lowest row plays it, as a newer take lands there.
    // Audio clips never stack (they crossfade), and their pitch and gain live on the clip, not the copy.
    if (!audio) {
        auto moveInStack = [l, clicked](int direction, const char* name) {
            const arrange::Layout& before = l->committed();
            l->commit(name, before, arrange::moveInStack(before, clicked, direction), arrange::IdSet{clicked});
        };
        menu->addChild(menus::item(
            icons::kUp, "Move up a row", "", [moveInStack] { moveInStack(-1, "Move clip up a row"); },
            !arrange::canMoveInStack(lanes.committed(), clicked, -1)));
        menu->addChild(menus::item(
            icons::kDown, "Move down a row", "", [moveInStack] { moveInStack(+1, "Move clip down a row"); },
            !arrange::canMoveInStack(lanes.committed(), clicked, +1)));

        menu->addChild(menus::submenu(
            icons::kPitch, "Transpose", std::to_string(placed->clip.transpose), [l](rack::ui::Menu* sub) {
                for (int d : {12, 1, -1, -12})
                    sub->addChild(
                        menus::item((d > 0 ? "+" : "") + std::to_string(d), "", [l, d] { transpose(*l, d); }));
                sub->addChild(menus::item(icons::kReset, "Reset", "", [l] {
                    editSelected(*l, "Reset transpose", [](const Layout& lay, const IdSet& ids) {
                        Layout out = lay;
                        for (arrange::Placed& p : out)
                            if (ids.count(p.clip.id))
                                p.clip.transpose = 0;
                        return out;
                    });
                }));
            }));
        menu->addChild(
            menus::item(icons::kReset, "Reset stretch", "", [l] { resetStretch(*l); }, placed->clip.stretch == 1.f));
    }

    menu->addChild(menus::separator());
    // The clip itself: every copy of it changes.
    menu->addChild(menus::toggle(
        icons::kLoop, "Loop", "",
        [c, clipId] {
            const Clip* cl = c->module()->song().findClip(clipId);
            return cl && cl->loopMode == LoopMode::Loop;
        },
        [c, clipId](bool on) {
            TesseraModule* mod = c->module();
            mod->perform(setClipField(mod->song(), clipId, &Clip::loopMode, on ? LoopMode::Loop : LoopMode::Off,
                                      on ? "Loop clip" : "Play clip once"));
        }));
    // Takes: the whole clip plays one, in every linked copy. The audio editor mixes them.
    if (const Clip* ac = m->song().findClip(placed->clip.clip); audio && ac && ac->audio && !ac->audio->takes.empty()) {
        int count = int(ac->audio->takes.size()) + 1;
        ClipId clipId = ac->id;
        menu->addChild(
            menus::submenu(icons::kLanes, "Take", regions::playingText(*ac), [c, count, clipId](rack::ui::Menu* sub) {
                TesseraModule* mm = c->module();
                const Clip* shown = mm ? mm->song().findClip(clipId) : nullptr;
                if (!shown || !shown->audio)
                    return;
                sub->addChild(menus::label("The whole clip plays"));
                std::string playing = regions::playingText(*shown);
                for (int k = -1; k < count - 1; k++)
                    sub->addChild(menus::check(
                        regions::takeName(*shown->audio, k), "",
                        [playing, k] { return playing == "take " + std::to_string(k + 2); },
                        [c, clipId, k] {
                            TesseraModule* mod = c->module();
                            mod->perform(regions::useTake(mod->song(), clipId, k, mod->ids()));
                        }));
                sub->addChild(menus::hint("The audio editor mixes takes (Alt+T)"));
            }));
    }
    if (!audio) {
        clipActions::appendScaleMenu(menu, *c, clipId);
        // Devices for every selected clip, when the clicked one is among them.
        std::vector<ClipId> clips = {clipId};
        if (lanes.selection().count(clicked))
            for (const arrange::Placed& p : lanes.committed())
                if (lanes.selection().count(p.clip.id) &&
                    std::find(clips.begin(), clips.end(), p.clip.clip) == clips.end())
                    clips.push_back(p.clip.clip);
        clipActions::appendDevicesMenu(menu, *c, clips);
    }
    menu->addChild(menus::separator());
    const Track* ownerTrack = c->module() ? c->module()->song().findTrack(placed->track) : nullptr;
    TrackId owner = placed->track;
    if (ownerTrack && c->module()->soundIndex(owner) >= 0)
        menu->addChild(menus::item(icons::kBounce, "Bounce audio to a new track…", shortcutLabel(Action::Bounce),
                                   [c, owner] { bounceActions::openAudioDialog(*c, owner); }));
    if (ownerTrack && ownerTrack->type != TrackType::Audio)
        menu->addChild(menus::item(icons::kBounce, "Bounce notes to a new track…", "",
                                   [c, owner] { bounceActions::openNotes(*c, owner); }));
    {
        std::vector<std::pair<TrackId, ClipId>> clips;
        for (const arrange::Placed& p : lanes.committed())
            if (lanes.selection().count(p.clip.id) || p.clip.id == clicked) {
                std::pair<TrackId, ClipId> one{p.track, p.clip.clip};
                if (std::find(clips.begin(), clips.end(), one) == clips.end())
                    clips.push_back(one);
            }
        if (!audio)
            menu->addChild(menus::submenu(icons::kFile, "Files", "", [l, c, clips, clipId](rack::ui::Menu* sub) {
                sub->addChild(menus::item(icons::kExport,
                                          clips.size() > 1 ? "Export clips as MIDI…" : "Export as MIDI…", "",
                                          [l, clips] { exportMidi::openClips(l->context(), clips); }));
                sub->addChild(menus::item(icons::kSave, "Save as Tessera clip file…", "",
                                          [c, clipId] { clipActions::exportClip(*c, clipId); }));
            }));
    }
    if (audio)
        audioActions::appendAudioClipMenu(menu, lanes.context(), clipId, [l, clicked](rack::ui::Menu* sub) {
            sub->addChild(menus::item(icons::kSplit, "Split at transients", "",
                                      [l, clicked] { splitAtTransients(*l, clicked); }));
            sub->addChild(
                menus::item(icons::kDrum, "Make triggers from audio", "", [l, clicked] { makeTriggers(*l, clicked); }));
        });
}

void appendLaneMenu(rack::ui::Menu* menu, ArrangerLanes& lanes, TrackId track, Tick at) {
    TesseraModule* m = moduleOf(lanes);
    const Track* t = m->song().findTrack(track);
    if (!t)
        return;
    ArrangerLanes* l = &lanes;
    menu->addChild(menus::label(t->name));
    if (t->type != TrackType::Audio) {
        menu->addChild(menus::item(icons::kAdd, "Create clip here", "double-click", [l, track, at] {
            TesseraModule* mod = l->context().module();
            Tick bar = ticksPerBar(mod->song().timeSig);
            ClipId clip = l->newClipId();
            ArrangementId id = l->newInstanceId();
            mod->perform(arrange::drawClip(
                mod->song(), track, at, bar, clip, id, [l] { return l->newInstanceId(); },
                l->context().state().stackClips));
            l->selection() = {id};
            clipActions::select(l->context(), track, clip);
        }));
    }
    if (t->type == TrackType::Audio)
        menu->addChild(menus::item(icons::kImport, "Import audio file here…", "",
                                   [l, track, at] { audioActions::importToTimeline(l->context(), track, at); }));
    if (t->type != TrackType::Audio) {
        menu->addChild(menus::item(icons::kImport, "Import MIDI file here…", "", [l, track, at] {
            std::string path = importMidi::pickFile(); // the dialog blocks; check the module again after it
            if (path.empty() || !l->context().module())
                return;
            importMidi::chooseClip(l->context(), path, [l, track, at](Clip clip) {
                TesseraModule* mod = l->context().module();
                if (!mod)
                    return;
                ClipId id = clip.id;
                ArrangementId instance = l->newInstanceId();
                mod->perform(arrange::placeNewClip(
                    mod->song(), track, at, std::move(clip), instance, [l] { return l->newInstanceId(); },
                    l->context().state().stackClips, "Import MIDI file"));
                l->selection() = {instance};
                clipActions::select(l->context(), track, id);
            });
        }));
    }
    menu->addChild(menus::item(
        icons::kPaste, "Paste", shortcutLabel(Action::Paste), [l] { paste(*l, false); },
        clipboard.items.empty() && !pasteActions::notesCopiedLast()));
    // The launcher's clips of this track, ready to drop here.
    std::vector<ClipId> slotClips;
    for (const ClipSlot& s : t->slots)
        if (s.clip && std::find(slotClips.begin(), slotClips.end(), *s.clip) == slotClips.end())
            slotClips.push_back(*s.clip);
    if (!slotClips.empty()) {
        menu->addChild(
            menus::submenu(icons::kPlace, "Place launcher clip", "", [l, track, at, slotClips](rack::ui::Menu* sub) {
                const Song& song = l->context().module()->song();
                for (ClipId id : slotClips) {
                    const Clip* clip = song.findClip(id);
                    if (!clip)
                        continue;
                    sub->addChild(
                        menus::item(clip->name.empty() ? "Clip" : clip->name, "", [l, track, at, id] {
                            TesseraModule* mod = l->context().module();
                            mod->perform(arrange::placeClip(
                                mod->song(), track, id, at, [l] { return l->newInstanceId(); },
                                l->context().state().stackClips));
                        }));
                }
            }));
    }
    // Edit modes, also in the arranger's corner when there is room.
    EditorContext* c = &lanes.context();
    menu->addChild(menus::separator());
    menu->addChild(menus::check(
        icons::kJoin, "Ripple (deleting closes the gap)", "", [c] { return c->state().ripple; },
        [c] { c->state().ripple = !c->state().ripple; }));
    menu->addChild(menus::check(
        icons::kAutomation, "Automation follows clips", "", [c] { return c->state().automationFollowsClips; },
        [c] { c->state().automationFollowsClips = !c->state().automationFollowsClips; }));
    menu->addChild(menus::item(icons::kAutomation, "Add automation lane", "",
                               [c, track] { trackActions::addAutomationLane(*c, track); }));
}

} // namespace tessera::arrangeActions
