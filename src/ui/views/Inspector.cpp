#include "Inspector.hpp"

#include "../../model/Arrangement.hpp"
#include "../../model/DeviceCommands.hpp"
#include "../../model/DeviceLookup.hpp"
#include "../../model/DeviceTypes.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/Sends.hpp"
#include "../../model/Ties.hpp"
#include "../../model/TrackColors.hpp"
#include "../../module/Registry.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/AudioActions.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/ClipAutomationActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/KeyActions.hpp"
#include "../editing/NextActionMenu.hpp"
#include "../editing/NoteTarget.hpp"
#include "../editing/SendActions.hpp"
#include "../editing/TrackActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Detent.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/MenuTextField.hpp"
#include "../widgets/Menus.hpp"
#include "AudioClipDraw.hpp"
#include "AutomationEditor.hpp"
#include "PianoRoll.hpp"
#include "TimelineDraw.hpp"

#include <cmath>
#include <functional>
#include <optional>

namespace tessera {

using fields::Field;
using fields::Operator;
using rack::math::Rect;
using rack::math::Vec;
using namespace theme::metrics;

namespace {

constexpr float kPad = 12;
constexpr float kGap = 6; // under a section's last row
constexpr float kPassHeight = 18;
constexpr float kChartHeight = 46;
constexpr float kSwitchW = 28, kSwitchH = 16;
constexpr double kSpreadPx = 80; // dragging Spread this far doubles (or halves) the distance from the mean
constexpr double kChaosPx = 200; // dragging Chaos this far scatters by the field's whole range

std::string bars(Tick ticks, TimeSig ts) {
    char buf[32];
    double b = double(ticks) / double(ticksPerBar(ts));
    if (std::fabs(b - std::round(b)) < 1e-9)
        snprintf(buf, sizeof(buf), "%d bar%s", int(std::round(b)), std::round(b) == 1 ? "" : "s");
    else
        snprintf(buf, sizeof(buf), "%.2f bars", b);
    return buf;
}

// When a note plays, in the model's order; Always is "no condition".
const char* const kOccurrences[] = {"Always",       "First pass", "Not first", "After played",
                                    "After silent", "Fill",       "Not fill"};

/// "Centre", "30% left".
std::string panText(float pan) {
    if (std::fabs(pan) < 0.005f)
        return "Centre";
    char text[24];
    snprintf(text, sizeof text, "%.0f%% %s", double(std::fabs(pan) * 100), pan < 0 ? "left" : "right");
    return text;
}

/// The level at a fader position, exactly 0 dB at the detent.
float dbAt(float pos) { return std::fabs(pos - faderPosOfDb(0)) < 1e-4f ? 0.f : faderDbOfPos(pos); }

/// Fields on a fixed scale get a chart with several notes; start and length have no scale to chart against.
bool chartable(Field f) {
    const fields::Info& info = fields::info(f);
    return info.max - info.min <= 1000;
}

/// Dragging a field, sideways or up and down: all values move together.
class FieldDrag : public DragGesture {
  public:
    FieldDrag(NoteTarget& editor, Field field, Vec press, TimeSig ts)
        : editor(editor), field(field), press(press), ts(ts), before(editor.committedNotes()),
          ids(editor.selectedIds()) {}
    void update(Vec pos, Modifiers mods) override {
        double moved = (pos.x - press.x) + (press.y - pos.y);
        const fields::Info& info = fields::info(field);
        double delta = moved * info.step * (mods.shift ? 0.1 : 1);
        if (info.integer)
            delta = std::round(delta);
        result = fields::offset(before, ids, field, delta);
        editor.setPreview(result);
    }
    void commit() override {
        editor.clearPreview();
        if (!result.empty() && !(result == before))
            editor.commit("Set " + fields::lowerName(field) + " of " + countNotes(ids.size()), before, result);
    }
    void cancel() override { editor.clearPreview(); }
    std::string readout() const override {
        auto [lo, hi] = fields::range(result.empty() ? before : result, ids, field);
        std::string text = fields::format(field, lo, ts);
        if (hi != lo)
            text += " – " + fields::format(field, hi, ts);
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    NoteTarget& editor;
    Field field;
    Vec press;
    TimeSig ts;
    edits::NoteList before, result;
    edits::IdSet ids;
};

/// Drags a level bar sideways: heard at once, one undo step on release. Shift or Ctrl/Cmd for fine, Alt skips the
/// detent.
class BarDrag : public DragGesture {
  public:
    struct Spec {
        std::string key;
        float start = 0;  // 0..1
        float detent = 0; // where it holds: 0 dB, or the centre
        float width = 1;
        std::function<std::string(float)> text;
        std::function<void(float)> preview, commit;
        std::function<void()> cancel;
    };
    BarDrag(Inspector::HeldBar& held, Spec spec, Vec press)
        : held(held), spec(std::move(spec)), press(press), now(this->spec.start) {}
    ~BarDrag() override { held = {}; }
    void update(Vec pos, Modifiers mods) override {
        float scale = mods.shift || mods.ctrl ? 0.1f : 1.f;
        now = std::clamp(spec.start + (pos.x - press.x) / spec.width * scale, 0.f, 1.f);
        if (!mods.alt && catches(now, spec.detent, spec.width, scale))
            now = spec.detent;
        held = {spec.key, now, spec.text(now)};
        spec.preview(now);
    }
    void commit() override {
        if (now != spec.start)
            spec.commit(now);
        else
            spec.cancel();
    }
    void cancel() override { spec.cancel(); }
    std::string readout() const override { return spec.text(now); }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    Inspector::HeldBar& held;
    Spec spec;
    Vec press;
    float now = 0;
};

/// Whether an item can be dragged.
bool drags(const Inspector::Item& item) {
    using Kind = Inspector::Item::Kind;
    return item.kind == Kind::Field || item.kind == Kind::Mean || item.kind == Kind::Spread ||
           item.kind == Kind::Chaos || item.drag;
}

/// The small arrow of a list or a section.
void drawCaret(NVGcontext* vg, float x, float y, bool down, NVGcolor color) {
    nvgBeginPath(vg);
    nvgMoveTo(vg, x - (down ? 3 : 1.5f), y - (down ? 1.5f : 3));
    nvgLineTo(vg, x + (down ? 0 : 1.5f), y + (down ? 1.5f : 0));
    nvgLineTo(vg, x + (down ? 3 : -1.5f), y + (down ? -1.5f : 3));
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.3f);
    nvgStroke(vg);
}

} // namespace

/// Spread or Chaos in a chart, dragged sideways (a histogram). The control springs back when
/// released: it is a tool applied to the notes, not a setting of theirs.
class ChartDrag : public DragGesture {
  public:
    ChartDrag(Inspector& inspector, NoteTarget& editor, Inspector::Item::Kind kind, Field field, Vec press)
        : inspector(inspector), editor(editor), kind(kind), field(field), press(press), before(editor.committedNotes()),
          ids(editor.selectedIds()), seed(rack::random::u32()) {
        inspector.dragging = kind;
    }
    ~ChartDrag() override {
        inspector.dragging = Inspector::Item::Kind::Field;
        inspector.dragText.clear();
    }
    void update(Vec pos, Modifiers mods) override {
        double moved = ((pos.x - press.x) + (press.y - pos.y)) * (mods.shift ? 0.25 : 1);
        char text[32];
        if (kind == Inspector::Item::Kind::Spread) {
            double factor = std::pow(2.0, moved / kSpreadPx);
            result = fields::spreadAroundMean(before, ids, field, factor);
            snprintf(text, sizeof(text), "%.0f%%", factor * 100);
        } else {
            double amount = std::clamp(moved / kChaosPx, 0.0, 1.0);
            result = fields::chaos(before, ids, field, amount, seed);
            snprintf(text, sizeof(text), "%.0f%%", amount * 100);
        }
        inspector.dragText = text;
        editor.setPreview(result);
    }
    void commit() override {
        editor.clearPreview();
        if (result.empty() || result == before)
            return;
        std::string verb = kind == Inspector::Item::Kind::Spread ? "Spread " : "Scatter ";
        editor.commit(verb + fields::lowerName(field) + " of " + countNotes(ids.size()), before, result);
    }
    void cancel() override { editor.clearPreview(); }
    std::string readout() const override {
        return (kind == Inspector::Item::Kind::Spread ? "Spread " : "Chaos ") + inspector.dragText;
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    Inspector& inspector;
    NoteTarget& editor;
    Inspector::Item::Kind kind;
    Field field;
    Vec press;
    edits::NoteList before, result;
    edits::IdSet ids;
    uint32_t seed; // one scatter per drag: dragging further moves the same notes further
};

// ---- Layout -------------------------------------------------------------------------------------------------

float Inspector::top() const { return kInspectorTabs; }

float Inspector::controlLeft() const { return kPad + kInspectorLabel; }

float Inspector::maxScroll() const { return std::max(0.f, contentHeight - (box.size.y - top())); }

const Track* Inspector::selectedTrack() const {
    return ctx.module() ? ctx.module()->song().findTrack(ctx.state().selectedTrack) : nullptr;
}

void Inspector::layout() {
    items.clear();
    contentHeight = 0;
    if (!ctx.module())
        return;
    layoutTabs();
    y = 0;
    const Song& song = ctx.module()->song();
    const Track* track = selectedTrack();
    const Clip* clip = track ? song.findClip(clipActions::shownClip(ctx, *track)) : nullptr;
    switch (ctx.state().inspector.tab()) {
    case InspectorTab::Note:
        layoutNote();
        break;
    case InspectorTab::Clip:
        if (clip) {
            layoutClip(*track, *clip);
        } else if (track) {
            header("No clip", track->name, 0, nullptr);
            if (track->type != TrackType::Audio) {
                EditorContext* c = &ctx;
                button("Create clip", [c, id = track->id] { clipActions::createWherePlayed(*c, id); });
            }
        }
        break;
    case InspectorTab::Track:
        if (track)
            layoutTrack(*track);
        break;
    }
    if (!track)
        words("No track selected");
    contentHeight = y + kPad;
}

void Inspector::layoutTabs() {
    static const struct {
        const char* icon;
        const char* name;
    } tabs[] = {{icons::kNoteBlocks, "Note"}, {icons::kClips, "Clip"}, {icons::kLanes, "Track"}};
    float w = (box.size.x - 2 * 8 - 2 * 4) / 3;
    for (int i = 0; i < 3; i++) {
        Item t;
        t.kind = Item::Kind::Tab;
        t.rect = t.hit = Rect(8 + i * (w + 4), 6, w, kInspectorTabs - 12);
        t.index = i;
        t.icon = tabs[i].icon;
        t.label = tabs[i].name;
        t.enabled = i != int(InspectorTab::Note) || !selected.empty();
        if (t.enabled)
            t.click = [this, i] { ctx.state().inspector.show(InspectorTab(i)); };
        items.push_back(std::move(t));
    }
    fixedItems = items.size();
}

void Inspector::header(const std::string& name, const std::string& where, uint32_t color,
                       std::function<void()> rename) {
    Item h;
    h.kind = Item::Kind::Header;
    h.rect = Rect(0, y, box.size.x, kInspectorHeader);
    h.hit = Rect(kPad - 4, y + 3, box.size.x - 2 * kPad + 8, 22);
    h.label = name;
    h.value = where;
    h.color = color;
    h.click = std::move(rename);
    items.push_back(std::move(h));
    y += kInspectorHeader;
}

bool Inspector::section(const char* icon, const std::string& title, bool openByDefault) {
    InspectorFocus& focus = ctx.state().inspector;
    bool open = focus.sectionOpen(title, openByDefault);
    Item s;
    s.kind = Item::Kind::Section;
    s.rect = s.hit = Rect(0, y, box.size.x, kInspectorSection);
    s.icon = icon;
    s.label = title;
    s.amount = open;
    s.click = [&focus, title, open] { focus.setSection(title, !open); };
    items.push_back(std::move(s));
    y += kInspectorSection;
    return open;
}

void Inspector::endSection() { y += kGap; }

Inspector::Item& Inspector::add(Item::Kind kind, const std::string& label, const std::string& value,
                                std::function<void()> click) {
    Item i;
    i.kind = kind;
    float x = controlLeft();
    i.rect = Rect(x, y + (kInspectorRow - kInspectorControl) / 2, box.size.x - kPad - x, kInspectorControl);
    i.hit = Rect(kPad, y, box.size.x - 2 * kPad, kInspectorRow);
    i.label = label;
    i.value = value;
    i.click = std::move(click);
    items.push_back(std::move(i));
    y += kInspectorRow;
    return items.back();
}

void Inspector::toggle(const std::string& label, float on, std::function<void()> click) {
    Item& i = add(Item::Kind::Switch, label, "", std::move(click));
    i.amount = on;
}

void Inspector::button(const std::string& text, std::function<void()> click) {
    Item& i = add(Item::Kind::Button, "", text, std::move(click));
    i.rect = Rect(kPad, i.rect.pos.y, box.size.x - 2 * kPad, i.rect.size.y);
}

void Inspector::words(const std::string& text) {
    if (text.empty())
        return;
    draw::TextStyle s{theme::fonts::ui(), kTextUi, theme::colors().text1, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
    float width = std::max(20.f, box.size.x - 2 * kPad);
    // Words don't break where the measure does, so leave some room.
    float lines = std::max(1.f, std::ceil(draw::textWidth(APP->window->vg, s, text) / width + 0.15f));
    Item i;
    i.kind = Item::Kind::Words;
    i.rect = Rect(kPad, y + 3, width, lines * kTextUi * 1.3f);
    i.label = text;
    y += i.rect.size.y + 8;
    items.push_back(std::move(i));
}

// ---- The Note tab

size_t Inspector::countOn(Operator op) {
    size_t n = 0;
    for (const Note& note : editor->notes())
        if (selected.count(note.id) && fields::isOn(note, op))
            n++;
    return n;
}

void Inspector::field(Field f, float beside) {
    Item& i = add(Item::Kind::Field, fieldLabel(f), "");
    i.field = f;
    i.rect.size.x -= beside;
    i.hit.size.x -= beside;
    if (selected.size() < 2 || !chartable(f) || !chartOpen || chartField != f)
        return;
    float w = box.size.x - 2 * kPad;
    auto part = [&](Item::Kind kind, Rect r) {
        Item c;
        c.kind = kind;
        c.field = f;
        c.rect = c.hit = r;
        items.push_back(std::move(c));
    };
    part(Item::Kind::Chart, Rect(kPad, y + 2, w, kChartHeight));
    y += kChartHeight + 6;
    float cw = (w - 8) / 3;
    part(Item::Kind::Mean, Rect(kPad, y, cw, kInspectorControl));
    part(Item::Kind::Spread, Rect(kPad + cw + 4, y, cw, kInspectorControl));
    part(Item::Kind::Chaos, Rect(kPad + 2 * (cw + 4), y, cw, kInspectorControl));
    y += kInspectorControl + 6;
}

void Inspector::layoutNote() {
    const Clip* clip = editor ? editor->clip() : nullptr;
    const Track* track = selectedTrack();
    if (selected.empty() || !clip)
        return;
    // A transform preview can replace the selected notes (arpeggiate); then there is nothing to show yet.
    const Note* first = nullptr;
    size_t tied = 0;
    Occurrence occurrence = Occurrence::Always;
    bool mixedOccurrence = false;
    for (const Note& n : editor->notes()) {
        if (!selected.count(n.id))
            continue;
        if (!first) {
            first = &n;
            occurrence = n.ops.occurrence;
        }
        mixedOccurrence = mixedOccurrence || n.ops.occurrence != occurrence;
        tied += n.tied;
    }
    if (!first)
        return;
    std::string clipName = clip->name.empty() ? "Clip" : clip->name;
    size_t count = selected.size();
    std::string name = count == 1 ? pitchName(first->pitch) : countNotes(count);
    if (count == 1 && drumTrack() && track)
        for (const DrumLane& lane : track->drumLanes)
            if (lane.pitch == first->pitch && !lane.name.empty())
                name = lane.name;
    header(name, clipName, track ? clip->shownColor(track->color) : 0, nullptr);

    bool drum = drumTrack();
    if (section(icons::kPosition, "Position")) {
        field(Field::Start);
        field(Field::Length);
        if (!drum) {
            // The tie switch, and the glide of the tied notes (docs/design/TIES_VOICES.md).
            toggle("Tie to the note before", tied == 0 ? 0.f : tied == count ? 1.f : 0.5f, [this] { toggleTie(); });
            if (tied > 0) {
                field(Field::GlideBefore);
                field(Field::GlideAfter);
            }
        }
        endSection();
    }
    if (section(icons::kVolume, "Sound")) {
        field(Field::Pitch);
        field(Field::Velocity);
        if (drum) {
            // Drum hits also take a pitch, timbre and pressure each (the Drum Out's PITCH, TIMBRE and PRESS jacks).
            field(Field::Bend);
            field(Field::Timbre);
            field(Field::Pressure);
            // The note curve on show in the lower pane gets a row too, so eight curves never mean eight more rows.
            int slot = ctx.state().lowerLane == 0 ? curveSlotOf(ctx.state().noteLane) : -1;
            if (track && slot >= 0 && findNoteCurve(*track, slot))
                field(fields::curveField(slot));
        }
        field(Field::Release);
        field(Field::Micro);
        field(Field::Channel);
        endSection();
    }
    if (section(icons::kDice, "Conditions")) {
        auto state = [&](Operator op) {
            size_t on = countOn(op);
            return on == 0 ? 0.f : on == count ? 1.f : 0.5f;
        };
        // An operator's main value and its switch share a row.
        auto valueRow = [&](Operator op, Field f) {
            if (state(op) == 0) {
                toggle(fields::operatorName(op), 0, [this, op] { toggleOperator(op); });
                return;
            }
            float rowTop = y;
            field(f, kSwitchW + 8);
            float after = y;
            y = rowTop;
            Item& s = add(Item::Kind::Switch, "", "", [this, op] { toggleOperator(op); });
            s.amount = state(op);
            s.hit = Rect(box.size.x - kPad - kSwitchW - 4, rowTop, kSwitchW + 4, kInspectorRow);
            y = after;
        };
        valueRow(Operator::Chance, Field::Chance);
        valueRow(Operator::Repeats, Field::Repeats);
        if (state(Operator::Repeats) > 0)
            for (Field f : {Field::RepeatCurve, Field::RepeatVelocityEnd, Field::RepeatGate})
                field(f);
        add(Item::Kind::Pick, "Play", mixedOccurrence ? "Mixed" : kOccurrences[int(occurrence)],
            [this] { openOccurrenceMenu(); });
        toggle(fields::operatorName(Operator::Recurrence), state(Operator::Recurrence),
               [this] { toggleOperator(Operator::Recurrence); });
        if (state(Operator::Recurrence) > 0) {
            float cw = (box.size.x - 2 * kPad - 15 * 2) / 16;
            for (int p = 0; p < 16; p++) {
                Item i;
                i.kind = Item::Kind::Pass;
                i.index = p;
                i.rect = i.hit = Rect(kPad + p * (cw + 2), y + 2, cw, kPassHeight);
                items.push_back(std::move(i));
            }
            y += kPassHeight + 6;
            words("Click: play or skip. Right-click: end the cycle here");
        }
        endSection();
    }
    // Motion (docs/design/PLAYHEADS.md §6): which Motion device the notes move with; its knobs are on its card.
    if (section(icons::kMotion, "Motion")) {
        bool mixed = false;
        DeviceId id = sharedMotion(&mixed);
        const Device* d = id.valid() ? findDevice(ctx.module()->song(), id) : nullptr;
        Item& i = add(Item::Kind::Pick, "Device", d ? d->name : mixed ? "Mixed" : "None", [this] { openMotionMenu(); });
        i.color = d ? d->color : 0;
        endSection();
    }
}

// ---- The Clip tab

void Inspector::layoutClip(const Track& track, const Clip& clip) {
    TesseraModule* m = ctx.module();
    EditorContext* c = &ctx;
    const Song& song = m->song();
    ClipId id = clip.id;
    int slot = clipActions::slotOf(track, id);
    // A copy selected on the timeline is what the user works on, even when the clip also sits in a slot.
    const ArrangerClip* placed = placedCopy(track, clip);
    std::string where = "Timeline";
    if (slot >= 0 && !placed) {
        const Scene* scene = slot < int(song.scenes.size()) ? &song.scenes[size_t(slot)] : nullptr;
        where = scene && !scene->name.empty() ? scene->name : "Scene " + std::to_string(slot + 1);
    }
    header(clip.name.empty() ? "Untitled" : clip.name, track.name + " \u00b7 " + where,
           clip.ownColor ? clip.ownColor : track.color, [c, id] { clipActions::startRename(*c, id); });

    if (section(icons::kEdit, "Content")) {
        if (clip.isAudio())
            add(Item::Kind::Fact, "Length", bars(clip.length, song.timeSig));
        else
            add(Item::Kind::Pick, "Length", bars(clipActions::shownLength(song, clip), song.timeSig),
                [c, id] { clipActions::openLengthMenu(*c, id); });
        if (track.type == TrackType::Instrument)
            add(Item::Kind::Pick, "Key",
                clip.scaleOverride ? keyActions::keyLabel(song, *clip.scaleOverride)
                                   : "Song (" + keyActions::keyLabel(song, song.scale) + ")",
                [c, id] { keyActions::openKeyPicker(*c, id); });
        if (int uses = song.clipUses(id); uses > 1)
            add(Item::Kind::Fact, "Linked copies", std::to_string(uses));
        endSection();
    }
    if (clip.isAudio())
        layoutAudio(clip);

    if (section(icons::kLoop, "Playback")) {
        bool loops = clip.loopMode == LoopMode::Loop;
        ClipSpan span = clipSpan(clip, track.type == TrackType::Drum ? &track.drumLanes : nullptr);
        toggle("Loop", loops, [c, id, loops] { clipActions::setLoop(*c, id, !loops); });
        if (!clip.isAudio() && activePlayheads(track, &clip))
            items.back().value = "Set by playheads";
        else if (!clip.isAudio() && loops && span.looping)
            items.back().value = timeline::positionText(double(span.start), song.timeSig) + " – " +
                                 timeline::positionText(double(span.end), song.timeSig);
        if (slot >= 0)
            add(Item::Kind::Pick, "Quantize",
                clip.launchQuantize ? clipActions::quantizeLabel(*clip.launchQuantize)
                                    : "Song (" + clipActions::quantizeLabel(song.launchQuantize) + ")",
                [c, id] {
                    rack::ui::Menu* menu = menus::open();
                    menu->addChild(menus::label("Launch quantize"));
                    clipActions::appendClipQuantizeItems(menu, *c, id);
                });
        if (slot >= 0)
            layoutNextAction(track, clip);
        if (!clip.isAudio()) {
            // The clip's dice for its notes' chance (docs/DECISIONS.md §163): the dice and the [17 | New] switch.
            float rowTop = y;
            float x = controlLeft();
            const struct {
                draw::DicePart part;
                float width, gap;
            } pieces[] = {{draw::DicePart::Roll, 22, 4}, {draw::DicePart::Fixed, 36, 0}, {draw::DicePart::New, 40, 0}};
            for (const auto& piece : pieces) {
                y = rowTop;
                int32_t number = variationNumber(clip.variation);
                draw::DicePart part = piece.part;
                Item& i =
                    add(Item::Kind::Dice, part == draw::DicePart::Roll ? "Chance" : "", "", [c, id, number, part] {
                        TesseraModule* mod = c->module();
                        int32_t next = part == draw::DicePart::New ? -number
                                       : part == draw::DicePart::Fixed
                                           ? number
                                           : int32_t(1 + (rack::random::u32() % uint32_t(kMaxVariation)));
                        std::string name =
                            next < 0 ? "Chance: new every play" : "Chance: variation " + std::to_string(next);
                        if (CommandPtr command = setClipField(mod->song(), id, &Clip::variation, next, name))
                            mod->perform(std::move(command));
                    });
                i.index = int(part);
                i.variation = clip.variation;
                i.color = track.color;
                i.rect = i.hit = Rect(x, i.rect.pos.y, piece.width, i.rect.size.y);
                x += piece.width + piece.gap;
            }
        }
        endSection();
    }
    if (placed)
        layoutPlacement(track, clip, *placed);
    if (slot >= 0 && !clip.isAudio() && section(icons::kAutomation, "Automation")) {
        for (const ClipControl& control : clipAutomation::controls(ctx, track.id, id))
            if (control.curved)
                add(Item::Kind::Edit, control.like.name, "Edit curve", [c, trackId = track.id, id, control] {
                    clipActions::select(*c, trackId, id);
                    clipAutomation::showControl(*c, control);
                });
        button("Add automation", [c, trackId = track.id, id] {
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label("Automation"));
            clipActions::appendAutomationItems(menu, *c, trackId, id);
        });
        endSection();
    }
    if (!clip.isAudio() && section(icons::kDevices, "Devices", false)) {
        add(Item::Kind::Pick, "Play through", clip.usesOwnChain() ? "Its own" : "Track's", [c, id] {
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label("Devices"));
            clipActions::appendDevicesItems(menu, *c, {id});
        });
        endSection();
    }
}

void Inspector::layoutAudio(const Clip& clip) {
    TesseraModule* m = ctx.module();
    EditorContext* c = &ctx;
    ClipId id = clip.id;
    const AudioContent& a = *clip.audio;
    static const char* const kFollow[] = {"Stretch", "Repitch", "Off"};
    static const char* const kSound[] = {"Drums", "Melody", "Voice", "Full mix"};
    using Append = void (*)(rack::ui::Menu*, EditorContext&, ClipId);
    auto pick = [&](const char* label, const std::string& value, Append append) {
        add(Item::Kind::Pick, label, value, [c, id, label, append] {
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label(label));
            append(menu, *c, id);
        });
    };
    if (section(icons::kAudio, "Audio")) {
        char tempo[32];
        snprintf(tempo, sizeof tempo, "%.4g BPM", a.sourceTempo);
        pick("Tempo", tempo, audioActions::appendTempoItems);
        pick("Follow", kFollow[int(a.follow)], audioActions::appendFollowItems);
        pick("Sound", kSound[int(a.sound)], audioActions::appendSoundItems);
        // Only a Stretch clip keeps its own pitch: Repitch and Off clips change pitch with their speed.
        if (a.follow == TempoFollow::Stretch)
            pick("Pitch", audioDraw::pitchText(a), audioActions::appendPitchItems);
        pick("Gain", audioDraw::dbText(a.gainDb), audioActions::appendGainItems);
        add(Item::Kind::Pick, "Reverse", regions::playsBackwards(a) ? "On" : "Off",
            [c, id] { audioActions::appendAudioClipMenu(menus::open(), *c, id); });
        endSection();
    }
    audioDraw::ClipState state = audioDraw::stateOf(*m, clip);
    if (section(icons::kFile, "File")) {
        if (const AudioSource* src = state.source) {
            char file[96];
            snprintf(file, sizeof file, "%.1f s, %.1f kHz, %s", src->seconds(), src->sampleRate / 1000,
                     src->channels == 1 ? "mono" : "stereo");
            add(Item::Kind::Fact, "Name", src->name);
            words(file);
            if (src->fileChannels > src->channels)
                words(std::to_string(src->fileChannels) + " channels mixed down to " + std::to_string(src->channels));
        }
        std::string st = audioDraw::rendering(state) ? audioDraw::renderingText(state) : audioDraw::stateText(state);
        words(st == "!" ? "Couldn't make the stretched version" : st);
        endSection();
    }
}

