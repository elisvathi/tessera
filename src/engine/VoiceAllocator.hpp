#pragma once

#include "../model/Types.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>

namespace tessera {

/// The written note a voice plays and the one that note continues by a tie (NoteId values); 0 = none.
struct VoiceLine {
    uint64_t note = 0, continues = 0;
};

/// Assigns notes to a track's voices, as its allocation says (Rotate, Reuse, Reset or Channel), stealing the oldest note
/// when all voices are busy. A tied note takes over the voice of the note it continues, with no new gate. The voices
/// come in blocks, one per channel (a Playheads device gives each playhead channel its own, in playhead order), and a
/// note only ever takes a voice in its channel's block, so one busy channel can't cut another's notes. A track
/// without playheads has a single block. When a voice is reused while its gate is high (or was high only moments
/// ago), the gate is held low for a short gap first so downstream envelopes see a fresh rising edge.
///
/// Per sample, call order is: release / noteOn, read gate(), then advance().
class VoiceAllocator {
  public:
    struct Voice {
        bool held = false; // a note owns this voice
        int8_t pitch = 60;
        float velocity = 0;
        float releaseVelocity = 0;
        double endTick = 0;       // when the owning note releases, on the engine's clock (infinite while open)
        uint32_t id = 0;          // the note's chain ID, so an open note can be ended later; 0 = none
        uint64_t startOrder = 0;  // larger = newer
        double startTick = 0;     // when the owning note started, on the engine's clock
        bool tieable = false;     // a tied note may continue it (not once cut by a stop or a loop wrap)
        VoiceLine line;                // the written note it plays, for the ties after it
        int64_t gateFrom = 0;     // the sample from which the gate may rise
        int64_t lowSince = -kFar; // the first sample of the gate's current low stretch
    };

    /// A channel's voices: `size` of them from `start`. Part 0 takes the notes of channels with no block of their own.
    struct Block {
        uint8_t part;
        uint8_t start, size;
    };
    static constexpr int kMaxBlocks = 17;

