#pragma once

#include "Clip.hpp"
#include "NoteEdits.hpp"
#include "Track.hpp"

#include <cstdint>
#include <vector>

/// Drum tracks (DESIGN.md §9): lane presets, where a lane's pattern lives in a clip, and the pattern tools of
/// the drum editor. Pure, so it is unit tested.
namespace tessera {

constexpr int kMaxChokeGroups = 8;

enum class DrumKitPreset { Standard8, Gm16, Acoustic16, Machine16, Machine11, Pads16, Percussion16 };
/// Every kit, in the order the Kit menu lists them.
constexpr DrumKitPreset kDrumKits[] = {DrumKitPreset::Standard8,   DrumKitPreset::Gm16,      DrumKitPreset::Acoustic16,
                                       DrumKitPreset::Machine16,   DrumKitPreset::Machine11, DrumKitPreset::Pads16,
                                       DrumKitPreset::Percussion16};
/// A kit's lanes. All of them sit on General MIDI drum notes, so a drum MIDI file or a sampler set up for General
/// MIDI plays the right sounds. The hats share choke group 1, so a closed hat cuts an open one.
std::vector<DrumLane> drumKit(DrumKitPreset preset);
const char* drumKitName(DrumKitPreset preset);
/// The General MIDI name of a drum note (with the GM2 extras 27-34 and 82-87), or nullptr outside them.
const char* gmDrumName(int pitch);

/// The lane a pitch plays, or -1.
int laneOfPitch(const std::vector<DrumLane>& lanes, int pitch);

/// Where a lane's steps live in a clip: from the loop start (the clip start when it doesn't loop), for the
/// lane's own loop length (polymeter) or else the clip's loop.
struct LaneRegion {
    Tick start;
    Tick length;
    Tick steps(Tick stepLength) const { return stepLength > 0 ? std::max<Tick>(1, length / stepLength) : 1; }
};
LaneRegion laneRegion(const DrumLane& lane, const Clip& clip);
/// True when the lane loops on its own length, apart from the clip (polymeter), whether or not the clip loops.
bool hasOwnLoop(const DrumLane& lane, const Clip& clip);
/// Where a clip that doesn't loop ends for its lanes with their own loop: its length, or its last note when that is
/// later. They repeat until there, so a short pattern fills the whole clip.
Tick laneLoopsEnd(const Clip& clip);
/// How long a looping clip plays before all its lanes line up again: the least common multiple of its loop and the
/// length of each lane with its own loop. That is the loop it plays, so every pass sounds the same. Just the loop
/// when no lane has its own length, and 0 when the clip doesn't loop.
Tick laneCycle(const Clip& clip, const std::vector<DrumLane>& lanes);

/// Euclidean rhythm: `hits` spread as evenly as possible over `steps`, turned right by `rotation`.
std::vector<bool> euclid(int hits, int steps, int rotation = 0);

/// Pattern tools. Each takes a clip's notes and returns the edited list (sorted); only the lane's notes
/// (its pitch) inside `region` are touched.
namespace drums {

using edits::IdSource;
using edits::NoteList;

/// The lane's notes in the region.
NoteList laneNotes(const NoteList& notes, int pitch, LaneRegion region);
/// Clears the step starting at `stepStart`; with `velocity`, puts a step-long note there.
NoteList setStep(const NoteList& notes, int pitch, Tick stepStart, Tick stepLength, const float* velocity,
                 const IdSource& newId);
/// Gives the lane a loop of exactly `pattern` (one entry per step) from `start`: every hit of the lane from `start`
/// on is cleared first, since the lane's loop repeats the pattern from there (Fill every, Euclidean).
NoteList setLoopPattern(const NoteList& notes, int pitch, Tick start, Tick stepLength, const std::vector<bool>& pattern,
                        float velocity, const IdSource& newId);
/// Replaces the lane with `pattern` (one entry per step).
NoteList applyPattern(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength,
                      const std::vector<bool>& pattern, float velocity, const IdSource& newId);
/// Turns the lane by `by` ticks, wrapping inside the region.
NoteList rotate(const NoteList& notes, int pitch, LaneRegion region, Tick by);
/// Plays the lane backwards, step for step.
NoteList reverse(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength);
/// Random steps: each step is on with probability `density`, with a velocity between `velLow` and `velHigh`.
/// The same seed always gives the same pattern.
NoteList randomize(const NoteList& notes, int pitch, LaneRegion region, Tick stepLength, float density, float velLow,
                   float velHigh, uint32_t seed, const IdSource& newId);
NoteList clear(const NoteList& notes, int pitch, LaneRegion region);
/// Puts `copied` (notes relative to 0, any pitch) into the lane, replacing what was there.
NoteList paste(const NoteList& notes, int pitch, LaneRegion region, const NoteList& copied, const IdSource& newId);

} // namespace drums
} // namespace tessera