void Inspector::layoutNextAction(const Track& track, const Clip& clip) {
    EditorContext* c = &ctx;
    const NextActionSettings& n = clip.next;
    using Part = nextActionMenu::Part;
    auto pick = [&](const char* label, const std::string& value, Part part) {
        add(Item::Kind::Pick, label, value, [c, id = clip.id, part] {
            if (c->module()->song().findClip(id))
                nextActionMenu::appendItems(menus::open(), *c, id, part);
        });
    };
    pick("Next action", nextActionMenu::label(n.action), Part::Do);
    if (n.action == NextAction::None && n.chance >= 100)
        return;
    pick("After", nextActionMenu::afterLabel(n), Part::After);
    pick("How often", nextActionMenu::howOftenLabel(n), Part::HowOften);
    if (n.chance < 100)
        pick("Otherwise", nextActionMenu::label(n.otherwise), Part::Otherwise);
    pick("Pick from", nextActionMenu::pickFromLabel(n), Part::PickFrom);
    words(nextActionMenu::summary(ctx.module()->song(), track, clip));
}

const ArrangerClip* Inspector::placedCopy(const Track& track, const Clip& clip) const {
    const arrange::IdSet& picked = ctx.state().clipSelection;
    if (picked.size() != 1)
        return nullptr;
    for (const ArrangerClip& a : track.arrangement)
        if (picked.count(a.id) && a.clip == clip.id)
            return &a;
    return nullptr;
}