    /// One block of `n` voices for every note.
    void setPolyphony(int n) {
        Block one{0, 0, uint8_t(std::clamp(n, 1, kMaxVoices))};
        setBlocks(&one, 1);
    }
    /// The voices, as blocks laid end to end (at most kMaxTrackVoices in all). When the layout changes, each
    /// channel's voices move to its new block with whatever they play, so no note is cut; a channel that is gone, or
    /// a block that shrank, lets its extra voices go. `moved` (when given) gets each old voice's new place, -1 for
    /// gone. Returns whether the layout changed.
    bool setBlocks(const Block* list, int count, std::array<int8_t, kMaxTrackVoices>* moved = nullptr) {
        count = std::clamp(count, 1, kMaxBlocks);
        std::array<Block, kMaxBlocks> next{};
        int total = 0;
        bool same = count == blockCount;
        for (int b = 0; b < count; b++) {
            Block block = list[b];
            block.start = uint8_t(std::min(total, kMaxTrackVoices - 1));
            block.size = uint8_t(std::clamp(int(block.size), 1, std::min(kMaxVoices, kMaxTrackVoices - block.start)));
            same =
                same && block.part == blocks[b].part && block.start == blocks[b].start && block.size == blocks[b].size;
            next[b] = block;
            total = block.start + block.size;
        }
        if (same)
            return false;
        std::array<Voice, kMaxTrackVoices> old = voices;
        std::array<int8_t, kMaxTrackVoices> place;
        place.fill(-1);
        for (Voice& voice : voices)
            voice = Voice();
        for (int ob = 0; ob < blockCount; ob++)
            for (int nb = 0; nb < count; nb++) {
                if (next[nb].part != blocks[ob].part)
                    continue;
                for (int i = 0; i < std::min(blocks[ob].size, next[nb].size); i++) {
                    place[blocks[ob].start + i] = int8_t(next[nb].start + i);
                    voices[next[nb].start + i] = old[blocks[ob].start + i];
                }
                break;
            }
        // Voices left with no place stop: their gates fall now.
        for (int v = 0; v < kMaxTrackVoices; v++)
            if (place[v] < 0 && gate(old[v]))
                changes++;
        // Each channel remembers how many voices it has needed, in its new block too.
        std::array<uint8_t, kMaxBlocks> nextPeaks{};
        for (int nb = 0; nb < count; nb++)
            for (int ob = 0; ob < blockCount; ob++)
                if (blocks[ob].part == next[nb].part)
                    nextPeaks[nb] = std::min(peaks[ob], next[nb].size);
        peaks = nextPeaks;
        blocks = next;
        blockCount = count;
        poly = total;
        nexts.fill(0);
        nextEnd = kNoEnd;
        nextRise = kNever;
        for (int v = 0; v < poly; v++) {
            if (voices[v].held)
                nextEnd = std::min(nextEnd, voices[v].endTick);
            if (voices[v].held && voices[v].gateFrom > now)
                nextRise = std::min(nextRise, voices[v].gateFrom);
        }
        changes++;
        if (moved)
            *moved = place;
        return true;
    }
    /// All the voices, over every block.
    int polyphony() const { return poly; }
    /// How many voices the notes of channel `part` play on.
    int sizeFor(uint8_t part) const { return blocks[blockFor(part)].size; }
    /// Whether voice `v` is one its channel has needed since play started (or its first): a playhead channel only
    /// sends those, so a one-note line sends one voice. Every voice of the shared block counts.
    bool used(int v) const {
        for (int b = 0; b < blockCount; b++)
            if (v >= blocks[b].start && v < blocks[b].start + blocks[b].size)
                return blocks[b].part == 0 || v - blocks[b].start < std::max<int>(1, peaks[b]);
        return false;
    }
    /// The blocks, in order, and how many voices each has needed: for walking every voice once.
    int blockTotal() const { return blockCount; }
    const Block& block(int b) const { return blocks[b]; }
    int usedIn(int b) const { return blocks[b].part == 0 ? blocks[b].size : std::max<int>(1, peaks[b]); }
    /// Forgets how many voices each channel has needed (the song stopped): each sends one again.
    void forgetUse() {
        peaks.fill(0);
        changes++;
    }

    void setRetriggerGap(int samples) { gap = std::max(1, samples); }
    /// Which voice new notes take (the track's Allocation).
    void setAllocation(VoiceAllocation a) { allocation = a; }
    /// Rotation starts again from each block's first voice (play started), so every play lands the same way.
    void restartRotation() { nexts.fill(0); }

    /// Returns the voice index used. `lowerLater`: under Reset, lower notes of its chord still to come, which
    /// each leave a free voice below it.
    int noteOn(int8_t pitch, float velocity, float releaseVelocity, double endTick, uint32_t id = 0, uint8_t part = 0,
               double startTick = 0, int lowerLater = 0, VoiceLine line = {}) {
        int b = blockFor(part);
        int v = pickVoice(b, pitch, lowerLater, part);
        Voice& voice = voices[v];
        if (gate(v)) {
            // Reused while sounding: the gate drops now and rises again after the gap.
            voice.lowSince = now;
            voice.gateFrom = now + gap;
        } else {
            // Low for less than the gap: it stays low for the rest of it.
            voice.gateFrom = std::max(now, voice.lowSince + gap);
        }
        voice.held = true;
        voice.pitch = pitch;
        voice.velocity = velocity;
        voice.releaseVelocity = releaseVelocity;
        voice.endTick = endTick;
        voice.id = id;
        voice.startOrder = ++order;
        voice.startTick = startTick;
        voice.line = line;
        voice.tieable = true;
        nexts[b] = (v - blocks[b].start + 1) % blocks[b].size;
        if (v - blocks[b].start + 1 > peaks[b]) {
            peaks[b] = uint8_t(v - blocks[b].start + 1);
            changes++;
        }
        nextEnd = std::min(nextEnd, endTick);
        if (voice.gateFrom > now)
            nextRise = std::min(nextRise, voice.gateFrom);
        changes++;
        return v;
    }

