#include "PasteNotes.hpp"

#include "Arrangement.hpp"
#include "ArrangementEdits.hpp"
#include "LauncherCommands.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tessera::pasteNotes {

namespace {

/// The first scene of `track` that holds `clip`, or -1.
int slotHolding(const Track& track, ClipId clip) {
    for (size_t i = 0; i < track.slots.size(); i++)
        if (track.slots[i].clip == clip)
            return int(i);
    return -1;
}

/// Moves `notes`, whose earliest starts at 0, to start at `at`.
void placeAt(edits::NoteList& notes, Tick at) {
    for (Note& n : notes)
        n.start += at;
}

/// Adds `notes` at `at` in a clip that exists. They remove nothing there (docs/DECISIONS.md §191).
Result intoClip(const Song& song, const Clip& clip, edits::NoteList notes, Tick at) {
    Result r;
    if (clip.isAudio())
        return r;
    placeAt(notes, at);
    r.clip = clip.id;
    r.notes = edits::idsOf(notes);
    r.already = std::all_of(notes.begin(), notes.end(), [&](const Note& n) {
        return std::any_of(clip.notes.begin(), clip.notes.end(), [&](const Note& o) {
            return o.start == n.start && o.pitch == n.pitch && o.length == n.length && o.channel == n.channel;
        });
    });
    if (r.already)
        return r;
    edits::NoteList after = clip.notes;
    after.insert(after.end(), notes.begin(), notes.end());
    std::sort(after.begin(), after.end(), noteOrder);
    r.command = editNotes(song, "Paste " + countNotes(notes.size()), clip.id, clip.notes, after);
    return r;
}

/// A new clip for `track` with the copied clip's length and loop, holding `notes` where they were.
Clip newClip(const Song& song, const Track& track, const Origin& origin, edits::NoteList notes, const NextId& nextId) {
    Clip clip = origin.frame;
    clip.id = ClipId(nextId());
    clip.name = newClipName(song);
    clip.color = track.color;
    placeAt(notes, origin.first);
    std::sort(notes.begin(), notes.end(), noteOrder);
    clip.notes = std::move(notes);
    return clip;
}

Result onTimeline(const Song& song, const Track& track, const Origin& origin, edits::NoteList notes,
                  const NextId& nextId) {
    if (const ArrangerClip* there = instanceAt(track, origin.song)) {
        const Clip* clip = song.findClip(there->clip);
        if (!clip)
            return {};
        std::optional<double> at = shownTimeAt(*clip, *there, double(origin.song), &track.drumLanes);
        Result r = intoClip(song, *clip, std::move(notes), at ? Tick(std::llround(*at)) : 0);
        r.instance = there->id;
        return r;
    }
    ArrangerClip placed = *origin.instance;
    // The free space around the notes: the new clip never covers or cuts another one.
    Tick from = placed.position, to = instanceEnd(placed);
    Tick inside = std::clamp(origin.song, from, std::max(from, to - 1));
    for (const ArrangerClip& a : track.arrangement) {
        if (a.position > inside)
            to = std::min(to, a.position);
        else
            from = std::max(from, instanceEnd(a));
    }
    if (to <= from)
        return {};
    Result r;
    Clip clip = newClip(song, track, origin, std::move(notes), nextId);
    placed.offset =
        normalizeOffset(clip, placed.offset + Tick(std::llround(double(from - placed.position) / stretchOf(placed))));
    placed.id = ArrangementId(nextId());
    placed.clip = clip.id;
    placed.position = from;
    placed.length = to - from;
    placed.muted = false;
    placed.layer = 0;
    r.clip = clip.id;
    r.instance = placed.id;
    r.notes = edits::idsOf(clip.notes);
    std::string name = "Paste " + countNotes(clip.notes.size());
    arrange::Layout before = arrange::layoutOf(song), after = before;
    after.push_back({track.id, placed});
    auto compound = std::make_unique<CompoundCommand>(name);
    compound->add(std::make_unique<AddClip>(std::move(clip)));
    compound->add(arrange::replaceArrangement(song, name, before, after));
    r.command = std::move(compound);
    return r;
}

Result inSlot(const Song& song, const Track& track, const Origin& origin, edits::NoteList notes, int slot,
              const NextId& nextId) {
    if (slot < 0 || slot >= int(track.slots.size())) {
        slot = 0;
        while (slot < int(track.slots.size()) && track.slots[size_t(slot)].clip)
            slot++;
    }
    if (slot >= int(track.slots.size()))
        return {};
    if (const auto& held = track.slots[size_t(slot)].clip) {
        const Clip* clip = song.findClip(*held);
        return clip ? intoClip(song, *clip, std::move(notes), origin.first) : Result{};
    }
    Result r;
    Clip clip = newClip(song, track, origin, std::move(notes), nextId);
    r.clip = clip.id;
    r.notes = edits::idsOf(clip.notes);
    auto compound = std::make_unique<CompoundCommand>("Paste " + countNotes(clip.notes.size()));
    compound->add(std::make_unique<AddClipToSlot>(track.id, slot, std::move(clip)));
    r.command = std::move(compound);
    return r;
}

} // namespace

Origin originOf(const Track& track, const Clip& clip, const edits::NoteList& notes, const ArrangerClip* instance) {
    Origin o;
    o.frame.length = clip.length;
    o.frame.loopStart = clip.loopStart;
    o.frame.loopEnd = clip.loopEnd;
    o.frame.loopMode = clip.loopMode;
    o.first = notes.empty() ? 0 : std::numeric_limits<Tick>::max();
    for (const Note& n : notes)
        o.first = std::min(o.first, n.start);
    o.slot = slotHolding(track, clip.id);
    if (!instance && o.slot < 0)
        for (const ArrangerClip& a : track.arrangement)
            if (a.clip == clip.id && (!instance || a.position < instance->position))
                instance = &a;
    if (!instance)
        return o;
    o.instance = *instance;
    std::optional<double> at =
        songTickAt(clip, *instance, double(o.first), double(instance->position), &track.drumLanes);
    // A note the timeline clip doesn't play (trimmed off) counts from where it would be.
    o.song = at ? Tick(std::llround(*at))
                : std::max<Tick>(0, instance->position +
                                        Tick(std::llround(double(o.first - instance->offset) * stretchOf(*instance))));
    return o;
}

Result atOriginalTime(const Song& song, const Origin& origin, edits::NoteList notes, const Target& target,
                      const NextId& nextId) {
    const Track* track = song.findTrack(target.track);
    if (!track || track->type == TrackType::Audio || notes.empty())
        return {};
    if (target.slot >= 0)
        return inSlot(song, *track, origin, std::move(notes), target.slot, nextId);
    const Clip* clip = target.clip.valid() ? song.findClip(target.clip) : nullptr;
    bool clipOnTimeline = clip && std::any_of(track->arrangement.begin(), track->arrangement.end(),
                                              [&](const ArrangerClip& a) { return a.clip == clip->id; });
    if (origin.instance && (!clip || clipOnTimeline))
        return onTimeline(song, *track, origin, std::move(notes), nextId);
    if (clip)
        return intoClip(song, *clip, std::move(notes), origin.first);
    return inSlot(song, *track, origin, std::move(notes), origin.slot, nextId);
}

} // namespace tessera::pasteNotes