void Inspector::layoutPlacement(const Track& track, const Clip& clip, const ArrangerClip& instance) {
    if (!section(icons::kTimeline, "On the timeline"))
        return;
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    add(Item::Kind::Fact, "Start", timeline::positionText(double(instance.position), song.meter()));
    add(Item::Kind::Fact, "Length", bars(instance.length, song.timeSig));
    add(Item::Kind::Fact, "Offset", bars(instance.offset, song.timeSig));
    if (clip.isAudio()) {
        double bpm = m->tempo() > 0 ? m->tempo() : 120;
        auto fade = [&](const Fade& f) {
            if (f.length == 0)
                return std::string("None");
            char text[48];
            snprintf(text, sizeof text, "%.0f ms · curve %+.0f%%", double(f.length) * secondsPerTick(bpm) * 1000,
                     double(f.curve) * 100);
            return std::string(text);
        };
        // Where the instance overlaps a neighbour, the crossfade takes that side's fade (§6.3).
        auto crossfade = [&](bool before) -> std::pair<std::string, std::string> {
            for (const ArrangerClip& o : track.arrangement) {
                if (o.id == instance.id || o.muted)
                    continue;
                Tick shared = before ? std::min(instanceEnd(o), instanceEnd(instance)) - instance.position
                                     : std::min(instanceEnd(o), instanceEnd(instance)) - o.position;
                bool side = before ? o.position < instance.position : o.position > instance.position;
                if (!side || shared <= 0)
                    continue;
                const Clip* other = song.findClip(o.clip);
                char text[48];
                snprintf(text, sizeof text, "Crossfade · %.0f ms", double(shared) * secondsPerTick(bpm) * 1000);
                return {text, "with " + (other && !other->name.empty() ? other->name : std::string("a clip"))};
            }
            return {};
        };
        auto fadeRows = [&](const char* label, bool before, const Fade& f) {
            auto [cross, with] = crossfade(before);
            add(Item::Kind::Fact, label, cross.empty() ? fade(f) : cross);
            if (!with.empty())
                add(Item::Kind::Fact, "", with);
        };
        fadeRows("Fade in", true, instance.fadeIn);
        fadeRows("Fade out", false, instance.fadeOut);
    } else {
        add(Item::Kind::Fact, "Transpose", (instance.transpose > 0 ? "+" : "") + std::to_string(instance.transpose));
        char stretch[16];
        snprintf(stretch, sizeof stretch, "×%.3g", double(instance.stretch));
        add(Item::Kind::Fact, "Stretch", stretch);
    }
    add(Item::Kind::Fact, "Muted", instance.muted ? "Yes" : "No");
    endSection();
}