    /// The voice a tied note of channel `part` starting at `startTick` continues, or -1: in its block, a voice whose
    /// note started before it and still sounds at its start (or ended on this very sample), the nearest to
    /// `pitch`: its own, moved by its Note::tieStep. With a `line`, only voices of the note it continues count (or of
    /// one that continues it: a playhead going backwards), so a note whose partner isn't sounding never takes the
    /// voice of another note, such as a chord held under it.
    int continued(int pitch, uint8_t part, double startTick, double hair, VoiceLine line = {}) const {
        const Block& block = blocks[blockFor(part)];
        int best = -1;
        for (int v = block.start; v < block.start + block.size; v++) {
            const Voice& x = voices[v];
            bool sounding = x.held || (x.lowSince == now && now >= x.gateFrom);
            if (!x.tieable || !sounding || x.startTick >= startTick - hair || x.endTick < startTick - hair)
                continue;
            if (line.note && x.line.note != line.continues && x.line.continues != line.note)
                continue;
            if (best < 0 || std::abs(x.pitch - pitch) < std::abs(voices[best].pitch - pitch))
                best = v;
        }
        return best;
    }
    /// A tied note takes voice `v` over (see continued()): its gate stays high, the note is now this one.
    void takeOver(int v, int8_t pitch, float velocity, float releaseVelocity, double endTick, uint32_t id,
                  double startTick, VoiceLine line = {}) {
        Voice& voice = voices[v];
        if (!voice.held && voice.lowSince == now)
            voice.lowSince = -kFar; // it was released this sample, so its gate never went low
        voice.held = true;
        voice.pitch = pitch;
        voice.velocity = velocity;
        voice.releaseVelocity = releaseVelocity;
        voice.endTick = endTick;
        voice.id = id;
        voice.startOrder = ++order;
        voice.startTick = startTick;
        voice.line = line;
        nextEnd = std::min(nextEnd, endTick);
        changes++;
    }

    /// Releases every voice whose note ends before `tick`.
    void releaseEndedBefore(double tick) {
        // Called every sample: nothing to do until the earliest note end has passed.
        if (tick <= nextEnd)
            return;
        nextEnd = kNoEnd;
        for (int v = 0; v < poly; v++) {
            if (!voices[v].held)
                continue;
            if (voices[v].endTick < tick)
                release(v);
            else
                nextEnd = std::min(nextEnd, voices[v].endTick);
        }
    }

    void release(int v) {
        Voice& voice = voices[v];
        if (gate(voice))
            voice.lowSince = now;
        if (voice.held)
            changes++;
        voice.held = false;
    }

    /// Releases voice `v` so that no tied note continues it: a stop, a loop wrap or a clip switch ends the line.
    void cut(int v) {
        release(v);
        voices[v].tieable = false;
    }

    void releaseAll() {
        for (int v = 0; v < kMaxTrackVoices; v++)
            cut(v);
        nextEnd = kNoEnd;
    }

    /// Once per sample, after the gates were read.
    void advance() {
        now++;
        if (now < nextRise)
            return;
        // A gate held low for a retrigger gap rises now: the outputs change.
        changes++;
        nextRise = kNever;
        for (int v = 0; v < poly; v++)
            if (voices[v].held && voices[v].gateFrom > now)
                nextRise = std::min(nextRise, voices[v].gateFrom);
    }
    /// Counts `samples` advances at once, for a stretch the engine skipped because quietFor() said nothing rises.
    void skip(int64_t samples) { now += samples; }
    /// No delayed gate rises within the next `samples` advances.
    bool quietFor(int64_t samples) const { return nextRise > now + samples; }
    /// Counts every change to what the voices output, so unchanged outputs needn't be written again.
    uint64_t changeCount() const { return changes; }

