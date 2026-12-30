#include "DrumActions.hpp"

#include "../../model/Lengths.hpp"
#include "../../model/TrackColors.hpp"
#include "../../module/TesseraModule.hpp"
#include "../views/PianoRoll.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "ClipActions.hpp"

#include <cmath>

namespace tessera::drumActions {

namespace {

/// A copied lane: notes relative to the lane region's start.
edits::NoteList laneClipboard;

/// A lane's step lengths: the shortest to 1/2 from the one scale (Lengths.hpp), short to long. A lane saves its step
/// in whole ticks, so only the lengths that are whole ticks are offered: quintuplets are, septuplets (1/16 7:4 is
/// 137.14 ticks) are not, since their steps would drift off the beat.
const std::vector<lengths::Length>& laneRates() {
    static const std::vector<lengths::Length> list = [] {
        std::vector<lengths::Length> l;
        for (const lengths::Length& length : lengths::range(lengths::kShortest, "1/2")) {
            double t = lengths::ticks(length, TimeSig());
            if (std::fabs(t - std::round(t)) < 1e-9)
                l.push_back(length);
        }
        return l;
    }();
    return list;
}

/// A rate's length in ticks (a note value, so the time signature doesn't matter).
Tick rateTicks(const lengths::Length& l) { return Tick(std::llround(lengths::ticks(l, TimeSig()))); }
constexpr int kStepCounts[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 32};
constexpr float kGateLengths[] = {0, 10, 25, 50, 100, 250};

const Track* findTrack(EditorContext& ctx, TrackId id) {
    TesseraModule* m = ctx.module();
    return m ? m->song().findTrack(id) : nullptr;
}

const Clip* shownClip(EditorContext& ctx, const Track& t) {
    return ctx.module()->song().findClip(clipActions::shownClip(ctx, t));
}

std::string stepsText(const DrumLane& lane) {
    if (lane.loopLength <= 0)
        return "Clip";
    return std::to_string(std::max<Tick>(1, lane.loopLength / lane.stepLength));
}

} // namespace

void editLane(EditorContext& ctx, TrackId track, int lane, const std::function<void(DrumLane&)>& change,
              const std::string& name) {
    const Track* t = findTrack(ctx, track);
    if (!t || lane < 0 || lane >= int(t->drumLanes.size()))
        return;
    std::vector<DrumLane> lanes = t->drumLanes;
    change(lanes[size_t(lane)]);
    setLanes(ctx, track, std::move(lanes), name);
}

void setLanes(EditorContext& ctx, TrackId track, std::vector<DrumLane> lanes, const std::string& name) {
    TesseraModule* m = ctx.module();
    if (m)
        m->perform(setTrackField(m->song(), track, &Track::drumLanes, std::move(lanes), name));
}

void editPattern(EditorContext& ctx, TrackId track, int lane, const PatternEdit& edit, const std::string& name) {
    TesseraModule* m = ctx.module();
    const Track* t = findTrack(ctx, track);
    if (!t || lane < 0 || lane >= int(t->drumLanes.size()))
        return;
    const Clip* clip = shownClip(ctx, *t);
    if (!clip)
        return;
    const DrumLane& l = t->drumLanes[size_t(lane)];
    edits::NoteList after =
        edit(clip->notes, l.pitch, laneRegion(l, *clip), l.stepLength, [m] { return m->newId<NoteId>(); });
    m->perform(replaceNotes(name, clip->id, clip->notes, after));
}

void setLanePattern(EditorContext& ctx, TrackId track, int lane, const std::vector<bool>& pattern,
                    const std::string& name) {
    TesseraModule* m = ctx.module();
    const Track* t = findTrack(ctx, track);
    if (!m || !t || lane < 0 || lane >= int(t->drumLanes.size()) || pattern.empty())
        return;
    const Clip* clip = shownClip(ctx, *t);
    if (!clip)
        return;
    std::vector<DrumLane> lanes = t->drumLanes;
    DrumLane& l = lanes[size_t(lane)];
    l.loopLength = Tick(pattern.size()) * l.stepLength;
    Tick start = laneRegion(l, *clip).start;
    edits::NoteList after = drums::setLoopPattern(clip->notes, l.pitch, start, l.stepLength, pattern,
                                                  ctx.state().lastVelocity, [m] { return m->newId<NoteId>(); });
    auto command = std::make_unique<CompoundCommand>(name);
    command->add(setTrackField(m->song(), track, &Track::drumLanes, std::move(lanes), name));
    command->add(replaceNotes(name, clip->id, clip->notes, after));
    m->perform(std::move(command));
}

void audition(EditorContext& ctx, TrackId track, int lane) {
    const Track* t = findTrack(ctx, track);
    if (t && lane >= 0 && lane < int(t->drumLanes.size()))
        ctx.module()->audition(track, t->drumLanes[size_t(lane)].pitch, ctx.state().lastVelocity, true, 0.05f);
}

void addLane(EditorContext& ctx, TrackId track) {
    const Track* t = findTrack(ctx, track);
    if (!t || int(t->drumLanes.size()) >= kMaxDrumLanes)
        return;
    std::vector<DrumLane> lanes = t->drumLanes;
    DrumLane lane;
    lane.name = "Lane " + std::to_string(lanes.size() + 1);
    // The first note from 36 up, and the first output, that no lane uses yet.
    for (int pitch = 36; pitch < 128; pitch++)
        if (laneOfPitch(lanes, pitch) < 0) {
            lane.pitch = int8_t(pitch);
            break;
        }
    for (int out = 0; out < kMaxDrumLanes; out++)
        if (std::none_of(lanes.begin(), lanes.end(), [out](const DrumLane& l) { return l.outputIndex == out; })) {
            lane.outputIndex = out;
            break;
        }
    lanes.push_back(lane);
    setLanes(ctx, track, std::move(lanes), "Add drum lane");
}

void appendLaneMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track, int lane,
                    std::function<void()> startRename) {
    const Track* t = findTrack(ctx, track);
    if (!t || lane < 0 || lane >= int(t->drumLanes.size()))
        return;
    const DrumLane& l = t->drumLanes[size_t(lane)];
    const Clip* clip = shownClip(ctx, *t);
    EditorContext* c = &ctx;
    auto set = [c, track, lane](const std::string& name, std::function<void(DrumLane&)> change) {
        return [c, track, lane, name, change] { editLane(*c, track, lane, change, name); };
    };
    auto current = [c, track, lane]() -> const DrumLane* {
        const Track* tr = findTrack(*c, track);
        return tr && lane < int(tr->drumLanes.size()) ? &tr->drumLanes[size_t(lane)] : nullptr;
    };

    menu->addChild(menus::label(l.name + "  (" + pitchName(l.pitch) + ")"));
    menu->addChild(menus::item(icons::kRename, "Rename", "double-click", std::move(startRename)));
    menu->addChild(menus::submenu(icons::kColour, "Colour", "", [c, track, lane, current](rack::ui::Menu* sub) {
        const DrumLane* now = current();
        auto pick = [c, track, lane](uint32_t color) {
            editLane(*c, track, lane, [color](DrumLane& d) { d.color = color; }, "Change lane colour");
        };
        sub->addChild(menus::check("Track colour", "", [now] { return now && now->color == 0; }, [pick] { pick(0); }));
        sub->addChild(menus::separator());
        sub->addChild(menus::swatches([now](uint32_t color) { return now && now->color == color; }, pick));
    }));
    menu->addChild(menus::submenu(
        icons::kNotes, "Note", pitchName(l.pitch) + " (" + std::to_string(l.pitch) + ")",
        [c, track, lane, l](rack::ui::Menu* sub) {
            sub->addChild(menus::label("MIDI note number (0-127)"));
            sub->addChild(new MenuTextField(std::to_string(l.pitch), [c, track, lane](const std::string& text) {
                char* end = nullptr;
                long v = std::strtol(text.c_str(), &end, 10);
                if (end == text.c_str())
                    return;
                int8_t pitch = int8_t(std::clamp<long>(v, 0, 127));
                editLane(*c, track, lane, [pitch](DrumLane& d) { d.pitch = pitch; }, "Change lane note");
            }));
        }));
    menu->addChild(menus::submenu(icons::kOutput, "Output", std::to_string(l.outputIndex + 1),
                                  [set, current](rack::ui::Menu* sub) {
                                      for (int out = 0; out < kMaxDrumLanes; out++)
                                          sub->addChild(menus::check(
                                              std::to_string(out + 1) + (out < 8 ? "" : "  (poly only)"), "",
                                              [current, out] { return current() && current()->outputIndex == out; },
                                              set("Change lane output", [out](DrumLane& d) { d.outputIndex = out; })));
                                  }));

    menu->addChild(menus::separator());
    menu->addChild(menus::submenu(icons::kSteps, "Steps", stepsText(l), [set, current](rack::ui::Menu* sub) {
        sub->addChild(menus::check(
            "Follow the clip", "", [current] { return current() && current()->loopLength == 0; },
            set("Lane follows the clip", [](DrumLane& d) { d.loopLength = 0; })));
        for (int n : kStepCounts)
            sub->addChild(menus::check(
                std::to_string(n), "",
                [current, n] { return current() && current()->loopLength == Tick(n) * current()->stepLength; },
                set("Set lane steps", [n](DrumLane& d) { d.loopLength = Tick(n) * d.stepLength; })));
    }));
    std::string rate;
    for (const lengths::Length& r : laneRates())
        if (rateTicks(r) == l.stepLength)
            rate = r.name;
    menu->addChild(menus::submenu(icons::kTime, "Rate", rate, [set, current](rack::ui::Menu* sub) {
        for (const lengths::Length& length : laneRates()) {
            Tick r = rateTicks(length);
            sub->addChild(menus::check(
                length.name, "", [current, r] { return current() && current()->stepLength == r; },
                set("Set lane rate", [r](DrumLane& d) {
                    // Keep the step count when the lane has its own loop.
                    if (d.loopLength > 0)
                        d.loopLength = std::max<Tick>(1, d.loopLength / d.stepLength) * r;
                    d.stepLength = r;
                })));
        }
    }));
    menu->addChild(menus::submenu(icons::kMute, "Choke group", l.chokeGroup ? std::to_string(l.chokeGroup) : "None",
                                  [set, current](rack::ui::Menu* sub) {
                                      sub->addChild(menus::hint("Lanes in a group cut each other off"));
                                      for (int g = 0; g <= kMaxChokeGroups; g++)
                                          sub->addChild(menus::check(
                                              g ? std::to_string(g) : "None", "",
                                              [current, g] { return current() && current()->chokeGroup == g; },
                                              set("Set choke group", [g](DrumLane& d) { d.chokeGroup = g; })));
                                  }));
    char gate[16];
    snprintf(gate, sizeof(gate), "%g ms", double(l.gateLengthMs));
    const char* lengthLabel = l.gateFollowsNote ? "Note length" : l.gateLengthMs > 0 ? gate : "Trigger";
    menu->addChild(menus::submenu(icons::kLength, "Output length", lengthLabel, [set, current](rack::ui::Menu* sub) {
        sub->addChild(menus::check(
            "Note length", "the gate is high for the hit's own length",
            [current] { return current() && current()->gateFollowsNote; },
            set("Set lane output length", [](DrumLane& d) { d.gateFollowsNote = true; })));
        sub->addChild(menus::label("Fixed"));
        for (float ms : kGateLengths) {
            char text[24];
            snprintf(text, sizeof(text), "Gate %g ms", double(ms));
            sub->addChild(menus::check(
                ms == 0 ? "Trigger (1 ms)" : text, "",
                [current, ms] { return current() && !current()->gateFollowsNote && current()->gateLengthMs == ms; },
                set("Set lane output length", [ms](DrumLane& d) {
                    d.gateFollowsNote = false;
                    d.gateLengthMs = ms;
                })));
        }
    }));

    // Pattern tools
    menu->addChild(menus::separator());
    auto pattern = [c, track, lane](const std::string& name, PatternEdit edit) {
        return [c, track, lane, name, edit] { editPattern(*c, track, lane, edit, name); };
    };
    Tick steps = clip ? laneRegion(l, *clip).steps(l.stepLength) : 16;
    // Euclidean and Fill every make the lane as long as their pattern, so it repeats with no seam.
    menu->addChild(menus::submenu(icons::kSteps, "Euclidean", "", [c, track, lane, steps](rack::ui::Menu* sub) {
        sub->addChild(menus::hint("Hits spread evenly over the lane's steps"));
        for (int n : kStepCounts)
            sub->addChild(menus::submenu(
                std::to_string(n) + " steps", n == int(steps) ? "now" : "", [c, track, lane, n](rack::ui::Menu* hits) {
                    for (int k = 1; k <= n; k++)
                        hits->addChild(
                            menus::item(std::to_string(k) + (k == 1 ? " hit" : " hits"), "", [c, track, lane, n, k] {
                                setLanePattern(*c, track, lane, euclid(k, n),
                                               "Euclidean " + std::to_string(k) + "/" + std::to_string(n));
                            }));
                }));
    }));
    menu->addChild(
        menus::item(icons::kLeft, "Rotate left", "",
                    pattern("Rotate lane", [](const edits::NoteList& n, int pitch, LaneRegion r, Tick s,
                                              const edits::IdSource&) { return drums::rotate(n, pitch, r, -s); })));
    menu->addChild(
        menus::item(icons::kRight, "Rotate right", "",
                    pattern("Rotate lane", [](const edits::NoteList& n, int pitch, LaneRegion r, Tick s,
                                              const edits::IdSource&) { return drums::rotate(n, pitch, r, s); })));
    menu->addChild(
        menus::item(icons::kReverse, "Reverse", "",
                    pattern("Reverse lane", [](const edits::NoteList& n, int pitch, LaneRegion r, Tick s,
                                               const edits::IdSource&) { return drums::reverse(n, pitch, r, s); })));
    menu->addChild(menus::submenu(icons::kSteps, "Fill every", "", [c, track, lane](rack::ui::Menu* sub) {
        for (int every : {2, 3, 4, 5, 6, 8})
            sub->addChild(menus::item(std::to_string(every) + " steps", "", [c, track, lane, every] {
                std::vector<bool> p(size_t(every), false);
                p[0] = true;
                setLanePattern(*c, track, lane, p, "Fill every " + std::to_string(every) + " steps");
            }));
    }));
    menu->addChild(menus::submenu(icons::kDice, "Randomize", "", [pattern](rack::ui::Menu* sub) {
        for (int pct : {25, 50, 75})
            sub->addChild(menus::item(std::to_string(pct) + "% of steps", "",
                                      pattern("Randomize lane", [pct](const edits::NoteList& n, int pitch, LaneRegion r,
                                                                      Tick s, const edits::IdSource& id) {
                                          // A new pattern each time.
                                          uint32_t seed = uint32_t(rack::random::u32());
                                          return drums::randomize(n, pitch, r, s, float(pct) / 100.f, 0.5f, 1.f, seed,
                                                                  id);
                                      })));
    }));
    menu->addChild(
        menus::item(icons::kClear, "Clear", "",
                    pattern("Clear lane", [](const edits::NoteList& n, int pitch, LaneRegion r, Tick,
                                             const edits::IdSource&) { return drums::clear(n, pitch, r); })));
    menu->addChild(menus::item(icons::kCopy, "Copy lane", "", [c, track, lane] {
        const Track* tr = findTrack(*c, track);
        const Clip* cl = tr ? shownClip(*c, *tr) : nullptr;
        if (!cl || lane >= int(tr->drumLanes.size()))
            return;
        const DrumLane& d = tr->drumLanes[size_t(lane)];
        LaneRegion r = laneRegion(d, *cl);
        laneClipboard = drums::laneNotes(cl->notes, d.pitch, r);
        for (Note& n : laneClipboard)
            n.start -= r.start;
    }));
    menu->addChild(menus::item(
        icons::kPaste, "Paste lane", "",
        pattern("Paste lane", [](const edits::NoteList& n, int pitch, LaneRegion r, Tick,
                                 const edits::IdSource& id) { return drums::paste(n, pitch, r, laneClipboard, id); }),
        laneClipboard.empty()));

    menu->addChild(menus::separator());
    menu->addChild(menus::item(
        icons::kAdd, "Add lane", "", [c, track] { addLane(*c, track); }, int(t->drumLanes.size()) >= kMaxDrumLanes));
    menu->addChild(menus::item(icons::kDelete, "Delete lane", "", [c, track, lane] {
        const Track* tr = findTrack(*c, track);
        if (!tr || lane >= int(tr->drumLanes.size()))
            return;
        std::vector<DrumLane> lanes = tr->drumLanes;
        lanes.erase(lanes.begin() + lane);
        setLanes(*c, track, std::move(lanes), "Delete drum lane");
    }));
}