// ---- The Track tab

void Inspector::layoutTrack(const Track& track) {
    TesseraModule* m = ctx.module();
    EditorContext* c = &ctx;
    const Song& song = m->song();
    TrackId id = track.id;
    static const char* const kTypes[] = {"Instrument", "Drums", "Audio"};
    header(track.name, "Track " + std::to_string(song.trackIndex(id) + 1) + " \u00b7 " + kTypes[int(track.type)],
           track.color, [this, c, id] {
               const Track* t = selectedTrack();
               rack::ui::Menu* menu = menus::open();
               menu->addChild(menus::label("Track name"));
               auto* box = new MenuTextField(t ? t->name : "",
                                             [c, id](const std::string& name) { trackActions::rename(*c, id, name); });
               menu->addChild(box);
               APP->event->setSelectedWidget(box);
           });
    bool audio = track.type == TrackType::Audio;
    if (track.type == TrackType::Instrument && section(icons::kVoices, "Voices")) {
        add(Item::Kind::Pick, "Voices", trackActions::voicesLabel(song, track), [c, id] {
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label("Voices"));
            trackActions::appendVoicesItems(menu, *c, {id});
        });
        endSection();
    }
    if (!audio && section(icons::kInput, "Input")) {
        add(Item::Kind::Pick, "Notes from", trackActions::inputLabel(song, track),
            [c, id] { trackActions::appendInputItems(menus::open(), *c, id); });
        static const char* const inputs[] = {"Any input", "REC CV inputs", "MIDI"};
        std::string recording = inputs[int(track.recordInput)];
        if (track.recordInput != RecordInput::Cv && track.midiChannel != 0)
            recording += ", ch " + std::to_string(track.midiChannel);
        add(Item::Kind::Pick, "Record from", recording, [c, id] {
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label("Recording"));
            trackActions::appendRecordMenu(menu, *c, {id});
        });
        toggle("Arm", track.armed, [c, id] { trackActions::toggleArm(*c, id, false); });
        endSection();
    }
    if (section(icons::kOutput, "Output")) {
        // The row names the module that plays the track; with none, it is the button that adds one.
        std::vector<OutputModuleBase*> outputs = audioActions::outputsFor(m, id);
        if (audio)
            add(Item::Kind::Fact, "Plays to", m->mainPatched() ? "MAIN" : "MAIN (not patched)");
        else if (outputs.empty())
            button(track.type == TrackType::Drum ? "Add Drum Out" : "Add Track Out",
                   [c, id] { c->toast(audioActions::addOutputFor(c->module(), id)); });
        else
            add(Item::Kind::Pick, "Module",
                audioActions::outputName(outputs.front()) +
                    (outputs.size() > 1 ? " +" + std::to_string(outputs.size() - 1) : ""),
                [c, id] { audioActions::appendOutputItems(menus::open(), *c, id); });
        int index = m->soundIndex(id);
        if (audio || index >= 0) {
            float volume = track.channel.volumeDb, pan = track.channel.pan, now;
            if (index >= 0 && m->audioPlayer().automated(index, false, now))
                volume = now;
            if (index >= 0 && m->audioPlayer().automated(index, true, now))
                pan = now;
            if (m->audioPlayer().held(id.value, false, now))
                volume = gainToDb(now);
            if (m->audioPlayer().held(id.value, true, now))
                pan = now;
            Channel saved = track.channel;
            auto set = [c, id](Channel ch, const std::string& name) {
                TesseraModule* mod = c->module();
                mod->perform(setChannel(mod->song(), id, ch, name));
                mod->releaseChannelHolds();
            };
            auto cancel = [c] { c->module()->audioPlayer().releaseHolds(); };
            Item& v = add(Item::Kind::Bar, "Volume", audioDraw::dbText(volume));
            v.amount = faderPosOfDb(volume);
            v.key = "volume";
            v.click = [this, set, saved] {
                openNumber("Volume, dB", rack::string::f("%.1f", saved.volumeDb), [set, saved](float db) {
                    float level = std::clamp(db, kSilentDb, dbAt(1));
                    set({level, saved.pan}, "Volume " + audioDraw::dbText(level));
                });
            };
            v.reset = [set, saved] { set({0, saved.pan}, "Volume 0 dB"); };
            v.drag = [this, c, id, set, cancel, saved, width = v.rect.size.x](Vec press) {
                BarDrag::Spec spec;
                spec.key = "volume";
                spec.start = faderPosOfDb(saved.volumeDb);
                spec.detent = faderPosOfDb(0);
                spec.width = width;
                spec.text = [](float p) { return audioDraw::dbText(dbAt(p)); };
                spec.preview = [c, id, saved](float p) { c->module()->holdChannel(id, dbAt(p), saved.pan, false); };
                spec.commit = [set, saved](float p) {
                    set({dbAt(p), saved.pan}, "Volume " + audioDraw::dbText(dbAt(p)));
                };
                spec.cancel = cancel;
                return std::make_unique<BarDrag>(held, spec, press);
            };
            Item& p = add(Item::Kind::Bar, "Pan", panText(pan));
            p.amount = (pan + 1) / 2;
            p.centred = true;
            p.key = "pan";
            p.click = [this, set, saved] {
                openNumber("Pan, -100 (left) to 100 (right)", rack::string::f("%.0f", saved.pan * 100),
                           [set, saved](float percent) {
                               set({saved.volumeDb, std::clamp(percent / 100, -1.f, 1.f)}, "Pan");
                           });
            };
            p.reset = [set, saved] { set({saved.volumeDb, 0}, "Pan centre"); };
            p.drag = [this, c, id, set, cancel, saved, width = p.rect.size.x](Vec press) {
                BarDrag::Spec spec;
                spec.key = "pan";
                spec.start = (saved.pan + 1) / 2;
                spec.detent = 0.5f;
                spec.width = width;
                spec.text = [](float at) { return panText(at * 2 - 1); };
                spec.preview = [c, id, saved](float at) {
                    c->module()->holdChannel(id, saved.volumeDb, at * 2 - 1, true);
                };
                spec.commit = [set, saved](float at) { set({saved.volumeDb, at * 2 - 1}, "Pan"); };
                spec.cancel = cancel;
                return std::make_unique<BarDrag>(held, spec, press);
            };
        }
        endSection();
    }
    layoutTrackAutomation(track);
    layoutSends(track);
}