    /// The held voice playing note `id`, or -1.
    int find(uint32_t id) const {
        for (int v = 0; v < poly; v++)
            if (voices[v].held && voices[v].id == id)
                return v;
        return -1;
    }

    bool gate(int v) const { return gate(voices[v]); }
    /// No held voice ends at or before this tick.
    double earliestEnd() const { return nextEnd; }
    /// Some held voice has an end tick (live notes held by a key have none).
    bool anyEnding() const { return nextEnd < kNoEnd; }
    bool anyGate() const {
        for (int v = 0; v < poly; v++)
            if (gate(v))
                return true;
        return false;
    }
    const Voice& voice(int v) const { return voices[v]; }

  private:
    bool gate(const Voice& voice) const { return voice.held && now >= voice.gateFrom; }

    /// The block a note of channel `part` plays in: its own, else the shared one (part 0), else the first.
    int blockFor(uint8_t part) const {
        int shared = 0;
        for (int b = 0; b < blockCount; b++) {
            if (blocks[b].part == part)
                return b;
            if (blocks[b].part == 0)
                shared = b;
        }
        return shared;
    }

    /// The voice in block `b` for a new note of `pitch`, by the allocation: Rotate takes the next free one after
    /// the last used (a playhead channel's first free one), Reuse the one that played this pitch last (else as Rotate), Reset the lowest free one past
    /// `skip` others, Channel the voice of note channel `part` in the shared block; when none is free, the oldest.
    int pickVoice(int b, int8_t pitch, int skip, uint8_t part) const {
        const Block& block = blocks[b];
        if (allocation == VoiceAllocation::Channel && part >= 1 && block.part == 0)
            return block.start + (part - 1) % block.size;
        if (allocation == VoiceAllocation::Reuse)
            for (int v = block.start; v < block.start + block.size; v++)
                if (voices[v].startOrder > 0 && voices[v].pitch == pitch)
                    return v;
        if (allocation == VoiceAllocation::Reset) {
            int lastFree = -1;
            for (int v = block.start; v < block.start + block.size; v++) {
                if (voices[v].held)
                    continue;
                if (skip-- <= 0)
                    return v;
                lastFree = v;
            }
            if (lastFree >= 0)
                return lastFree;
        } else {
            // A playhead channel takes its first free voice, so a line of single notes stays on one voice and sends
            // one channel.
            for (int i = 0; i < block.size; i++) {
                int v = block.start + (block.part ? i : (nexts[b] + i) % block.size);
                if (!voices[v].held)
                    return v;
            }
        }
        int oldest = block.start;
        for (int v = block.start + 1; v < block.start + block.size; v++)
            if (voices[v].startOrder < voices[oldest].startOrder)
                oldest = v;
        return oldest;
    }

    static constexpr int64_t kFar = int64_t(1) << 40;
    static constexpr double kNoEnd = 1e300;

    static constexpr int64_t kNever = INT64_MAX;
    // Read every sample, so they come first and share a cache line; the voices follow.
    int64_t now = 0;           // samples advanced
    int64_t nextRise = kNever; // the next sample a delayed gate rises
    uint64_t changes = 0;
    double nextEnd = kNoEnd; // no held voice ends before this
    int poly = 1;
    int gap = 48;
    uint64_t order = 0;
    VoiceAllocation allocation = VoiceAllocation::Rotate;
    std::array<Block, kMaxBlocks> blocks{{{0, 0, 1}}};
    std::array<uint8_t, kMaxBlocks> nexts{};
    std::array<uint8_t, kMaxBlocks> peaks{}; // per block: the most voices its notes have needed at once
    int blockCount = 1;
    std::array<Voice, kMaxTrackVoices> voices{};
};

} // namespace tessera