void appendHitOperators(rack::ui::Menu* menu, NoteTarget& hits) {
    edits::IdSet ids = hits.selectedIds();
    std::vector<Note> chosen;
    for (const Note& n : hits.committedNotes())
        if (ids.count(n.id))
            chosen.push_back(n);
    if (chosen.empty())
        return;
    NoteTarget* target = &hits;
    std::string what = chosen.size() == 1 ? "hit" : std::to_string(chosen.size()) + " hits";

    // One undo step that changes every selected hit.
    auto edit = [target, what](const std::string& verb, std::function<void(Note&)> change) {
        return [target, what, verb, change] {
            edits::IdSet sel = target->selectedIds();
            edits::NoteList before = target->committedNotes(), after = before;
            for (Note& n : after)
                if (sel.count(n.id))
                    change(n);
            target->commit(verb + " of " + what, before, after);
        };
    };
    // Checked when every selected hit has it.
    auto all = [chosen](std::function<bool(const Note&)> has) {
        return [chosen, has] { return std::all_of(chosen.begin(), chosen.end(), has); };
    };

    menu->addChild(menus::submenu(icons::kNoteValues, "Velocity", "", [=](rack::ui::Menu* sub) {
        for (int pct : {25, 50, 75, 100}) {
            float v = float(pct) / 100.f;
            sub->addChild(menus::check(std::to_string(pct) + "%", "",
                                       all([v](const Note& n) { return std::fabs(n.velocity - v) < 0.005f; }),
                                       edit("Set velocity", [v](Note& n) { n.velocity = v; })));
        }
    }));
    menu->addChild(menus::submenu(icons::kDice, "Chance", "", [=](rack::ui::Menu* sub) {
        for (int pct : {100, 75, 50, 25, 10}) {
            float v = float(pct) / 100.f;
            sub->addChild(menus::check(pct == 100 ? "Always plays" : std::to_string(pct) + "%", "",
                                       all([v](const Note& n) { return std::fabs(n.ops.chance - v) < 0.005f; }),
                                       edit("Set chance", [v](Note& n) { n.ops.chance = v; })));
        }
    }));
    menu->addChild(menus::submenu(icons::kLoop, "Repeats", "", [=](rack::ui::Menu* sub) {
        for (int count : {0, 2, 3, 4, 5, 6, 7, 8}) {
            sub->addChild(menus::check(count == 0 ? "Off" : std::to_string(count) + " hits", "",
                                       all([count](const Note& n) { return n.ops.repeats == count; }),
                                       edit("Set repeats", [count](Note& n) { n.ops.repeats = int8_t(count); })));
        }
    }));
    menu->addChild(menus::submenu(icons::kNext, "Only when…", "", [=](rack::ui::Menu* sub) {
        static const char* const kNames[] = {"Always",       "First pass", "Not first pass", "After played",
                                             "After silent", "Fill",       "Not fill"};
        for (int i = 0; i < 7; i++) {
            auto o = Occurrence(i);
            sub->addChild(menus::check(kNames[i], "", all([o](const Note& n) { return n.ops.occurrence == o; }),
                                       edit("Set when the hit plays", [o](Note& n) { n.ops.occurrence = o; })));
        }
    }));
    menu->addChild(menus::submenu("Every … passes", "", [=](rack::ui::Menu* sub) {
        sub->addChild(menus::check("Every pass", "", all([](const Note& n) { return n.ops.recurrenceLength <= 1; }),
                                   edit("Set the passes the hit plays on", [](Note& n) {
                                       n.ops.recurrenceLength = 1;
                                       n.ops.recurrenceMask = NoteOperators().recurrenceMask;
                                   })));
        for (int length : {2, 3, 4}) {
            for (int pass = 0; pass < length; pass++) {
                auto mask = uint16_t(1u << pass);
                sub->addChild(menus::check("Pass " + std::to_string(pass + 1) + " of " + std::to_string(length), "",
                                           all([length, mask](const Note& n) {
                                               return n.ops.recurrenceLength == length &&
                                                      (n.ops.recurrenceMask & ((1u << length) - 1)) == mask;
                                           }),
                                           edit("Set the passes the hit plays on", [length, mask](Note& n) {
                                               n.ops.recurrenceLength = uint8_t(length);
                                               n.ops.recurrenceMask = mask;
                                           })));
            }
        }
    }));
}

void appendKitMenu(rack::ui::Menu* menu, EditorContext& ctx, TrackId track) {
    const Track* t = findTrack(ctx, track);
    if (!t)
        return;
    EditorContext* c = &ctx;
    menu->addChild(menus::label("Drum kit"));
    for (DrumKitPreset preset : kDrumKits)
        menu->addChild(menus::item(std::string("Load ") + drumKitName(preset), "", [c, track, preset] {
            setLanes(*c, track, drumKit(preset), std::string("Load ") + drumKitName(preset));
        }));
    menu->addChild(menus::item(
        icons::kAdd, "Add lane", "", [c, track] { addLane(*c, track); }, int(t->drumLanes.size()) >= kMaxDrumLanes));
}

} // namespace tessera::drumActions