void Inspector::layoutTrackAutomation(const Track& track) {
    if (!section(icons::kAutomation, "Automation"))
        return;
    EditorContext* c = &ctx;
    LaneOwner owner = LaneOwner::ofTrack(track.id);
    for (const AutomationEnvelope& lane : track.automation) {
        if (ModulatorId mover = AutomationEditor::moverInstead(ctx, owner, lane.id); mover.valid()) {
            add(Item::Kind::Edit, lane.name, "Settings", [c, mover] { AutomationEditor::openMover(*c, mover); });
            continue;
        }
        add(Item::Kind::Edit, lane.name, "Edit curve", [c, owner, id = lane.id] {
            deviceActions::showLane(*c, owner, id);
            c->state().songTarget = SongTarget::Automation;
            AutomationEditor::editLane(*c, owner, id);
        });
    }
    button("Add automation", [c, owner] {
        rack::ui::Menu* menu = menus::open();
        menu->addChild(menus::label("Automation"));
        trackActions::appendAddLaneItems(menu, *c, owner.track, owner);
    });
    endSection();
}

void Inspector::layoutSends(const Track& track) {
    TesseraModule* m = ctx.module();
    EditorContext* c = &ctx;
    const Song& song = m->song();
    // Only tracks that make sound send or receive.
    if ((m->soundIndex(track.id) < 0 && track.sends.empty()) || !section(icons::kSend, "Sends"))
        return;
    for (size_t k = 0; k < track.sends.size(); k++) {
        const Send& s = track.sends[k];
        const Track* to = song.findTrack(s.to);
        if (!to)
            continue;
        // A part's send is named after the part too ("Snare → Reverb").
        std::string part = sendActions::partName(*m, track, s.from);
        Item& i = add(Item::Kind::Bar, part.empty() ? to->name : part + " → " + to->name, audioDraw::dbText(s.db));
        i.amount = faderPosOfDb(s.db);
        i.key = "send " + std::to_string(k);
        auto set = [c, id = track.id, s](float db) {
            TesseraModule* mod = c->module();
            if (const Send* now = findSend(mod->song(), id, s.to, s.from)) {
                Send next = *now;
                next.db = db;
                mod->perform(setSend(mod->song(), id, next, "Send " + audioDraw::dbText(db)));
            }
            mod->releaseChannelHolds();
        };
        // The list holds the rest of the send: before or after the fader, its automation, removing it.
        i.click = [c, id = track.id, s] { sendActions::appendSendItems(menus::open(), *c, id, s.to, s.from); };
        i.reset = [set] { set(kSilentDb); }; // as in the mixer
        i.drag = [this, c, id = track.id, s, set, key = i.key, width = i.rect.size.x](Vec press) {
            BarDrag::Spec spec;
            spec.key = key;
            spec.start = faderPosOfDb(s.db);
            spec.detent = faderPosOfDb(0);
            spec.width = width;
            spec.text = [](float p) { return audioDraw::dbText(dbAt(p)); };
            spec.preview = [c, id, s](float p) {
                c->module()->audioPlayer().holdSend(id.value, s.to.value, dbToGain(dbAt(p)), s.from.key());
            };
            spec.commit = [set](float p) { set(dbAt(p)); };
            spec.cancel = [c] { c->module()->audioPlayer().releaseHolds(); };
            return std::make_unique<BarDrag>(held, spec, press);
        };
    }
    button("Add send", [c, id = track.id] { sendActions::appendAddSendItems(menus::open(), *c, id); });
    std::string names;
    for (const SendRef& ref : sendsInto(song, track.id))
        if (const Track* f = song.findTrack(ref.track))
            names += (names.empty() ? "" : ", ") + sendActions::senderName(*m, *f, ref.send.from);
    if (!names.empty())
        words("Gets sends from " + names);
    endSection();
}

// ---- Editing the selected notes ------------------------------------------------------------------------------

DeviceId Inspector::sharedMotion(bool* mixed) {
    if (mixed)
        *mixed = false;
    if (!editor)
        return DeviceId();
    edits::IdSet ids = editor->selectedIds();
    DeviceId shared;
    bool first = true;
    for (const Note& n : editor->notes())
        if (ids.count(n.id)) {
            if (!first && n.motion != shared) {
                if (mixed)
                    *mixed = true;
                return DeviceId();
            }
            shared = n.motion;
            first = false;
        }
    return shared;
}

void Inspector::openMotionMenu() {
    const Clip* clip = editor ? editor->clip() : nullptr;
    if (!clip)
        return;
    std::vector<NoteId> notes;
    for (NoteId id : editor->selectedIds())
        notes.push_back(id);
    deviceActions::openMotionMenu(ctx, clip->id, notes, sharedMotion());
}

void Inspector::toggleOperator(Operator op) {
    // A switch that is on for every selected note turns off; otherwise it turns on.
    edits::NoteList before = editor->committedNotes();
    bool on = countOn(op) < selected.size();
    editor->commit((on ? "Turn on " : "Turn off ") + std::string(fields::operatorName(op)) + " for " +
                       countNotes(selected.size()),
                   before, fields::setOperator(before, selected, op, on));
}

void Inspector::toggleTie() {
    edits::NoteList before = editor->committedNotes();
    if (ties::allTied(before, selected)) {
        editor->commit("Untie " + countNotes(selected.size()), before, ties::untie(before, selected, true));
        return;
    }
    edits::IdSet tied;
    edits::NoteList after = ties::tie(before, selected, &tied);
    if (tied.empty())
        ctx.toast("Nothing to tie: a note ties to the one before it, at most 1/16 apart, on its channel");
    else
        editor->commit("Tie " + countNotes(tied.size()), before, after);
}

void Inspector::openOccurrenceMenu() {
    if (!editor)
        return;
    std::optional<int> now;
    for (const Note& n : editor->notes())
        if (selected.count(n.id)) {
            if (now && *now != int(n.ops.occurrence)) {
                now = -1;
                break;
            }
            now = int(n.ops.occurrence);
        }
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Play"));
    for (int k = 0; k < 7; k++) {
        if (k == 1)
            menu->addChild(menus::separator());
        menu->addChild(menus::check(
            kOccurrences[k], "", [now, k] { return now == k; },
            [view = editor, k] {
                edits::NoteList before = view->committedNotes(), after = before;
                edits::IdSet ids = view->selectedIds();
                for (Note& n : after)
                    if (ids.count(n.id))
                        n.ops.occurrence = Occurrence(k);
                view->commit("Set when to play " + countNotes(ids.size()), before, after);
            }));
    }
}

