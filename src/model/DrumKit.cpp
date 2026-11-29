#include "DrumKit.hpp"
#include "TrackColors.hpp"

#include <algorithm>
#include <limits>
#include <numeric>

namespace tessera {

namespace {

DrumLane lane(const char* name, int pitch, int output, int choke = 0) {
    DrumLane l;
    l.name = name;
    l.pitch = int8_t(pitch);
    l.outputIndex = output;
    l.chokeGroup = choke;
    l.color = trackColorForIndex(output); // each sound its own colour, in the editor and on Drum Out
    return l;
}

} // namespace

std::vector<DrumLane> drumKit(DrumKitPreset preset) {
    switch (preset) {
    case DrumKitPreset::Standard8:
        return {lane("Kick", 36, 0),          lane("Snare", 38, 1),       lane("Clap", 39, 2),
                lane("Closed hat", 42, 3, 1), lane("Open hat", 46, 4, 1), lane("Low tom", 45, 5),
                lane("High tom", 50, 6),      lane("Rim", 37, 7)};
    case DrumKitPreset::Gm16:
        return {lane("Kick", 36, 0),        lane("Rim", 37, 1),           lane("Snare", 38, 2),
                lane("Clap", 39, 3),        lane("Closed hat", 42, 4, 1), lane("Pedal hat", 44, 5, 1),
                lane("Open hat", 46, 6, 1), lane("Low tom", 45, 7),       lane("Mid tom", 47, 8),
                lane("High tom", 50, 9),    lane("Crash", 49, 10),        lane("Ride", 51, 11),
                lane("Snare 2", 40, 12),    lane("Cowbell", 56, 13),      lane("Shaker", 70, 14),
                lane("Tambourine", 54, 15)};
    case DrumKitPreset::Acoustic16:
        // A rock kit with two rack toms and two floor toms, laid out like e-drum modules and acoustic drum samplers.
        return {lane("Kick", 36, 0),        lane("Snare", 38, 1),         lane("Rimshot", 40, 2),
                lane("Side stick", 37, 3),  lane("Closed hat", 42, 4, 1), lane("Pedal hat", 44, 5, 1),
                lane("Open hat", 46, 6, 1), lane("Tom 1", 48, 7),         lane("Tom 2", 47, 8),
                lane("Floor tom", 43, 9),   lane("Floor tom 2", 41, 10),  lane("Crash", 49, 11),
                lane("Crash 2", 57, 12),    lane("China", 52, 13),        lane("Ride", 51, 14),
                lane("Ride bell", 53, 15)};
    case DrumKitPreset::Machine16:
        // The sixteen voices of the classic analog drum machine, on the notes its MIDI versions use.
        return {lane("Kick", 36, 0),      lane("Rim", 37, 1),           lane("Snare", 38, 2),
                lane("Clap", 39, 3),      lane("Closed hat", 42, 4, 1), lane("Open hat", 46, 5, 1),
                lane("Low tom", 45, 6),   lane("Mid tom", 47, 7),       lane("High tom", 50, 8),
                lane("Low conga", 64, 9), lane("Mid conga", 63, 10),    lane("High conga", 62, 11),
                lane("Claves", 75, 12),   lane("Maracas", 70, 13),      lane("Cowbell", 56, 14),
                lane("Cymbal", 49, 15)};
    case DrumKitPreset::Machine11:
        // The eleven voices of the classic dance-music drum machine.
        return {lane("Kick", 36, 0),     lane("Rim", 37, 1),           lane("Snare", 38, 2),
                lane("Clap", 39, 3),     lane("Low tom", 45, 4),       lane("Mid tom", 47, 5),
                lane("High tom", 50, 6), lane("Closed hat", 42, 7, 1), lane("Open hat", 46, 8, 1),
                lane("Crash", 49, 9),    lane("Ride", 51, 10)};
    case DrumKitPreset::Pads16: {
        // A 4x4 pad grid's notes, 36 to 51 from the bottom left, as pad controllers and samplers send them.
        std::vector<DrumLane> pads;
        for (int i = 0; i < 16; i++)
            pads.push_back(lane(gmDrumName(36 + i), 36 + i, i, (36 + i == 42 || 36 + i == 44 || 36 + i == 46) ? 1 : 0));
        return pads;
    }
    case DrumKitPreset::Percussion16:
        return {lane("High bongo", 60, 0),  lane("Low bongo", 61, 1),  lane("Mute conga", 62, 2),
                lane("Open conga", 63, 3),  lane("Low conga", 64, 4),  lane("High timbale", 65, 5),
                lane("Low timbale", 66, 6), lane("High agogo", 67, 7), lane("Low agogo", 68, 8),
                lane("Cabasa", 69, 9),      lane("Maracas", 70, 10),   lane("Guiro", 73, 11),
                lane("Claves", 75, 12),     lane("Woodblock", 76, 13), lane("Cowbell", 56, 14),
                lane("Tambourine", 54, 15)};
    }
    return {};
}

const char* drumKitName(DrumKitPreset preset) {
    switch (preset) {
    case DrumKitPreset::Standard8:
        return "Standard 8";
    case DrumKitPreset::Gm16:
        return "16 GM-ish";
    case DrumKitPreset::Acoustic16:
        return "Acoustic 16";
    case DrumKitPreset::Machine16:
        return "Classic machine 16";
    case DrumKitPreset::Machine11:
        return "Dance machine 11";
    case DrumKitPreset::Pads16:
        return "Pads 36-51";
    case DrumKitPreset::Percussion16:
        return "Percussion 16";
    }
    return "";
}

const char* gmDrumName(int pitch) {
    static const char* const kNames[] = {
        "High Q",        "Slap",           "Scratch push",  "Scratch pull", "Sticks",         "Square click",
        "Click",         "Click bell",     "Kick 2",        "Kick",         "Side stick",     "Snare",
        "Clap",          "Snare 2",        "Low floor tom", "Closed hat",   "High floor tom", "Pedal hat",
        "Low tom",       "Open hat",       "Low-mid tom",   "High-mid tom", "Crash",          "High tom",
        "Ride",          "China",          "Ride bell",     "Tambourine",   "Splash",         "Cowbell",
        "Crash 2",       "Vibraslap",      "Ride 2",        "High bongo",   "Low bongo",      "Mute conga",
        "Open conga",    "Low conga",      "High timbale",  "Low timbale",  "High agogo",     "Low agogo",
        "Cabasa",        "Maracas",        "Short whistle", "Long whistle", "Short guiro",    "Long guiro",
        "Claves",        "High woodblock", "Low woodblock", "Mute cuica",   "Open cuica",     "Mute triangle",
        "Open triangle", "Shaker",         "Jingle bell",   "Bell tree",    "Castanets",      "Mute surdo",
        "Open surdo"};
    constexpr int kFirst = 27;
    static_assert(sizeof(kNames) / sizeof(kNames[0]) == 87 - kFirst + 1, "a name for every note from 27 to 87");
    int i = pitch - kFirst;
    return i >= 0 && i < int(sizeof(kNames) / sizeof(kNames[0])) ? kNames[i] : nullptr;
}

int laneOfPitch(const std::vector<DrumLane>& lanes, int pitch) {
    for (size_t i = 0; i < lanes.size(); i++)
        if (lanes[i].pitch == pitch)
            return int(i);
    return -1;
}

Tick laneLoopsEnd(const Clip& clip) { return std::max<Tick>(1, std::max(clip.length, clip.contentEnd())); }

namespace {

/// The length a lane that follows the clip has: the clip's loop, or the whole clip without one.
Tick followLength(const Clip& clip) {
    bool looping = clip.loopMode == LoopMode::Loop && clip.loopEnd > clip.loopStart;
    return looping ? clip.loopEnd - clip.loopStart : laneLoopsEnd(clip);
}

} // namespace

LaneRegion laneRegion(const DrumLane& lane, const Clip& clip) {
    bool looping = clip.loopMode == LoopMode::Loop && clip.loopEnd > clip.loopStart;
    Tick start = looping ? clip.loopStart : 0;
    return {start, lane.loopLength > 0 ? lane.loopLength : followLength(clip)};
}

bool hasOwnLoop(const DrumLane& lane, const Clip& clip) {
    return lane.loopLength > 0 && lane.loopLength != followLength(clip);
}

Tick laneCycle(const Clip& clip, const std::vector<DrumLane>& lanes) {
    if (clip.loopMode != LoopMode::Loop || clip.loopEnd <= clip.loopStart)
        return 0;
    // Engine time is a double, so the cycle stays where it counts ticks exactly. Real lane lengths never get near.
    constexpr Tick kMaxCycle = Tick(1) << 52;
    Tick cycle = clip.loopEnd - clip.loopStart;
    for (const DrumLane& l : lanes) {
        if (!hasOwnLoop(l, clip))
            continue;
        Tick step = l.loopLength / std::gcd(cycle, l.loopLength);
        cycle = step > kMaxCycle / cycle ? kMaxCycle : cycle * step;
    }
    return cycle;
}

std::vector<bool> euclid(int hits, int steps, int rotation) {
    std::vector<bool> out(size_t(std::max(steps, 0)), false);
    if (steps <= 0)
        return out;
    hits = std::clamp(hits, 0, steps);
    for (int i = 0; i < steps; i++) {
        int source = ((i - rotation) % steps + steps) % steps;
        out[size_t(i)] = (source * hits) % steps < hits;
    }
    return out;
}

namespace drums {

namespace {

bool inLane(const Note& n, int pitch, LaneRegion r) {
    return n.pitch == pitch && n.start >= r.start && n.start < r.start + r.length;
}

NoteList without(const NoteList& notes, int pitch, LaneRegion r) {
    NoteList out;
    for (const Note& n : notes)
        if (!inLane(n, pitch, r))
            out.push_back(n);
    return out;
}

Note stepNote(int pitch, Tick start, Tick length, float velocity, const IdSource& newId) {
    Note n;
    n.id = newId();
    n.pitch = int8_t(pitch);
    n.start = start;
    n.length = std::max<Tick>(1, length);
    n.velocity = std::clamp(velocity, 0.f, 1.f);
    return n;
}

NoteList sorted(NoteList notes) {
    std::sort(notes.begin(), notes.end(), noteOrder);
    return notes;
}

/// A small deterministic generator, so "randomize" with a seed repeats exactly.
struct Random {
    uint32_t state;
    explicit Random(uint32_t seed) : state(seed ? seed : 0x9E3779B9u) {}
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return float(state >> 8) / float(1u << 24);
    }
};

} // namespace

NoteList laneNotes(const NoteList& notes, int pitch, LaneRegion region) {
    NoteList out;
    for (const Note& n : notes)
        if (inLane(n, pitch, region))
            out.push_back(n);
    return out;
}

NoteList setStep(const NoteList& notes, int pitch, Tick stepStart, Tick stepLength, const float* velocity,
                 const IdSource& newId) {
    NoteList out = without(notes, pitch, {stepStart, stepLength});
    if (velocity)
        out.push_back(stepNote(pitch, stepStart, stepLength, *velocity, newId));
    return sorted(std::move(out));
}

NoteList setLoopPattern(const NoteList& notes, int pitch, Tick start, Tick stepLength, const std::vector<bool>& pattern,
                        float velocity, const IdSource& newId) {
    NoteList out = without(notes, pitch, {start, std::numeric_limits<Tick>::max() - start});
    for (size_t i = 0; i < pattern.size(); i++)
        if (pattern[i])
            out.push_back(stepNote(pitch, start + Tick(i) * stepLength, stepLength, velocity, newId));
    return sorted(std::move(out));
}

NoteList applyPattern(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength,
                      const std::vector<bool>& pattern, float velocity, const IdSource& newId) {
    NoteList out = without(notes, pitch, region);
    for (size_t i = 0; i < pattern.size(); i++) {
        Tick at = region.start + Tick(i) * stepLength;
        if (pattern[i] && at < region.start + region.length)
            out.push_back(stepNote(pitch, at, stepLength, velocity, newId));
    }
    return sorted(std::move(out));
}

NoteList rotate(const NoteList& notes, int pitch, LaneRegion region, Tick by) {
    NoteList out = notes;
    for (Note& n : out) {
        if (!inLane(n, pitch, region))
            continue;
        Tick rel = ((n.start - region.start + by) % region.length + region.length) % region.length;
        n.start = region.start + rel;
    }
    return sorted(std::move(out));
}

NoteList reverse(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength) {
    NoteList out = notes;
    for (Note& n : out) {
        if (!inLane(n, pitch, region))
            continue;
        Tick rel = n.start - region.start;
        n.start = region.start + std::max<Tick>(0, region.length - stepLength - rel);
    }
    return sorted(std::move(out));
}

NoteList randomize(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength, float density, float velLow,
                   float velHigh, uint32_t seed, const IdSource& newId) {
    NoteList out = without(notes, pitch, region);
    Random random(seed);
    Tick steps = region.steps(stepLength);
    for (Tick i = 0; i < steps; i++) {
        float on = random.next();
        float velocity = velLow + (velHigh - velLow) * random.next();
        if (on < density)
            out.push_back(stepNote(pitch, region.start + i * stepLength, stepLength, velocity, newId));
    }
    return sorted(std::move(out));
}

NoteList clear(const NoteList& notes, int pitch, LaneRegion region) { return without(notes, pitch, region); }

NoteList paste(const NoteList& notes, int pitch, LaneRegion region, const NoteList& copied, const IdSource& newId) {
    NoteList out = without(notes, pitch, region);
    for (Note n : copied) {
        if (n.start < 0 || n.start >= region.length)
            continue;
        n.id = newId();
        n.pitch = int8_t(pitch);
        n.start += region.start;
        out.push_back(n);
    }
    return sorted(std::move(out));
}

} // namespace drums
} // namespace tessera