void Inspector::clickPass(int pass, bool left) {
    edits::NoteList before = editor->committedNotes();
    int length = 1;
    bool on = false;
    for (const Note& n : before)
        if (selected.count(n.id)) {
            length = std::clamp<int>(n.ops.recurrenceLength, 1, 16);
            on = (n.ops.recurrenceMask >> pass) & 1;
            break;
        }
    // A right-click ends the cycle at this pass; a click on a grey pass grows the cycle to it. Every selected note
    // follows the first one's toggle.
    edits::NoteList after = !left || pass >= length ? fields::setRecurrenceLength(before, selected, pass + 1)
                                                    : fields::setRecurrencePass(before, selected, pass, !on);
    editor->commit("Set which passes play " + countNotes(selected.size()), before, after);
}

void Inspector::toggleChart(Field field) {
    chartOpen = !(chartOpen && chartField == field);
    chartField = field;
}

void Inspector::openTyping(Field field) {
    if (!editor)
        return;
    edits::NoteList notes = editor->committedNotes();
    edits::IdSet ids = editor->selectedIds();
    auto [lo, hi] = fields::range(notes, ids, field);
    rack::ui::Menu* menu = menus::open();
    // Name and hint on two lines keep the box narrow, so it opens beside the field instead of against the edge.
    menu->addChild(menus::label(field == Field::Length ? "Length in beats" : fieldLabel(field)));
    if (field == Field::Start)
        menu->addChild(menus::hint("A position like 2.1.1, or +1 beat"));
    else if (ids.size() > 1)
        menu->addChild(menus::hint("A value, or +10, -5%, *0.8, =64"));
    TimeSig ts = timeSig();
    char current[32];
    snprintf(current, sizeof(current), "%g",
             std::round(lo * (field == Field::Length ? double(kPpq) / double(ticksPerBeat(ts)) : 1) * 100) / 100);
    std::string shown = field == Field::Start ? fields::format(field, lo, ts) : current;
    NoteTarget* view = editor;
    auto* typing = new MenuTextField(lo == hi ? shown : "", [view, field, ts](const std::string& text) {
        edits::NoteList b = view->committedNotes();
        edits::NoteList a;
        edits::IdSet sel = view->selectedIds();
        if (fields::applyTyped(b, sel, field, text, a, ts))
            view->commit("Set " + fields::lowerName(field) + " of " + countNotes(sel.size()), b, a);
    });
    menu->addChild(typing);
    // The click was a request to type, so take the keyboard right away.
    APP->event->setSelectedWidget(typing);
}

void Inspector::openNumber(const std::string& title, const std::string& now, std::function<void(float)> set) {
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label(title));
    auto* typing = new MenuTextField(now, [set](const std::string& text) {
        char* end = nullptr;
        float value = std::strtof(text.c_str(), &end);
        if (end != text.c_str() && std::isfinite(value))
            set(value);
    });
    menu->addChild(typing);
    APP->event->setSelectedWidget(typing);
}

bool Inspector::drumTrack() const {
    const Track* t = selectedTrack();
    return t && t->type == TrackType::Drum;
}

std::string Inspector::fieldLabel(Field f) const {
    // On a drum hit the note's own pitch only picks the lane; "Pitch" is the hit's tuning.
    if (f == Field::Pitch && drumTrack())
        return "Note";
    switch (f) { // they stand under Repeats
    case Field::RepeatCurve:
        return "Curve";
    case Field::RepeatVelocityEnd:
        return "End velocity";
    case Field::RepeatGate:
        return "Gate";
    default:
        return fieldName(selectedTrack(), f);
    }
}

TimeSig Inspector::timeSig() const { return ctx.module() ? ctx.module()->song().timeSig : TimeSig(); }

// ---- Input --------------------------------------------------------------------------------------------------

const Inspector::Item* Inspector::itemAt(Vec pos) const {
    if (pos.y < top()) {
        for (size_t i = 0; i < std::min(fixedItems, items.size()); i++)
            if (items[i].hit.contains(pos))
                return &items[i];
        return nullptr;
    }
    Vec p(pos.x, pos.y - top() + scroll);
    // The last one wins: a switch sits on the end of its field's row.
    for (size_t i = items.size(); i-- > fixedItems;)
        if (items[i].hit.contains(p))
            return &items[i];
    return nullptr;
}

void Inspector::step() {
    editor = target ? target() : nullptr;
    selected = editor && editor->clip() ? editor->selectedIds() : edits::IdSet();
    InspectorFocus& focus = ctx.state().inspector;
    uint64_t mark = selected.empty() ? 0 : editor->clip()->id.value;
    for (NoteId id : selected)
        mark += id.value * 0x9E3779B97F4A7C15ull; // a sum: the set has no order
    focus.notes(selected.size(), mark);
    if (focus.tab() != scrolledTab) {
        scrolledTab = focus.tab();
        scroll = 0;
        pendingClick = nullptr;
    }
    if (pendingClick && ctx.now() - pendingClickAt > kDoubleClickWait) {
        std::function<void()> click = std::move(pendingClick);
        pendingClick = nullptr;
        click();
    }
    layout();
    scroll = std::clamp(scroll, 0.f, maxScroll());
    InteractiveView::step();
}

std::function<void()> Inspector::under(const Item& item, std::function<void()> act) {
    if (!act)
        return nullptr;
    Rect r = item.kind == Item::Kind::Header ? item.hit : item.rect;
    if (item.kind != Item::Kind::Tab)
        r.pos.y += top() - scroll;
    Rect control(getAbsoluteOffset(r.pos), r.size.mult(getAbsoluteZoom()));
    return [control, act] {
        menus::Anchor anchor(control);
        act();
    };
}

std::unique_ptr<DragGesture> Inspector::startGesture(Vec pos, int button, Modifiers mods) {
    const Item* item = itemAt(pos);
    if (button != GLFW_MOUSE_BUTTON_LEFT || !item || !drags(*item))
        return nullptr;
    // What a click does waits until it can't become a double-click, which resets.
    auto later = [this](std::function<void()> act) {
        return [this, act] {
            if (ctx.now() - doubleClickedAt < kDoubleClickWait)
                return;
            pendingClickAt = ctx.now();
            pendingClick = act;
        };
    };
    if (item->drag)
        return std::make_unique<ClickOrDrag>(item->drag(pos), pos, later(under(*item, item->click)));
    if (!editor)
        return nullptr;
    Field f = item->field;
    if (item->kind == Item::Kind::Spread || item->kind == Item::Kind::Chaos)
        return std::make_unique<ChartDrag>(*this, *editor, item->kind, f, pos);
    // With several notes a click opens the field's chart; typing is the Mean's job there.
    bool chart = item->kind == Item::Kind::Field && selected.size() > 1 && chartable(f);
    std::function<void()> click = chart                            ? later([this, f] { toggleChart(f); })
                                  : item->kind == Item::Kind::Mean ? under(*item, [this, f] { openTyping(f); })
                                                                   : later(under(*item, [this, f] { openTyping(f); }));
    return std::make_unique<ClickOrDrag>(std::make_unique<FieldDrag>(*editor, f, pos, timeSig()), pos, click);
}

void Inspector::click(Vec pos, int button, Modifiers mods) {
    const Item* item = itemAt(pos);
    bool left = button == GLFW_MOUSE_BUTTON_LEFT;
    if (!item || (!left && button != GLFW_MOUSE_BUTTON_RIGHT))
        return;
    if (item->kind == Item::Kind::Pass) {
        if (editor)
            clickPass(item->index, left);
        return;
    }
    if (item->click && left)
        under(*item, item->click)();
}

void Inspector::doubleClick(Vec pos, Modifiers mods) {
    pendingClick = nullptr;
    doubleClickedAt = ctx.now();
    const Item* item = itemAt(pos);
    if (!item)
        return;
    if (std::function<void()> reset = item->reset) {
        reset();
        return;
    }
    if (item->kind != Item::Kind::Field || !editor)
        return;
    Field f = item->field;
    if (f == Field::Start || f == Field::Length || f == Field::Pitch)
        return; // no sensible default
    edits::NoteList before = editor->committedNotes();
    editor->commit("Reset " + fields::lowerName(f) + " of " + countNotes(selected.size()), before,
                   fields::setAll(before, selected, f, fields::defaultValue(f)));
}

void Inspector::wheel(Vec pos, Vec delta, Modifiers mods) { scroll = std::clamp(scroll - delta.y, 0.f, maxScroll()); }

CursorShape Inspector::hoverCursor(Vec pos, Modifiers mods) {
    mouse = pos;
    const Item* item = itemAt(pos);
    if (!item)
        return CursorShape::Arrow;
    if (drags(*item))
        return CursorShape::ResizeH;
    return item->click || item->kind == Item::Kind::Pass ? CursorShape::Hand : CursorShape::Arrow;
}

void Inspector::onLeave(const LeaveEvent& e) {
    mouse = Vec(-1, -1);
    InteractiveView::onLeave(e);
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void Inspector::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    auto fill = [&](Rect r, NVGcolor color) {
        nvgBeginPath(vg);
        nvgRect(vg, RECT_ARGS(r));
        nvgFillColor(vg, color);
        nvgFill(vg);
    };
    fill(Rect(Vec(), box.size), c.bg1);
    if (ctx.module()) {
        const Item* over = itemAt(mouse);
        nvgSave(vg);
        nvgIntersectScissor(vg, 0, 0, box.size.x, box.size.y);
        for (size_t i = 0; i < std::min(fixedItems, items.size()); i++)
            drawItem(vg, items[i], over == &items[i]);
        nvgSave(vg);
        nvgIntersectScissor(vg, 0, top(), box.size.x, std::max(0.f, box.size.y - top()));
        nvgTranslate(vg, 0, top() - scroll);
        for (size_t i = fixedItems; i < items.size(); i++) {
            const Rect& r = items[i].rect;
            if (r.getBottom() >= scroll && r.pos.y <= scroll + box.size.y)
                drawItem(vg, items[i], over == &items[i]);
        }
        nvgRestore(vg);
        if (float most = maxScroll(); most > 0) {
            float view = box.size.y - top();
            float length = std::max(16.f, view * view / contentHeight);
            draw::roundedRect(vg, Rect(box.size.x - 5, top() + (view - length) * scroll / most, 3, length), 1.5f,
                              c.line2);
        }
        nvgRestore(vg);
    }
    fill(Rect(0, 0, 1, box.size.y), c.line1);
}

void Inspector::drawItem(NVGcontext* vg, const Item& item, bool hot) {
    const theme::Palette& c = theme::colors();
    const Rect& r = item.rect;
    float mid = r.getCenter().y;
    constexpr int kLeft = NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE, kCentre = NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE;
    draw::TextStyle label{theme::fonts::ui(), kInspectorText, c.text1, kLeft};
    draw::TextStyle value{theme::fonts::ui(), kInspectorText, c.text0, kLeft};
    draw::TextStyle small{theme::fonts::uiStrong(), kTextRuler, c.text1, kCentre};
    auto fitted = [&](const draw::TextStyle& style, float x, const std::string& text, float width) {
        draw::text(vg, style, x, mid, draw::ellipsize(vg, style, text, width));
    };
    auto drawLabel = [&] {
        if (!item.label.empty())
            fitted(label, kPad, item.label, r.pos.x - kPad - 6);
    };
    NVGcolor raised = hot ? c.line1 : c.bg2;
    switch (item.kind) {
    case Item::Kind::Field:
        drawField(vg, item, hot);
        break;
    case Item::Kind::Chart:
        drawChart(vg, item);
        break;
    case Item::Kind::Tab: {
        bool on = item.index == int(ctx.state().inspector.tab());
        if (on || (hot && item.enabled))
            draw::roundedRect(vg, r, kRadiusControl, on ? nvgTransRGBAf(c.accent, 0.28f) : c.bg2);
        NVGcolor ink = on ? c.text0 : item.enabled ? c.text1 : nvgTransRGBAf(c.text2, 0.55f);
        draw::TextStyle name{on ? theme::fonts::uiStrong() : theme::fonts::ui(), kInspectorText, ink, kLeft};
        float width = 16 + 6 + draw::textWidth(vg, name, item.label);
        float x = r.getCenter().x - width / 2;
        draw::linePaths(vg, item.icon, Rect(x, mid - 8, 16, 16), on ? c.accent : ink);
        draw::text(vg, name, x + 22, mid, item.label);
        break;
    }
    case Item::Kind::Header: {
        if (hot && item.click)
            draw::roundedRect(vg, item.hit, kRadiusControl, c.bg2);
        float x = kPad;
        if (item.color) {
            draw::roundedRect(vg, Rect(x, r.pos.y + 8, 12, 12), kRadiusItem, theme::track(item.color));
            x += 20;
        }
        draw::TextStyle name{theme::fonts::uiStrong(), kInspectorTitle, c.text0, kLeft};
        float room = r.size.x - kPad - x - (hot && item.click ? 20 : 0);
        draw::text(vg, name, x, r.pos.y + 14, draw::ellipsize(vg, name, item.label, room));
        if (hot && item.click)
            draw::linePaths(vg, icons::kRename, Rect(r.getRight() - kPad - 16, r.pos.y + 6, 16, 16), c.text1);
        draw::TextStyle where{theme::fonts::ui(), kTextUi, c.text1, kLeft};
        draw::text(vg, where, x, r.pos.y + 33, draw::ellipsize(vg, where, item.value, r.size.x - kPad - x));
        break;
    }
    case Item::Kind::Section: {
        nvgBeginPath(vg);
        nvgRect(vg, 0, r.pos.y, r.size.x, 1);
        nvgFillColor(vg, c.line1);
        nvgFill(vg);
        NVGcolor ink = hot ? c.text0 : c.text1;
        draw::linePaths(vg, item.icon, Rect(kPad - 1, mid - 8, 16, 16), ink);
        draw::TextStyle title{theme::fonts::uiStrong(), kInspectorText, c.text0, kLeft};
        draw::text(vg, title, kPad + 23, mid, item.label);
        drawCaret(vg, r.getRight() - kPad - 5, mid, item.amount > 0, ink);
        break;
    }
    case Item::Kind::Pick:
    case Item::Kind::Edit:
        drawLabel();
        draw::roundedRect(vg, r, kRadiusControl, raised);
        if (item.color)
            draw::roundedRectStroke(vg, r, kRadiusControl, theme::playheadColor(item.color), 1);
        fitted(value, r.pos.x + 7, item.value, r.size.x - 14 - (item.kind == Item::Kind::Pick ? 12 : 0));
        if (item.kind == Item::Kind::Pick)
            drawCaret(vg, r.getRight() - 10, mid, true, c.text1);
        break;
    case Item::Kind::Fact:
        drawLabel();
        fitted(value, r.pos.x + 7, item.value, r.size.x - 7);
        break;
    case Item::Kind::Bar: {
        drawLabel();
        bool mine = !held.key.empty() && held.key == item.key;
        float at = std::clamp(mine ? held.amount : item.amount, 0.f, 1.f);
        draw::roundedRect(vg, r, kRadiusControl, hot || mine ? c.bg2 : c.bg0);
        nvgSave(vg);
        nvgIntersectScissor(vg, RECT_ARGS(r));
        float from = item.centred ? 0.5f : 0.f;
        float a = std::min(from, at) * r.size.x, b = std::max(from, at) * r.size.x;
        draw::roundedRect(vg, Rect(r.pos.x + a, r.pos.y, std::max(2.f, b - a), r.size.y),
                          item.centred ? 0 : kRadiusControl, nvgTransRGBAf(c.accent, 0.42f));
        nvgRestore(vg);
        draw::roundedRectStroke(vg, r, kRadiusControl, c.line1, 1);
        fitted(value, r.pos.x + 7, mine ? held.text : item.value, r.size.x - 14);
        break;
    }
    case Item::Kind::Switch: {
        Rect s(r.getRight() - kSwitchW, mid - kSwitchH / 2, kSwitchW, kSwitchH);
        if (!item.label.empty())
            fitted(label, kPad, item.label, (item.value.empty() ? s.pos.x : r.pos.x) - kPad - 6);
        if (!item.value.empty())
            fitted(value, r.pos.x + 7, item.value, s.pos.x - r.pos.x - 13);
        bool on = item.amount >= 1;
        draw::roundedRect(vg, s, kSwitchH / 2,
                          item.amount > 0 ? nvgTransRGBAf(c.accent, on ? 1.f : 0.5f)
                          : hot           ? c.line2
                                          : c.line1);
        float d = kSwitchH - 4;
        draw::roundedRect(vg, Rect(s.pos.x + 2 + (kSwitchW - 4 - d) * item.amount, s.pos.y + 2, d, d), d / 2,
                          on ? c.ink : c.text0);
        break;
    }
    case Item::Kind::Button: {
        draw::roundedRect(vg, r, kRadiusControl, raised);
        draw::TextStyle text{theme::fonts::ui(), kInspectorText, hot ? c.text0 : c.text1, kLeft};
        float width = 18 + draw::textWidth(vg, text, item.value);
        float x = r.getCenter().x - width / 2;
        draw::linePaths(vg, icons::kAdd, Rect(x, mid - 7, 14, 14), text.color);
        draw::text(vg, text, x + 18, mid, item.value);
        break;
    }
    case Item::Kind::Dice:
        drawLabel();
        draw::dice(vg, r, draw::DicePart(item.index), item.variation, hot, theme::track(item.color));
        break;
    case Item::Kind::Words: {
        draw::TextStyle text{theme::fonts::ui(), kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
        draw::textBox(vg, text, r.pos.x, r.pos.y, r.size.x, item.label);
        break;
    }
    case Item::Kind::Mean:
    case Item::Kind::Spread:
    case Item::Kind::Chaos: {
        bool active = dragging == item.kind;
        draw::roundedRect(vg, r, kRadiusControl, active ? nvgTransRGBAf(c.accent, 0.35f) : raised);
        std::string text;
        if (item.kind == Item::Kind::Mean)
            text = "Mean " + fields::format(item.field, fields::mean(editor->notes(), selected, item.field));
        else
            text = std::string(item.kind == Item::Kind::Spread ? "Spread" : "Chaos") +
                   (active && !dragText.empty() ? " " + dragText : "");
        small.color = active || hot ? c.text0 : c.text1;
        draw::text(vg, small, r.getCenter().x, mid, draw::ellipsize(vg, small, text, r.size.x - 6));
        break;
    }
    case Item::Kind::Pass: {
        int length = 1;
        bool on = false;
        for (const Note& n : editor->notes())
            if (selected.count(n.id)) {
                length = std::clamp<int>(n.ops.recurrenceLength, 1, 16);
                on = (n.ops.recurrenceMask >> item.index) & 1;
                break;
            }
        bool inCycle = item.index < length;
        draw::roundedRect(vg, r, 2, !inCycle ? nvgTransRGBAf(c.bg2, hot ? 1.f : 0.5f) : on ? c.accent : raised);
        if (inCycle && !on)
            draw::roundedRectStroke(vg, r, 2, c.line2, 1);
        if (inCycle && r.size.x >= 9) {
            small.color = on ? c.ink : c.text2;
            small.size = 9;
            draw::text(vg, small, r.getCenter().x, mid, std::to_string(item.index + 1));
        }
        break;
    }
    }
}

void Inspector::drawField(NVGcontext* vg, const Item& item, bool hot) {
    // A slider: the bar fills to the value (from zero for values that can go negative); with several notes, a band
    // covers their range and a tick marks each note.
    const theme::Palette& c = theme::colors();
    const edits::NoteList& notes = editor->notes();
    const Rect& r = item.rect;
    const fields::Info& info = fields::info(item.field);
    bool multi = selected.size() > 1;
    auto [lo, hi] = fields::range(notes, selected, item.field);
    bool open = info.max - info.min > 1000; // start and length: no fixed scale, show the selection's spread
    double min = open ? lo : info.min, max = open ? hi : info.max;
    auto xOf = [&, lo = lo](double v) {
        double f = max > min ? (v - min) / (max - min) : 0.5;
        return r.pos.x + float(std::clamp(f, 0.0, 1.0)) * r.size.x;
    };
    draw::roundedRect(vg, r, kRadiusControl, hot ? c.bg2 : c.bg0);
    if (!open) {
        nvgSave(vg);
        nvgIntersectScissor(vg, RECT_ARGS(r));
        double zero = std::clamp(0.0, info.min, info.max);
        float a = xOf(multi && hi > lo ? lo : zero), b = xOf(hi);
        if (a > b)
            std::swap(a, b);
        draw::roundedRect(vg, Rect(a, r.pos.y, std::max(2.f, b - a), r.size.y), info.min < 0 ? 0 : kRadiusControl,
                          nvgTransRGBAf(c.accent, multi ? 0.3f : 0.42f));
        nvgRestore(vg);
    }
    if (multi && (hi > lo || open)) {
        nvgBeginPath(vg);
        for (const Note& n : notes)
            if (selected.count(n.id))
                nvgRect(vg, xOf(fields::get(n, item.field)) - 0.5f, r.getBottom() - 5, 1, 4);
        nvgFillColor(vg, c.accent);
        nvgFill(vg);
    }
    draw::roundedRectStroke(vg, r, kRadiusControl, c.line1, 1);

    float mid = r.getCenter().y;
    draw::TextStyle label{theme::fonts::ui(), kInspectorText, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle value{theme::fonts::ui(), kInspectorText, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float x = kPad;
    if (multi && chartable(item.field)) {
        // This row opens a chart.
        bool shown = chartOpen && chartField == item.field;
        drawCaret(vg, x + 3, mid, shown, shown ? c.text0 : c.text2);
        x += 12;
    }
    draw::text(vg, label, x, mid, draw::ellipsize(vg, label, item.label, r.pos.x - x - 5));
    std::string text = fields::format(item.field, lo, timeSig());
    if (hi != lo) {
        // "0.94 – 1.44 beats": the unit once, so both ends fit.
        std::string high = fields::format(item.field, hi, timeSig());
        size_t a = text.find(' '), b = high.find(' ');
        if (a != std::string::npos && b != std::string::npos && text.substr(a) == high.substr(b))
            text.resize(a);
        text += " – " + high;
    }
    for (const Note& n : notes)
        if (selected.count(n.id) && fields::shaped(n, item.field)) {
            text += ", curve"; // the value is where the curve starts; editing moves the whole curve
            break;
        }
    x = r.pos.x + 7;
    if (item.field == Field::Channel) {
        // The channel's colour, as its notes show it (the lowest one, when the notes are on several).
        const Track* t = selectedTrack();
        const Clip* clip = editor ? editor->clip() : nullptr;
        uint32_t color = t ? t->color : theme::kNoTrackColor;
        if (clip)
            color = clip->shownColor(color);
        draw::roundedRect(vg, Rect(x, mid - 4, 8, 8), 2, theme::track(channelColor(color, int(lo))));
        x += 13;
    }
    draw::text(vg, value, x, mid, draw::ellipsize(vg, value, text, r.getRight() - 6 - x));
}

void Inspector::drawChart(NVGcontext* vg, const Item& r) {
    const theme::Palette& c = theme::colors();
    const edits::NoteList& notes = editor->notes();
    const edits::IdSet& ids = selected;
    const fields::Info& info = fields::info(r.field);
    Rect rect = r.rect;
    draw::roundedRect(vg, rect, theme::metrics::kRadiusItem, c.bg0);
    draw::roundedRectStroke(vg, rect, theme::metrics::kRadiusItem, c.line0, 1);

    // What the chart spans: the field's scale, except pitch, which zooms to the notes (with room to spread).
    double low = info.min, high = info.max;
    if (r.field == Field::Pitch || r.field == Field::Bend) {
        auto [lo, hi] = fields::range(notes, ids, r.field);
        double pad = std::max(r.field == Field::Bend ? 3.0 : 6.0, ((r.field == Field::Bend ? 12 : 24) - (hi - lo)) / 2);
        low = std::max(info.min, lo - pad);
        high = std::min(info.max, hi + pad);
    }
    // Whole numbers get a bar each; the rest are counted in 4% steps.
    int buckets = info.integer ? int(high - low) + 1 : 25;
    double bucketLow = info.integer ? low - 0.5 : low, bucketHigh = info.integer ? high + 0.5 : high;
    std::vector<int> counts = fields::histogram(notes, ids, r.field, bucketLow, bucketHigh, buckets);
    int most = std::max(1, *std::max_element(counts.begin(), counts.end()));

    Rect plot(rect.pos.x + 4, rect.pos.y + 4, rect.size.x - 8, rect.size.y - 16);
    float step = plot.size.x / float(buckets);
    nvgBeginPath(vg);
    for (int b = 0; b < buckets; b++) {
        if (counts[size_t(b)] == 0)
            continue;
        float h = std::max(2.f, plot.size.y * float(counts[size_t(b)]) / float(most));
        nvgRect(vg, plot.pos.x + b * step + 0.5f, plot.getBottom() - h, std::max(1.f, step - 1), h);
    }
    nvgFillColor(vg, nvgTransRGBAf(c.accent, 0.8f));
    nvgFill(vg);

    // The mean: what Spread gathers toward and Mean moves.
    double m = fields::mean(notes, ids, r.field);
    float mx = plot.pos.x + float(std::clamp((m - bucketLow) / (bucketHigh - bucketLow), 0.0, 1.0)) * plot.size.x;
    nvgBeginPath(vg);
    nvgRect(vg, mx - 0.5f, plot.pos.y, 1, plot.size.y);
    nvgFillColor(vg, nvgTransRGBAf(c.text0, 0.7f));
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgMoveTo(vg, mx - 3, plot.getBottom() + 5);
    nvgLineTo(vg, mx + 3, plot.getBottom() + 5);
    nvgLineTo(vg, mx, plot.getBottom() + 1);
    nvgClosePath(vg);
    nvgFill(vg);

    draw::TextStyle ends{theme::fonts::mono(), 9, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_BOTTOM};
    draw::text(vg, ends, rect.pos.x + 4, rect.getBottom() - 1, fields::format(r.field, low));
    ends.align = NVG_ALIGN_RIGHT | NVG_ALIGN_BOTTOM;
    draw::text(vg, ends, rect.getRight() - 4, rect.getBottom() - 1, fields::format(r.field, high));

    // What the control under the mouse does, written on the chart it changes.
    const Item* over = itemAt(mouse);
    Item::Kind tool = dragging;
    if (tool == Item::Kind::Field && over && over->field == r.field)
        tool = over->kind;
    const char* hint = tool == Item::Kind::Mean     ? "Drag: move every note.  Click: type a value"
                       : tool == Item::Kind::Spread ? "Drag right: wider apart.  Left: closer to the mean"
                       : tool == Item::Kind::Chaos  ? "Drag right: scatter at random"
                                                    : nullptr;
    if (hint) {
        draw::TextStyle h{theme::fonts::ui(), 9.5f, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
        draw::text(vg, h, rect.pos.x + 5, rect.pos.y + 3, draw::ellipsize(vg, h, hint, rect.size.x - 10));
    }
}

} // namespace tessera
