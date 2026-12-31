#include "DeviceStrip.hpp"

#include "../../model/Modulators.hpp"
#include "../../model/Playheads.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../widgets/CachedLayer.hpp"
#include "../widgets/DeviceIcons.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/TagPanel.hpp"
#include "DeviceTiles.hpp"
#include "ModulatorPopover.hpp"

#include <cmath>
#include <cstring>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;
using Kind = DeviceStrip::Part::Kind;
using tags::Family;
namespace mx = theme::metrics;

namespace {

constexpr float kRail = 26;           // a folded section
constexpr float kSwitchWidth = 24;    // the TRACK | CLIP switch
constexpr float kRailTop = 18;        // a rail's top when its word doesn't fit: its icon
constexpr float kRailIcon = 15;       // the icon on a rail and in the switch
constexpr float kRailMod = 18;        // a modulator's icon on a rail
constexpr size_t kRailMost = 2;       // more modulators than this show as a count there
constexpr float kRailWordPad = 5;     // room at each end of the word on a rail and in the switch
constexpr double kScrollGoesOn = 0.6; // seconds a wheel scroll keeps scrolling whatever comes under the pointer
constexpr float kMinChain = 260; // the least room the open settings leave the chain, else they scroll with it
constexpr float kPadLeft = 10;   // left of the first section
constexpr float kMinTile = 14;   // a picture band shorter than this is left out
/// How the words on the rails and in the switch are set.
draw::TextStyle railWord() {
    return {theme::fonts::uiStrong(), 9, theme::colors().text1, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE, 0.8f};
}
constexpr float kLeftGap = 10;
// Narrower than this, the song and track sections show as rails, unless one holds the open settings.
constexpr float kNarrowStrip = 700;
constexpr uint64_t kSongSection = 1, kTrackSection = 2;
/// Draws the icon of a modulator level, `size` wide, centred on `m`: the song as clips spread over time, a track as
/// a lane with its header, a clip as a block with notes. Used on the folded rails and in the TRACK | CLIP switch.
void drawLevelIcon(NVGcontext* vg, ModLevel level, Vec m, float size, NVGcolor color) {
    float k = size / 16;
    auto box = [&](float x, float y, float w, float h, float r) {
        nvgRoundedRect(vg, m.x + (x - 8) * k, m.y + (y - 8) * k, w * k, h * k, r * k);
    };
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.3f);
    nvgLineCap(vg, NVG_ROUND);
    nvgBeginPath(vg);
    switch (level) {
    case ModLevel::Song:
        box(1.5f, 2.5f, 7, 3, 1);
        box(6.5f, 6.5f, 8, 3, 1);
        box(3.5f, 10.5f, 9, 3, 1);
        nvgStroke(vg);
        break;
    case ModLevel::Track:
        box(1.5f, 5.5f, 13, 5, 1.2f);
        nvgStroke(vg);
        nvgBeginPath(vg);
        box(1.5f, 5.5f, 3.5f, 5, 1);
        nvgFillColor(vg, color);
        nvgFill(vg);
        break;
    case ModLevel::Clip:
        box(1.5f, 3, 13, 10, 2);
        nvgMoveTo(vg, m.x - 4 * k, m.y - 1.5f * k);
        nvgLineTo(vg, m.x - 1 * k, m.y - 1.5f * k);
        nvgMoveTo(vg, m.x - 0.5f * k, m.y + 1.5f * k);
        nvgLineTo(vg, m.x + 3.5f * k, m.y + 1.5f * k);
        nvgStroke(vg);
        break;
    default:
        break;
    }
}

/// A device section's key: its device's ID, marked so it never meets the song's or the track's.
uint64_t deviceSection(DeviceId id) { return id.value | (uint64_t(1) << 62); }
constexpr float kPatternGridWidth = 386; // an Arpeggiator's Pattern grid: its note rows and value rows

/// Where a Pattern grid's parts are, beside its block's settings and as tall as the block: the note rows (one per held
/// note, from the highest down to 1: 4 to 8 of them), then the four value rows (Vel, Gate, Oct, Move), each 16 steps
/// wide between the row names and each row's length. With more than four note rows they are lower and the strip grows a
/// little; in a shorter block all rows get thinner.
struct PatternGeometry {
    static constexpr float kPadX = 3, kPadY = 4, kLabel = 24, kEnd = 20, kLaneGap = 2.2f, kSplit = 4;
    static constexpr float kNoteRow = 9.3f, kNoteGap = 2.2f, kLaneRow = 9.3f;
    static constexpr float kLowNoteRow = 7; // a note row when there are more than four
    /// rowAt's first value row: after the most note rows there can be, so a row number means the same at any count.
    static constexpr int kFirstLane = chain::kMaxLineNotes + 1;
    Rect area;
    float cellW = 0;
    int notes = 4; // held-note rows
    float noteRow = kNoteRow, noteGap = kNoteGap, laneRow = kLaneRow;
    PatternGeometry(Rect picture, int noteRows)
        : area(picture.pos.x + kPadX, picture.pos.y + kPadY, picture.size.x - 2 * kPadX, picture.size.y - 2 * kPadY) {
        notes = std::clamp(noteRows, 4, chain::kMaxLineNotes);
        // Shorter than it asked for: every row gives its share.
        float squeeze = std::clamp(picture.size.y / heightFor(notes), 0.4f, 1.f);
        laneRow = std::max(5.f, kLaneRow * squeeze);
        float lanes = float(chain::kArpLaneCount) * laneRow + float(chain::kArpLaneCount - 1) * kLaneGap;
        float room = area.size.y - kSplit - lanes;
        noteGap = squeeze < 1 ? 1.5f : kNoteGap;
        noteRow = std::clamp((room - float(notes - 1) * noteGap) / float(notes), 2.f, 12.f);
        cellW = (area.size.x - kLabel - kEnd) / float(chain::kMaxLineSteps);
    }
    /// The grid's height for `notes` note rows at their full size.
    static float heightFor(int notes) {
        float row = notes > 4 ? kLowNoteRow : kNoteRow;
        return 2 * kPadY + float(notes) * (row + kNoteGap) - kNoteGap + kSplit +
               float(chain::kArpLaneCount) * (kLaneRow + kLaneGap) - kLaneGap;
    }
    int noteRows() const { return notes; }
    float cellsX() const { return area.pos.x + kLabel; }
    float cellsRight() const { return cellsX() + float(chain::kMaxLineSteps) * cellW; }
    /// Where note row `r` (0 = the highest, `notes - 1` = row 1) and value row `l` (0 = Vel .. 3 = Move) start.
    float noteY(int r) const { return area.pos.y + float(r) * (noteRow + noteGap); }
    float laneY(int l) const { return noteY(noteRows()) - noteGap + kSplit + float(l) * (laneRow + kLaneGap); }
    Rect noteCell(int r, int col) const { return Rect(cellsX() + float(col) * cellW + 1, noteY(r), cellW - 2, noteRow); }
    Rect laneCell(int l, int col) const { return Rect(cellsX() + float(col) * cellW + 1, laneY(l), cellW - 2, laneRow); }
    /// Where a row `length` steps long ends: the gap after its last step.
    float endX(int length) const { return cellsX() + float(length) * cellW; }
    int columnAt(float x) const { return std::clamp(int(std::floor((x - cellsX()) / cellW)), 0, chain::kMaxLineSteps - 1); }
    /// The row under `y`: 0..notes the note rows, kFirstLane.. the value rows, -1 between them or outside.
    int rowAt(float y) const {
        for (int r = 0; r < noteRows(); r++)
            if (y >= noteY(r) - noteGap / 2 && y < noteY(r) + noteRow + noteGap / 2)
                return r;
        for (int l = 0; l < chain::kArpLaneCount; l++)
            if (y >= laneY(l) - kLaneGap / 2 && y < laneY(l) + laneRow + kLaneGap / 2)
                return kFirstLane + l;
        return -1;
    }
    float rowMid(int row) const {
        return row < kFirstLane ? noteY(row) + noteRow / 2 : laneY(row - kFirstLane) + laneRow / 2;
    }
    /// The held note (1 = the lowest) note row `r` stands for: the top row is the highest.
    int rowValue(int r) const { return notes - r; }
};

/// The Arpeggiator's setting `knob`.
const devices::ParamInfo& arpInfo(int knob) {
    return devices::deviceInfo(DeviceType::Arpeggiator).params[size_t(knob)];
}

/// How far a Pattern value row's drag moves per unit: a Vel or Gate bar slides, an Oct or Move number steps.
float pxPerUnit(chain::ArpLane lane) {
    switch (lane) {
    case chain::ArpLane::Velocity:
        return 1.f;
    case chain::ArpLane::Gate:
        return 0.6f;
    case chain::ArpLane::Octave:
        return 12.f;
    case chain::ArpLane::Move:
    default:
        return 7.f;
    }
}

/// "80%", "+2", "−1" for a Pattern value, as its row shows it.
std::string stepText(chain::ArpLane lane, float v) {
    if (lane == chain::ArpLane::Velocity || lane == chain::ArpLane::Gate)
        return std::to_string(int(std::lround(v))) + "%";
    int n = int(std::lround(v));
    return n > 0 ? "+" + std::to_string(n) : n < 0 ? "\xE2\x88\x92" + std::to_string(-n) : "0";
}

/// The line a Pattern edit starts from: the device's own, or for one still on the line made from the held notes, a
/// whole line its dice writes, so the grid is never empty.
std::vector<uint8_t> lineToEdit(const Device& d) {
    if (!d.line.empty())
        return d.line;
    return chain::generatedLine(uint64_t(variationNumber(d.variation)) * 0x9E3779B97F4A7C15ull + d.id.value,
                                chain::kMaxLineSteps);
}

/// A device's setting `k` as its choice or number, in the setting's own units.
float valueOf(const Device& d, int k) {
    const devices::ParamInfo* info = devices::paramInfo(d.type, k);
    return info && size_t(k) < d.params.size() ? devices::display(*info, d.params[size_t(k)]) : 0;
}

/// Whether a device plays by chance now, so its header shows the dice (docs/DECISIONS.md §163).
bool rollsDice(const Device& d) {
    using namespace chain;
    switch (d.type) {
    case DeviceType::Random:
    case DeviceType::Humanize:
        return true;
    case DeviceType::Velocity:
        return valueOf(d, knob::kRandom) > 0;
    case DeviceType::Arpeggiator: {
        ArpPattern p = ArpPattern(int(std::lround(valueOf(d, knob::kPattern))));
        return p == ArpPattern::Random || p == ArpPattern::RandomOther || p == ArpPattern::RandomOnce ||
               p == ArpPattern::Shuffle || p == ArpPattern::Walk || p == ArpPattern::Pattern;
    }
    default:
        return false;
    }
}

/// Whether a device is an Arpeggiator on Pattern: its card shows the line's grid instead of its pictures.
bool onPattern(const Device& d) {
    return d.type == DeviceType::Arpeggiator &&
           chain::ArpPattern(int(std::lround(valueOf(d, chain::knob::kPattern)))) == chain::ArpPattern::Pattern;
}

/// What the chance button says for an Arpeggiator whose line the user wrote; nullptr for anything else.
const char* ownLine(const Device& d) { return d.line.empty() || d.variation < 1 ? nullptr : "Custom"; }

/// What Copy holds: shared by every Roll in the patch, so a copy pastes into another Roll too.
struct StripClipboard {
    std::vector<Device> devices;
    std::vector<Modulator> modulators, songModulators;
    std::string label;
};
StripClipboard& stripClipboard() {
    static StripClipboard clipboard;
    return clipboard;
}

/// A fold arrow: a small triangle centred on `m`, pointing left (fold) or right (open).
void drawFoldArrow(NVGcontext* vg, Vec m, bool left, NVGcolor color) {
    nvgBeginPath(vg);
    if (left) {
        nvgMoveTo(vg, m.x + 2, m.y - 3.5f);
        nvgLineTo(vg, m.x - 2.5f, m.y);
        nvgLineTo(vg, m.x + 2, m.y + 3.5f);
    } else {
        nvgMoveTo(vg, m.x - 2, m.y - 3.5f);
        nvgLineTo(vg, m.x + 2.5f, m.y);
        nvgLineTo(vg, m.x - 2, m.y + 3.5f);
    }
    nvgClosePath(vg);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

/// Whether a modulator is a Macro: its row is a fader.
bool isMacro(const Modulator& m) { return m.type == ModulatorType::Macro; }
ParamRef macroRef(const Modulator& m) { return {ParamRef::Kind::Modulator, m.id.value, 0}; }
static_assert(DeviceStrip::kCardHeight == mx::kDeviceCardHeader + mx::kDeviceTile + mx::kDeviceValueRow,
              "the strip's height follows the block's");
constexpr float kAddWidth = 96;  // "+ Add device" on an empty chain
constexpr float kAmountPx = 100; // dragging this far sets a modulation to its full amount
constexpr float kGrip = 11;      // the dots at a title row's left end, which say it can be dragged
constexpr float kChipDot = 15;   // the on/off dot at a playhead tab's left end
constexpr float kMotionJoin = 60;  // a Motion device's "+ Selected"
constexpr float kMotionLeave = 60; // its "− Selected"
constexpr float kMotionCount = 48; // and its "6 notes"
constexpr float kStubWidth = 150;  // the folded chain at its end
constexpr float kCaptionRoom = 24; // a caption with less room than this is left out

bool drawMappingBanner(NVGcontext* vg, EditorContext& ctx, float x, float y, float height, float maxWidth);

struct Row {
    ModulatorId id;
    ModulatorPlace place;
};

/// Every modulator the shown chain can use, as the list shows them: the song's, then the track's or (for a clip's own
/// chain) the clip's, then each device's in chain order, its playheads' branch devices right after it.
std::vector<Row> modulatorRows(const Song& song, const Track& t, ChainOwner owner) {
    std::vector<Row> rows;
    for (const Modulator& m : song.modulators)
        rows.push_back({m.id, {ModLevel::Song, TrackId(), DeviceId(), ClipId()}});
    const Clip* clip = owner.isClip() ? song.findClip(owner.clip) : nullptr;
    ClipId clipId = clip ? clip->id : ClipId();
    auto deviceRows = [&](const Device& d) {
        for (const Modulator& m : d.modulators)
            rows.push_back({m.id, {ModLevel::Device, t.id, d.id, clipId}});
    };
    if (clip)
        for (const Modulator& m : clip->modulators)
            rows.push_back({m.id, {ModLevel::Clip, t.id, DeviceId(), clip->id}});
    else
        for (const Modulator& m : t.modulators)
            rows.push_back({m.id, {ModLevel::Track, t.id, DeviceId(), ClipId()}});
    for (const Device& d : clip ? clip->devices : t.devices) {
        deviceRows(d);
        for (const Playhead& p : d.playheads)
            for (const Device& b : p.branch)
                deviceRows(b);
    }
    return rows;
}

/// A device's name as its card shows it: its own, or its type's when it has none.
std::string nameOf(const Device& d) { return d.name.empty() ? devices::deviceInfo(d.type).name : d.name; }

/// What a tag reads: its value's label, or for a step order its order and step size, or a channel set.
std::string tagLabel(DeviceStrip& strip, const DeviceStrip::TagRef& t, const tags::Values& v) {
    if (t.spec.family == Family::Channels)
        return tags::channelsText(v.channels);
    const tags::ValueList& list = strip.listOf(t);
    int i = strip.indexOf(t);
    if (i < 0 || i >= list.size())
        return "";
    if (t.spec.family == Family::Direction && i >= 4) {
        const std::vector<std::string>& steps = playheads::orderStepNames();
        return list.labels[size_t(i)] + " " +
               steps[size_t(std::clamp(int(std::lround(v[playheads::knob::kOrderStep])), 0, int(steps.size()) - 1))];
    }
    return list.labels[size_t(i)];
}

/// Whether modulator `id` moves the setting `ref` already.
bool movesAlready(const Song& song, ModulatorId id, const ParamRef& ref) {
    const Modulator* mod = findModulator(song, id);
    return !mod || std::any_of(mod->routes.begin(), mod->routes.end(), [&](const Modulation& r) {
        return r.kind == Modulation::Kind::Param && r.target == ref;
    });
}

// ---- Gestures -------------------------------------------------------------------------------------------------

/// Dragging a tag left, right, up or down steps through its values; the picture follows and the engine plays it.
/// One undo step on release.
class TagDrag : public DragGesture {
  public:
    TagDrag(DeviceStrip& strip, EditorContext& ctx, DeviceStrip::TagRef t, Vec press)
        : strip(strip), ctx(ctx), t(t), list(strip.listOf(t)), press(press) {
        start = index = strip.indexOf(t);
        if (TesseraModule* m = ctx.module())
            if (const devices::ParamInfo* p = deviceActions::infoOf(m->song(), t.ref))
                info = *p;
    }
    void update(Vec pos, Modifiers mods) override {
        int n = std::max(1, list.size());
        float px = std::clamp(190.f / float(n), 2.5f, 14.f) * (mods.shift ? 3.f : 1.f);
        float d = (pos.x - press.x) - (pos.y - press.y);
        index = std::clamp(start + int(std::lround(d / px)), 0, n - 1);
        if (t.spec.family == Family::Direction) {
            strip.directionPreview = std::make_pair(t.ref.owner, index);
            return;
        }
        value = devices::normalize(info, list.values[size_t(index)]);
        strip.knobPreview = std::make_pair(t.ref, value);
        if (TesseraModule* m = ctx.module())
            m->holdKnob(t.ref, value);
    }
    void commit() override {
        if (t.spec.family == Family::Direction) {
            strip.directionPreview.reset();
            if (index != start)
                strip.setIndex(t, index);
            return;
        }
        TesseraModule* m = ctx.module();
        if (const AutomationEnvelope* lane = m ? m->recordingKnobLane(t.ref) : nullptr) {
            // Recording: the lane takes the move. In Latch and Write the setting stays where the hand left it until
            // the pass ends.
            strip.knobPreview.reset();
            if (lane->recordMode == AutoRecordMode::Touch)
                m->releaseKnob();
            return;
        }
        finish();
        if (index != start)
            strip.setTag(t, value);
    }
    void cancel() override {
        strip.directionPreview.reset();
        finish();
    }
    std::string readout() const override {
        return (t.spec.family == Family::Direction ? std::string("Direction") : std::string(info.name)) + "  " +
               (index >= 0 && index < list.size() ? list.labels[size_t(index)] : "");
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    void finish() {
        strip.knobPreview.reset();
        if (TesseraModule* m = ctx.module())
            m->releaseKnob();
    }
    DeviceStrip& strip;
    EditorContext& ctx;
    DeviceStrip::TagRef t;
    tags::ValueList list;
    devices::ParamInfo info{""};
    Vec press;
    int start = 0, index = 0;
    float value = 0;
};

/// Mapping: dragging a lit tag sets how far the modulator moves it (up positive, down negative).
class AmountDrag : public DragGesture {
  public:
    AmountDrag(DeviceStrip& strip, EditorContext& ctx, ModulatorId mod, ParamRef ref, Vec press)
        : strip(strip), ctx(ctx), mod(mod), ref(ref), press(press) {
        if (TesseraModule* m = ctx.module())
            if (const Modulator* mm = findModulator(m->song(), mod))
                for (size_t k = 0; k < mm->routes.size(); k++)
                    if (mm->routes[k].kind == Modulation::Kind::Param && mm->routes[k].target == ref) {
                        index = int(k);
                        start = mm->routes[k].amount;
                    }
        amount = start;
    }
    void update(Vec pos, Modifiers mods) override {
        amount = std::clamp(start + (press.y - pos.y) / kAmountPx * (mods.shift ? 0.2f : 1.f), -1.f, 1.f);
        strip.amountPreview = std::make_pair(ref, amount);
    }
    void commit() override {
        strip.amountPreview.reset();
        TesseraModule* m = ctx.module();
        if (!m || amount == start)
            return;
        if (index >= 0) {
            m->perform(setRouteAmount(m->song(), mod, index, amount));
        } else if (std::fabs(amount) > 0.005f) {
            Modulation route;
            route.target = ref;
            route.amount = amount;
            m->perform(addRoute(m->song(), mod, route));
        }
    }
    void cancel() override { strip.amountPreview.reset(); }
    std::string readout() const override {
        char text[24];
        snprintf(text, sizeof(text), "%+.0f%%", double(amount) * 100);
        return text;
    }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    DeviceStrip& strip;
    EditorContext& ctx;
    ModulatorId mod;
    ParamRef ref;
    Vec press;
    int index = -1;
    float start = 0, amount = 0;
};

/// Dragging a Macro: its row sideways in an open section, its small fader up and down on a rail. It plays as it
/// moves and commits one undo step; armed and recording, the Macro's lane takes the move instead.
class MacroDrag : public DragGesture {
  public:
    MacroDrag(DeviceStrip& strip, EditorContext& ctx, ParamRef ref, std::string name, float start, float travel,
              bool upright, Vec press)
        : strip(strip), ctx(ctx), ref(ref), name(std::move(name)), start(start), value(start), travel(travel),
          upright(upright), press(press) {}
    void update(Vec pos, Modifiers mods) override {
        float moved = upright ? press.y - pos.y : pos.x - press.x;
        value = std::clamp(start + moved / std::max(10.f, travel) * (mods.shift ? 0.2f : 1.f), 0.f, 1.f);
        strip.knobPreview = std::make_pair(ref, value);
        if (TesseraModule* m = ctx.module())
            m->holdKnob(ref, value);
    }
    void commit() override {
        TesseraModule* m = ctx.module();
        if (const AutomationEnvelope* lane = m ? m->recordingKnobLane(ref) : nullptr) {
            strip.knobPreview.reset();
            if (lane->recordMode == AutoRecordMode::Touch)
                m->releaseKnob();
            return;
        }
        finish();
        if (value != start)
            deviceActions::setKnob(ctx, ref, value);
    }
    void cancel() override { finish(); }
    std::string readout() const override { return name + "  " + std::to_string(int(std::lround(value * 100))) + "%"; }
    CursorShape cursor() const override { return upright ? CursorShape::ResizeV : CursorShape::ResizeH; }

  private:
    void finish() {
        strip.knobPreview.reset();
        if (TesseraModule* m = ctx.module())
            m->releaseKnob();
    }
    DeviceStrip& strip;
    EditorContext& ctx;
    ParamRef ref;
    std::string name;
    float start, value, travel;
    bool upright;
    Vec press;
};

/// Dragging a device by its title: reorder, or with Ctrl a copy at the drop place.
class CardDrag : public DragGesture {
  public:
    CardDrag(DeviceStrip& strip, EditorContext& ctx, DeviceId id, std::vector<Rect> cards)
        : strip(strip), ctx(ctx), id(id), cards(std::move(cards)) {}
    void update(Vec pos, Modifiers mods) override {
        // Cards are in one row, left to right: count those before the pointer.
        int at = 0;
        for (const Rect& r : cards)
            if (pos.x > r.getCenter().x)
                at++;
        strip.dropIndex = at;
        copy = copy || mods.ctrl; // stays a copy once asked for, like note and clip drags
        strip.draggedDevice = copy ? 0 : id.value;
    }
    void commit() override {
        int at = strip.dropIndex;
        cancel();
        TesseraModule* m = ctx.module();
        if (!m || at < 0)
            return;
        ChainOwner to = deviceActions::shownChain(ctx);
        if (copy)
            m->perform(copyDevice(m->song(), id, to, at, m->ids()));
        else
            deviceActions::performChainEdit(ctx, moveDevice(m->song(), id, to, at));
    }
    void cancel() override {
        strip.dropIndex = -1;
        strip.draggedDevice = 0;
    }
    std::string readout() const override { return copy ? "Copy here" : "Move here"; }
    CursorShape cursor() const override { return CursorShape::Move; }
    bool autoScrollX() const override { return true; }

  private:
    DeviceStrip& strip;
    EditorContext& ctx;
    DeviceId id;
    std::vector<Rect> cards;
    bool copy = false;
};

/// Dragging a modulator row (or a dot on a folded rail) to another section moves it there; Ctrl copies it. The
/// sections it could land in light up and say what would happen, before the button is let go (§194).
class ModulatorDrag : public DragGesture {
  public:
    ModulatorDrag(DeviceStrip& strip, EditorContext& ctx, ModulatorId id) : strip(strip), ctx(ctx), id(id) {}
    void update(Vec pos, Modifiers mods) override {
        TesseraModule* m = ctx.module();
        DeviceStrip::ModulatorDragShown shown;
        shown.id = id.value;
        shown.pos = pos;
        shown.copy = mods.ctrl; // let go of Ctrl mid-drag and it is a move again
        shown.section = strip.sectionUnder(pos);
        if (std::optional<ModulatorPlace> place = strip.placeOfSection(shown.section); m && place)
            shown.landing = modulatorLanding(m->song(), id, *place);
        strip.modulatorDrag = shown;
    }
    void commit() override {
        std::optional<DeviceStrip::ModulatorDragShown> shown = strip.modulatorDrag;
        strip.modulatorDrag.reset();
        if (shown)
            strip.dropModulator(*shown);
    }
    void cancel() override { strip.modulatorDrag.reset(); }
    std::string readout() const override {
        const std::optional<DeviceStrip::ModulatorDragShown>& s = strip.modulatorDrag;
        if (!s || !s->section)
            return s && s->copy ? "Copy: drop it on a section" : "Move: drop it on a section";
        if (!s->landing.room)
            return "That section is full";
        if (s->landing.same && !s->copy)
            return "Already here";
        if (s->landing.lost > 0)
            return std::to_string(s->landing.lost) + (s->landing.lost == 1 ? " move" : " moves") +
                   " can't reach from here and will go";
        return s->copy ? "Copy here" : "Move here";
    }
    CursorShape cursor() const override { return CursorShape::Move; }

  private:
    DeviceStrip& strip;
    EditorContext& ctx;
    ModulatorId id;
};

/// Dragging in a Pattern value row. The first move decides what the drag does: up or down sets the pressed step
/// (and plays it); sideways on Gate makes that step longer or shorter (its bar grows to the right); sideways on the
/// other rows paints the pressed value over the steps passed, which up and down then move together. A click without
/// a drag steps the value: up on the cell's top half, down on its bottom half. One undo step on release.
class PatternDrag : public DragGesture {
  public:
    PatternDrag(DeviceStrip& strip, EditorContext& ctx, DeviceId device, chain::ArpLane lane, int column,
                PatternGeometry g, Vec press)
        : strip(strip), ctx(ctx), device(device), lane(lane), first(chain::arpLaneFirst(lane)), column(column), g(g),
          press(press) {
        start = value = strip.patternValue(device, first + column);
        painted = {column};
    }
    void update(Vec pos, Modifiers mods) override {
        Vec d = pos.minus(press);
        if (mode == Mode::Undecided) {
            if (d.norm() < kDecidePx)
                return;
            mode = std::fabs(d.x) > std::fabs(d.y) ? (lane == chain::ArpLane::Gate ? Mode::Longer : Mode::Paint)
                                                   : Mode::Value;
        }
        const devices::ParamInfo& info = arpInfo(first + column);
        float px = pxPerUnit(lane) * (mods.shift ? 3.f : 1.f);
        float v = mode == Mode::Longer ? start + d.x / px : start - d.y / px;
        if (lane == chain::ArpLane::Octave || lane == chain::ArpLane::Move)
            v = std::round(v);
        value = std::clamp(v, info.min, info.max);
        painted = {column};
        if (mode == Mode::Paint) {
            int col = g.columnAt(pos.x);
            for (int c = std::min(column, col); c <= std::max(column, col); c++)
                if (c != column)
                    painted.push_back(c);
        }
        strip.patternPreviewDevice = device.value;
        strip.stepPreview.clear();
        for (int c : painted)
            strip.stepPreview[first + c] = value;
        if (TesseraModule* m = ctx.module())
            m->holdKnob({ParamRef::Kind::Device, device.value, uint16_t(first + column)},
                        devices::normalize(info, value));
    }
    void commit() override {
        finish();
        if (mode == Mode::Undecided) {
            // A click: one step up on the top half, down on the bottom half.
            const devices::ParamInfo& info = arpInfo(first + column);
            float step = lane == chain::ArpLane::Velocity ? 10.f : lane == chain::ArpLane::Gate ? 25.f : 1.f;
            bool up = press.y < g.laneCell(int(lane), column).getCenter().y;
            value = std::clamp(start + (up ? step : -step), info.min, info.max);
        }
        if (painted.size() == 1 && value == start)
            return;
        std::vector<std::pair<int, float>> settings;
        for (int c : painted)
            settings.push_back({first + c, value});
        strip.commitPattern(device, settings, std::string(arpInfo(first + column).name));
    }
    void cancel() override { finish(); }
    std::string readout() const override {
        if (mode == Mode::Undecided)
            return {};
        std::string text = arpInfo(first + column).name;
        if (painted.size() > 1)
            text = std::to_string(painted.size()) + " steps";
        return text + "  " + stepText(lane, value);
    }
    CursorShape cursor() const override {
        return mode == Mode::Longer || mode == Mode::Paint ? CursorShape::ResizeH : CursorShape::ResizeV;
    }

  private:
    enum class Mode { Undecided, Value, Longer, Paint };
    static constexpr float kDecidePx = 4; // how far the pointer goes before the drag knows which way it goes
    /// Drops the drawn preview and lets go of the held knob.
    void finish() {
        strip.stepPreview.clear();
        if (TesseraModule* m = ctx.module())
            m->releaseKnob();
    }
    DeviceStrip& strip;
    EditorContext& ctx;
    DeviceId device;
    chain::ArpLane lane;
    int first, column;
    PatternGeometry g;
    Vec press;
    Mode mode = Mode::Undecided;
    float start = 0, value = 0;
    std::vector<int> painted;
};

/// Painting a Pattern note row: the pressed cell flips (lit or cleared) and every cell of that row the pointer passes
/// takes the same state, so a drag lights or clears a run. A click flips one cell. One undo step on release. On a
/// line not yet written (`first`), the dice fills the rest and the painted steps play only the painted note.
class PatternNoteDrag : public DragGesture {
  public:
    PatternNoteDrag(DeviceStrip& strip, DeviceId device, int note, int column, PatternGeometry g,
                    std::vector<uint8_t> line, bool first)
        : strip(strip), device(device), note(note), from(column), to(column), g(g), base(std::move(line)),
          seed(rack::random::u64()), first(first) {
        lit = first || !chain::stepHas(stepAt(column), note);
        show();
    }
    void update(Vec pos, Modifiers) override {
        to = g.columnAt(pos.x);
        show();
    }
    void commit() override {
        strip.lineDraft.reset();
        strip.commitLine(device, painted(), lit ? "Pattern notes on" : "Pattern notes off");
    }
    void cancel() override { strip.lineDraft.reset(); }
    std::string readout() const override {
        int n = std::abs(to - from) + 1;
        return "Note " + std::to_string(note) + (lit ? " on" : " off") +
               (n > 1 ? ", " + std::to_string(n) + " steps" : std::string());
    }
    CursorShape cursor() const override { return CursorShape::Hand; }

  private:
    /// Step `k` of the line before the drag; past its end, the step the dice would write there.
    uint8_t stepAt(int k) const {
        return k < int(base.size()) ? base[size_t(k)] : chain::generatedLineStep(seed, k);
    }
    /// The line with the run painted: long enough to reach the run, which it lights or clears.
    std::vector<uint8_t> painted() const {
        std::vector<uint8_t> line = base;
        int last = std::max(from, to);
        while (int(line.size()) <= last)
            line.push_back(stepAt(int(line.size())));
        uint8_t bit = chain::stepOf(note);
        for (int k = std::min(from, to); k <= last; k++)
            line[size_t(k)] = first ? bit : lit ? uint8_t(line[size_t(k)] | bit) : uint8_t(line[size_t(k)] & ~bit);
        return line;
    }
    void show() { strip.lineDraft = std::make_pair(device.value, painted()); }
    DeviceStrip& strip;
    DeviceId device;
    int note, from, to;
    PatternGeometry g;
    std::vector<uint8_t> base;
    uint64_t seed;
    bool first;
    bool lit = true;
};

/// Dragging how long a Pattern row is. On its end line the row ends at the step under the pointer; on its length
/// number at the right it starts from the length it has and moves a step per cell the pointer moves, so a press on
/// the number never jumps to 16. One undo step on release.
class PatternLengthDrag : public DragGesture {
  public:
    PatternLengthDrag(DeviceStrip& strip, DeviceId device, int row, PatternGeometry g, int length, Vec press,
                      bool fromNumber)
        : strip(strip), device(device), row(row), g(g), start(length), length(length), press(press),
          fromNumber(fromNumber) {}
    void update(Vec pos, Modifiers) override {
        if (fromNumber)
            length = std::clamp(start + int(std::lround((pos.x - press.x) / g.cellW)), 1, chain::kMaxLineSteps);
        else
            length = pos.x < g.cellsX() ? 1 : g.columnAt(pos.x) + 1;
        strip.patternPreviewDevice = device.value;
        strip.lengthPreview = std::make_pair(row, length);
    }
    void commit() override {
        strip.lengthPreview.reset();
        if (length != start)
            strip.setPatternLength(device, row, length);
    }
    void cancel() override { strip.lengthPreview.reset(); }
    std::string readout() const override {
        static const char* const kRows[] = {"Notes", "Vel", "Gate", "Oct", "Move"};
        return std::string(kRows[row + 1]) + "  " + std::to_string(length) + (length == 1 ? " step" : " steps");
    }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    DeviceStrip& strip;
    DeviceId device;
    int row;
    PatternGeometry g;
    int start, length;
    Vec press;
    bool fromNumber;
};

} // namespace

/// A Pattern value row's setting for every step, as a cell's: what dragging or clicking the row's name changes.
static DeviceStrip::TagRef rowSetting(DeviceId device, chain::ArpLane lane, NVGcolor tint) {
    int knob = chain::arpLaneShift(lane);
    bool percent = lane == chain::ArpLane::Velocity || lane == chain::ArpLane::Gate;
    return {{ParamRef::Kind::Device, device.value, uint16_t(knob)},
            DeviceType::Arpeggiator,
            {knob, Family::Number, tags::settingIcon(DeviceType::Arpeggiator, knob), 1, percent ? 5.f : 1.f},
            tint};
}

// ---- Cached pictures ------------------------------------------------------------------------------------------

/// The pictures of the cards on show, each drawn once into its own framebuffer and redrawn only when what it shows
/// changes (a value, the tint, the scheme). A picture that keeps changing (a value a modulator moves, while playing)
/// is drawn straight to the screen instead, which costs less than repainting its framebuffer every frame, until it
/// has held still a while. Clipped to the chain, so pictures scrolled under the modulator list hide.
class TileLayer : public rack::widget::Widget {
  public:
    float clipLeft = 0;

    /// Marks every picture unused; show() marks the ones drawn this frame.
    void beginFrame() {
        for (auto& [key, t] : tiles)
            t->used = false;
    }

    /// Shows a picture in `rect`. `hash` sums up everything it draws.
    void show(uint64_t key, Rect rect, DeviceType type, int tile, const tags::Values& values, NVGcolor tint,
              float alpha, uint64_t hash) {
        float width = rect.size.x, height = rect.size.y;
        std::unique_ptr<Tile>& t = tiles[key];
        if (!t) {
            t = std::make_unique<Tile>();
            Tile* raw = t.get();
            t->layer = new CachedLayer([raw](NVGcontext* vg, Vec) {
                tiles::drawTile(vg, raw->type, raw->tile, raw->values, raw->width, raw->height, raw->tint);
            });
            addChild(t->layer);
        }
        t->used = true;
        t->alpha = alpha;
        if (t->busy > 0)
            t->busy--;
        if (t->hash != hash || t->width != width || t->height != height) {
            // Changed again soon after the last change: it is moving.
            t->busy = t->hash != ~uint64_t(0) && t->stillFor < kBusyFrames ? kBusyFrames : 0;
            t->stillFor = 0;
            t->hash = hash;
            t->type = type;
            t->tile = tile;
            t->values = values;
            t->tint = tint;
            t->width = width;
            t->height = height;
        } else {
            t->stillFor = std::min(t->stillFor + 1, kBusyFrames);
        }
        t->layer->box.pos = rect.pos;
        t->layer->setSize(rect.size);
        t->layer->setKey(hash);
    }

    /// Frees the pictures not shown this frame.
    void endFrame() {
        for (auto it = tiles.begin(); it != tiles.end();) {
            if (it->second->used) {
                ++it;
                continue;
            }
            removeChild(it->second->layer);
            delete it->second->layer;
            it = tiles.erase(it);
        }
    }

    void draw(const DrawArgs& args) override {
        nvgSave(args.vg);
        nvgIntersectScissor(args.vg, clipLeft, 0, box.size.x - clipLeft, box.size.y);
        for (auto& [key, t] : tiles) {
            nvgSave(args.vg);
            nvgGlobalAlpha(args.vg, t->alpha);
            if (t->busy > 0) {
                nvgTranslate(args.vg, t->layer->box.pos.x, t->layer->box.pos.y);
                nvgIntersectScissor(args.vg, 0, 0, t->width, t->height);
                tiles::drawTile(args.vg, t->type, t->tile, t->values, t->width, t->height, t->tint);
            } else {
                drawChild(t->layer, args);
            }
            nvgRestore(args.vg);
        }
        nvgRestore(args.vg);
    }

  private:
    struct Tile {
        CachedLayer* layer = nullptr;
        DeviceType type = DeviceType::Transpose;
        int tile = 0;
        tags::Values values;
        NVGcolor tint;
        float width = 0, height = 0, alpha = 1;
        uint64_t hash = ~uint64_t(0);
        bool used = false;
        int busy = 0;     // frames left to draw it straight to the screen
        int stillFor = 0; // frames since it last changed, up to kBusyFrames
    };
    static constexpr int kBusyFrames = 30;
    std::map<uint64_t, std::unique_ptr<Tile>> tiles;
};

DeviceStrip::DeviceStrip(EditorContext& ctx) : InteractiveView(ctx) {
    // Under the pictures, the pictures, then the tags on them.
    chainLayer = new CachedLayer([this](NVGcontext* vg, Vec) { paintChain(vg); });
    addChild(chainLayer);
    tileLayer = new TileLayer;
    addChild(tileLayer);
    tagLayer = new CachedLayer([this](NVGcontext* vg, Vec) { paintTags(vg); });
    addChild(tagLayer);
    self = std::make_shared<DeviceStrip*>(this);
}

// ---- Values ---------------------------------------------------------------------------------------------------

const Track* DeviceStrip::track() { return deviceActions::track(ctx); }

const std::vector<Device>& DeviceStrip::chain() { return deviceActions::shownDevices(ctx); }

NVGcolor DeviceStrip::clipTint() {
    const Track* t = track();
    const Clip* clip = deviceActions::shownNoteClip(ctx);
    return t && clip ? theme::track(clip->shownColor(t->color)) : theme::colors().accent;
}

const tags::ValueList& DeviceStrip::listOf(const TagRef& t) {
    uint64_t key = (uint64_t(t.type) << 32) | (uint64_t(t.ref.kind) << 24) | (uint64_t(t.spec.family) << 16) |
                   uint64_t(t.ref.param);
    auto it = lists.find(key);
    if (it == lists.end())
        it = lists.emplace(key, tags::valueList(t.type, t.spec)).first;
    return it->second;
}

float DeviceStrip::shownValue(const ParamRef& ref) {
    if (knobPreview && knobPreview->first == ref)
        return knobPreview->second;
    TesseraModule* m = ctx.module();
    const float* stored = m ? findParam(m->song(), ref) : nullptr;
    if (!stored)
        return 0;
    if (modulationsOn(m->song(), ref) > 0 || m->automated(ref))
        return m->liveKnob(ref);
    return *stored;
}

int DeviceStrip::indexOf(const TagRef& t) {
    const tags::ValueList& list = listOf(t);
    if (t.spec.family == Family::Direction) {
        if (directionPreview && directionPreview->first == t.ref.owner)
            return directionPreview->second;
        const devices::ParamInfo* dir = devices::playheadParamInfo(playheads::knob::kDirection);
        const devices::ParamInfo* order = devices::playheadParamInfo(playheads::knob::kOrder);
        ParamRef o = t.ref;
        o.param = uint16_t(playheads::knob::kOrder);
        int ord = int(std::lround(devices::display(*order, shownValue(o))));
        return ord > 0 ? std::min(3 + ord, tags::kDirectionValues - 1)
                       : int(std::lround(devices::display(*dir, shownValue(t.ref))));
    }
    TesseraModule* m = ctx.module();
    const devices::ParamInfo* info = m ? deviceActions::infoOf(m->song(), t.ref) : nullptr;
    if (!info || list.values.empty())
        return 0;
    return list.nearest(devices::display(*info, shownValue(t.ref)));
}

void DeviceStrip::setIndex(const TagRef& t, int index) {
    TesseraModule* m = ctx.module();
    const tags::ValueList& list = listOf(t);
    if (!m || list.values.empty())
        return;
    index = std::clamp(index, 0, list.size() - 1);
    if (t.spec.family == Family::Direction) {
        using namespace playheads::knob;
        if (index < 4)
            deviceActions::setPlayheadValues(ctx, PlayheadId(t.ref.owner), {{kDirection, float(index)}, {kOrder, 0}},
                                             "Set direction");
        else
            deviceActions::setPlayheadValues(ctx, PlayheadId(t.ref.owner), {{kOrder, float(index - 3)}}, "Set order");
        return;
    }
    const devices::ParamInfo* info = deviceActions::infoOf(m->song(), t.ref);
    const float* stored = findParam(m->song(), t.ref);
    if (!info || !stored)
        return;
    float n = devices::normalize(*info, list.values[size_t(index)]);
    if (n != *stored)
        setTag(t, n);
}

void DeviceStrip::setTag(const TagRef& t, float value) {
    // The settings of a written line first need the line: until then the Arpeggiator makes one from the held notes.
    if (t.type == DeviceType::Arpeggiator && t.ref.kind == ParamRef::Kind::Device &&
        t.ref.param >= chain::knob::kArpMoveUnit) {
        const devices::ParamInfo& info = arpInfo(t.ref.param);
        commitPattern(DeviceId(t.ref.owner), {{int(t.ref.param), devices::display(info, value)}}, info.name);
        return;
    }
    deviceActions::setKnob(ctx, t.ref, value);
}

uint16_t DeviceStrip::channelsOf(const Device& d) const {
    if (channelPreview && channelPreview->first == d.id.value && tagPanelOpen())
        return channelPreview->second;
    const devices::ParamInfo* info = devices::paramInfo(d.type, chain::knob::kChannel);
    if (!info || d.params.size() <= size_t(chain::knob::kChannel))
        return 0;
    return uint16_t(std::lround(devices::display(*info, d.params[size_t(chain::knob::kChannel)])));
}

void DeviceStrip::setChannels(DeviceId id, uint16_t mask) {
    TesseraModule* m = ctx.module();
    const Device* d = m ? findDevice(m->song(), id) : nullptr;
    const devices::ParamInfo* info = d ? devices::paramInfo(d->type, chain::knob::kChannel) : nullptr;
    if (!info)
        return;
    deviceActions::setKnob(ctx, {ParamRef::Kind::Device, id.value, uint16_t(chain::knob::kChannel)},
                           devices::normalize(*info, float(mask)));
}

tags::Values DeviceStrip::valuesOf(const Device& d, const Playhead* playhead) {
    tags::Values v;
    const std::vector<float>& params = playhead ? playhead->params : d.params;
    ParamRef::Kind kind = playhead ? ParamRef::Kind::Playhead : ParamRef::Kind::Device;
    uint64_t owner = playhead ? playhead->id.value : d.id.value;
    for (size_t k = 0; k < params.size() && k < v.v.size(); k++) {
        const devices::ParamInfo* info =
            playhead ? devices::playheadParamInfo(int(k)) : devices::paramInfo(d.type, int(k));
        if (info)
            v.v[k] = devices::display(*info, params[k]);
    }
    // Settings on tags read as their tags do: previewed, live, snapped to the tag's steps.
    for (const tags::TileSpec& tile : tags::tilesOf(d.type))
        for (const tags::TagSpec& spec : tile.tags) {
            if (spec.family == Family::Channels || spec.param < 0 || spec.param >= int(v.v.size()))
                continue;
            TagRef t{{kind, owner, uint16_t(spec.param)}, d.type, spec, nvgRGBf(0, 0, 0)};
            const tags::ValueList& list = listOf(t);
            int i = indexOf(t);
            if (spec.family == Family::Direction) {
                v.v[size_t(playheads::knob::kDirection)] = i < 4 ? float(i) : 0.f;
                v.v[size_t(playheads::knob::kOrder)] = i < 4 ? 0.f : float(i - 3);
            } else if (i >= 0 && i < list.size()) {
                v.v[size_t(spec.param)] = list.values[size_t(i)];
            }
        }
    if (d.type == DeviceType::NoteFilter)
        v.channels = channelsOf(d);
    if (d.type == DeviceType::Scale && ctx.module()) {
        // The key it works in when it follows the clip or the song.
        const Song& song = ctx.module()->song();
        ScaleRef key = song.scale;
        if (const Track* t = track())
            if (const Clip* clip = song.findClip(clipActions::shownClip(ctx, *t)))
                if (clip->scaleOverride && v.i(chain::knob::kKeyFrom) == int(chain::KeyFrom::Clip))
                    key = *clip->scaleOverride;
        Scale s = resolveScale(key, song.customScales);
        v.keyRoot = s.root();
        v.keyMask = s.mask();
    }
    return v;
}

std::optional<NVGcolor> DeviceStrip::modulatorColorOn(const ParamRef& ref) {
    TesseraModule* m = ctx.module();
    if (!m)
        return std::nullopt;
    std::optional<NVGcolor> color;
    forEachModulator(m->song(), [&](const Modulator& mod, const ModulatorPlace&) {
        if (color)
            return;
        for (const Modulation& r : mod.routes)
            if (r.kind == Modulation::Kind::Param && r.target == ref)
                color = deviceActions::colorOf(mod.id);
    });
    return color;
}

std::vector<DeviceStrip::Span> DeviceStrip::spansOn(const ParamRef& ref) {
    std::vector<Span> out;
    TesseraModule* m = ctx.module();
    const float* stored = m ? findParam(m->song(), ref) : nullptr;
    if (!stored)
        return out;
    const Song& song = m->song();
    for (const FoundLane& f : lanesTurning(song, ref)) {
        if (f.lane->points.empty())
            continue;
        float lo = 1, hi = 0;
        for (const AutoPoint& p : f.lane->points) {
            lo = std::min(lo, p.value);
            hi = std::max(hi, p.value);
        }
        out.push_back({lo, hi, deviceActions::laneColor(song, f), f.lane->name.empty() ? "Its lane" : f.lane->name});
    }
    // Modulations reach from where the setting is (as set, or as its lane has it).
    float base = m->automated(ref) ? m->knobBase(ref) : *stored;
    bool previewed = false;
    forEachModulator(song, [&](const Modulator& mod, const ModulatorPlace&) {
        for (const Modulation& r : mod.routes) {
            if (r.kind != Modulation::Kind::Param || !(r.target == ref))
                continue;
            float amount = r.amount;
            if (amountPreview && amountPreview->first == ref && mod.id.value == ctx.mappingModulator) {
                amount = amountPreview->second;
                previewed = true;
            }
            float a = base, b = base + amount;
            if (mod.type == ModulatorType::Curve && !mod.points.empty()) {
                // A curve's 0.5 is no change; its points reach both ways.
                float lo = 1, hi = 0;
                for (const AutoPoint& p : mod.points) {
                    lo = std::min(lo, p.value);
                    hi = std::max(hi, p.value);
                }
                a = base + amount * (2 * lo - 1);
                b = base + amount * (2 * hi - 1);
            } else if (mods::bipolar(mod.type, mod.params.data())) {
                a = base - amount;
            }
            out.push_back({std::clamp(std::min(a, b), 0.f, 1.f), std::clamp(std::max(a, b), 0.f, 1.f),
                           deviceActions::colorOf(mod.id), mod.name});
        }
    });
    if (amountPreview && amountPreview->first == ref && !previewed)
        out.push_back({std::clamp(std::min(base, base + amountPreview->second), 0.f, 1.f),
                       std::clamp(std::max(base, base + amountPreview->second), 0.f, 1.f),
                       deviceActions::colorOf(ModulatorId(ctx.mappingModulator)), ""});
    return out;
}

NVGcolor DeviceStrip::tintOf(const Device& d, int index) {
    if (d.type == DeviceType::Playheads)
        if (const Playhead* p = shownPlayhead(d))
            return theme::playheadColor(p->color);
    if (index >= kBranchBase)
        if (const Playhead* p = branchPlayhead())
            return theme::playheadColor(p->color);
    if (d.type == DeviceType::Motion)
        return theme::playheadColor(d.color);
    // A clip's own devices wear its colour; the track's wear the track's, so they read with its notes.
    if (deviceActions::shownChain(ctx).isClip())
        return clipTint();
    if (const Track* t = track())
        return theme::track(t->color);
    return theme::colors().accent;
}

// ---- Layout ---------------------------------------------------------------------------------------------------

float DeviceStrip::wantedHeight() {
    const Track* t = ctx.module() ? track() : nullptr;
    if (!t)
        return 0;
    if (deviceActions::stripOpen(ctx))
        return openHeight();
    // A short pane has the Devices tab beside Notes: the closed bar would only take the notes' room.
    if (paneRoom < openHeight() + kMinNotes)
        return 0;
    return chain().empty() && deviceActions::shownModulators(ctx).empty() && t->devices.empty() ? 0 : kClosedHeight;
}

float DeviceStrip::openHeight() {
    float card = kCardHeight;
    // Only what the song asks for counts: notes held while playing thin the rows instead, so the strip holds still.
    auto grow = [&](const Device& d, int index) {
        if (onPattern(d) && !cardFolded(d.id))
            card = std::max(card, PatternGeometry::heightFor(patternNotes(d, index, false)));
    };
    const std::vector<Device>& devices = chain();
    for (size_t i = 0; i < devices.size(); i++) {
        grow(devices[i], int(i));
        if (devices[i].type == DeviceType::Playheads)
            if (const Playhead* p = shownPlayhead(devices[i]))
                for (size_t k = 0; k < p->branch.size(); k++)
                    grow(p->branch[k], kBranchBase + int(k));
    }
    return card + 2 * kTop;
}

void DeviceStrip::layoutParts() {
    parts.clear();
    tagRefs.clear();
    tileNames.clear();
    pending.clear();
    const Track* t = track();
    if (!t)
        return;
    float h = box.size.y;
    // In a pane too short for it, first the room around the blocks goes, then their pictures shrink. With room left
    // that is too little for the notes, the blocks sit in the middle.
    float want = openHeight() - 2 * kTop;
    cardTop = std::max((h - want) / 2, 3.f);
    cardHeight = std::clamp(h - 2 * cardTop, mx::kDeviceCardHeader + mx::kDeviceValueRow, want);
    tileHeight = cardHeight - mx::kDeviceCardHeader - mx::kDeviceValueRow;
    if (!deviceActions::stripOpen(ctx) || squeezed()) {
        parts.push_back({Kind::ClosedBar, Rect(0, 0, box.size.x, h)});
        return;
    }
    const Song& song = ctx.module()->song();
    EditorState& st = ctx.state();
    sectionLabels.clear();
    sectionPlaces.clear();
    ModulatorPlace openPlace;
    const Modulator* openMod =
        st.openModulator ? findModulator(song, ModulatorId(st.openModulator), &openPlace) : nullptr;
    bool narrow = box.size.x < kNarrowStrip;
    ChainOwner owner = deviceActions::shownChain(ctx);
    const Clip* clip = deviceActions::shownNoteClip(ctx);
    const Clip* ownClip = owner.isClip() ? song.findClip(owner.clip) : nullptr;
    // A modulator opened on another track (a lane chip opens one) stays open for when that track is shown again.
    if (openMod && ((openPlace.level == ModLevel::Track && openPlace.track != t->id) ||
                    (openPlace.level == ModLevel::Clip && (!ownClip || openPlace.clip != ownClip->id))))
        openMod = nullptr;
    // A device's modulator opened from elsewhere: its device shows its modulators.
    if (openMod && openPlace.level == ModLevel::Device) {
        st.foldedDevices.erase(openPlace.device.value);
        st.deviceModsOpen[openPlace.device.value] = true;
    }
    float lx = kPadLeft, ltop = cardTop, lh = cardHeight;
    layoutRailWords(clip != nullptr, lh);
    float settingsWidth = openMod ? ModulatorPopover::widthFor(*openMod) : 0;
    bool settingsInChain = false;
    auto settingsAfter = [&](ModLevel level) {
        lx += kLeftGap;
        if (!openMod || openPlace.level != level)
            return;
        // Beside its section while the chain keeps some room; in a narrow pane at the chain's start, to scroll with it.
        if (box.size.x - lx - settingsWidth < kMinChain) {
            settingsInChain = true;
            // The section right before the chain keeps them against it, until the chain is scrolled.
            if (level != ModLevel::Song)
                lx -= kLeftGap;
            return;
        }
        // Against its list: they are one block.
        lx -= kLeftGap;
        parts.push_back({Kind::Settings, Rect(lx, ltop, settingsWidth, lh), -1, -1, openMod->id.value});
        parts.back().fixed = true;
        lx += settingsWidth + kLeftGap;
    };
    // The song's section: the same on every track.
    SectionSpec songSpec;
    songSpec.place = {ModLevel::Song, TrackId(), DeviceId(), ClipId()};
    for (const Modulator& m : song.modulators)
        songSpec.mods.push_back(&m);
    songSpec.label = "Song";
    songSpec.railLabel = "SONG";
    songSpec.key = kSongSection;
    bool songHolds = openMod && openPlace.level == ModLevel::Song;
    bool songOpen = (narrow ? st.songModsOpenNarrow : st.songModsOpen) || songHolds;
    lx += layoutSection(songSpec, lx, ltop, lh, songOpen);
    settingsAfter(ModLevel::Song);
    // Which devices the shown clip plays through: an upright switch, TRACK over CLIP.
    if (clip) {
        Rect sw(lx, ltop, kSwitchWidth, lh);
        float half = sw.size.y / 2;
        parts.push_back({Kind::SourceTrack, Rect(sw.pos.x, sw.pos.y, sw.size.x, half), -1, -1, clip->id.value});
        parts.back().fixed = true;
        parts.push_back({Kind::SourceOwn, Rect(sw.pos.x, sw.pos.y + half, sw.size.x, half), -1, -1, clip->id.value});
        parts.back().fixed = true;
        lx += kSwitchWidth + kLeftGap;
    }
    // The track's section, or the clip's while it plays its own devices.
    SectionSpec trackSpec;
    if (ownClip) {
        trackSpec.place = {ModLevel::Clip, t->id, DeviceId(), ownClip->id};
        for (const Modulator& m : ownClip->modulators)
            trackSpec.mods.push_back(&m);
        trackSpec.label = "Clip";
        trackSpec.railLabel = "CLIP";
    } else {
        trackSpec.place = {ModLevel::Track, t->id, DeviceId(), ClipId()};
        for (const Modulator& m : t->modulators)
            trackSpec.mods.push_back(&m);
        trackSpec.label = "Track";
        trackSpec.railLabel = "TRACK";
    }
    trackSpec.key = kTrackSection;
    ModLevel trackLevel = trackSpec.place.level;
    bool trackHolds = openMod && openPlace.level == trackLevel;
    bool trackOpen = (narrow ? st.trackModsOpenNarrow : st.trackModsOpen) || trackHolds;
    lx += layoutSection(trackSpec, lx, ltop, lh, trackOpen);
    settingsAfter(trackLevel);

    chainLeft = lx - 2;
    float x = chainLeft - scrollX + 2;
    float top = cardTop;
    if (settingsInChain) {
        parts.push_back({Kind::Settings, Rect(x, top, settingsWidth, cardHeight), -1, -1, openMod->id.value});
        x += settingsWidth + kLeftGap;
    }
    const std::vector<Device>& devices = chain();
    float mid = top + cardHeight / 2;
    // The + before a block: adds a device there.
    auto insert = [&](int index) {
        parts.push_back(
            {Kind::Insert, Rect(x, mid - mx::kDeviceInsertTall / 2, mx::kDeviceInsert, mx::kDeviceInsertTall), index});
        x += mx::kDeviceInsert;
    };
    for (size_t i = 0; i < devices.size(); i++) {
        const Device& d = devices[i];
        insert(int(i));
        x = layoutCard(d, int(i), x, top, tintOf(d, int(i)));
        if (d.type != DeviceType::Playheads)
            continue;
        const Playhead* p = shownPlayhead(d);
        if (!p)
            continue;
        // The shown playhead's own devices: a frame in its colour, or a slim dashed slot when it has none.
        x += mx::kDeviceLink;
        Rect frame(x, top, mx::kDeviceSlot, cardHeight);
        if (p->branch.empty()) {
            parts.push_back({Kind::Slot, frame, -1, -1, p->id.value});
            x += mx::kDeviceSlot;
            continue;
        }
        x += mx::kDeviceSpine;
        for (size_t k = 0; k < p->branch.size(); k++) {
            if (k > 0)
                insert(kBranchBase + int(k));
            x = layoutCard(p->branch[k], kBranchBase + int(k), x, top, theme::playheadColor(p->color));
        }
        parts.push_back({Kind::FramePlus,
                         Rect(x + 1, mid - mx::kDeviceInsertTall / 2, mx::kDeviceInsert, mx::kDeviceInsertTall), -1, -1,
                         p->id.value});
        x += mx::kDeviceInsert + 2;
        frame.size.x = x - frame.pos.x;
        parts.push_back({Kind::Frame, frame, -1, -1, p->id.value});
    }
    x += 8;
    float add = devices.empty() ? kAddWidth : mx::kDeviceEnd;
    parts.push_back({Kind::AddTile, Rect(x, mid - mx::kDeviceInsertTall / 2, add, mx::kDeviceInsertTall)});
    x += add + 8;
    // The chain not shown, folded: the track's while the clip plays its own, or the clip's kept one.
    if (clip && clip->hasOwnChain) {
        x += 6;
        parts.push_back({Kind::ChainStub, Rect(x, top, kStubWidth, cardHeight), -1, -1, clip->id.value});
        x += kStubWidth + 8;
    }
    contentWidth = x + scrollX - chainLeft;
    showTiles();
    // Settings that just opened scroll into view; after that the chain stays where the user puts it.
    uint64_t opened = openMod ? openMod->id.value : 0;
    if (opened != revealedModulator) {
        revealedModulator = opened;
        for (const Part& p : parts)
            if (p.kind == Kind::Settings && !p.fixed) {
                // On a device the rows they stand beside stay in view too.
                float start = p.rect.pos.x - (p.device >= 0 ? mx::kDeviceList : 0);
                float right = p.rect.getRight() + kLeftGap - box.size.x, left = start - chainLeft - kLeftGap;
                if (right > 0 || left < 0)
                    scrollX = std::max(0.f, scrollX + (left < 0 ? left : std::min(right, left)));
            }
    }
}

void DeviceStrip::showTiles() {
    for (const Part& p : parts) {
        if (p.kind != Kind::Tile)
            continue;
        for (const PendingTile& t : pending)
            if (t.device == p.device && t.tile == p.tile)
                tileLayer->show(t.key, p.rect, t.type, t.tile, t.values, t.tint, t.alpha, t.hash);
    }
    pending.clear();
}

float DeviceStrip::layoutTile(const Device& d, int index, float x, float top, const TileAt& at) {
    float w = mx::deviceCell(at.spec->units());
    Rect picture(x, top + mx::kDeviceCardHeader, w, tileHeight);
    float cx = x, cy = picture.getBottom() + mx::kDeviceTagTop;
    for (size_t k = 0; k < at.spec->tags.size(); k++) {
        const tags::TagSpec& s = at.spec->tags[k];
        TagRef t{{at.kind, at.owner, uint16_t(s.param)}, d.type, s, at.tint};
        pushTag(t, Rect(cx, cy, mx::deviceCell(s.units), mx::kDeviceTag), index, k == 0, k + 1 == at.spec->tags.size(),
                tags::dimmed(d.type, s.param, at.values));
        cx += float(s.units) * mx::kDeviceUnit;
    }
    if (tileHeight >= kMinTile) {
        Part tile{Kind::Tile, picture, index, -1, d.id.value};
        tile.tile = at.tile;
        tile.tag = int(tileNames.size());
        tileNames.push_back(at.spec->name);
        parts.push_back(tile);
        pending.push_back({index, at.tile,
                           at.owner * 8 + uint64_t(at.tile) + (at.kind == ParamRef::Kind::Playhead ? 4 : 0),
                           hashMix(at.hash, double(at.tile) + w + 4096.0 * tileHeight), d.type, at.values, at.tint,
                           d.on ? 1.f : 0.4f});
        // A device with one picture says what it does in the picture; with more, each picture has its name there.
        if (!at.spec->name[0])
            parts.push_back({Kind::Caption, Rect(x + 5, picture.pos.y + 3, w - 9, 11), index, 1, d.id.value});
    }
    return x + w;
}

float DeviceStrip::layoutTiles(const Device& d, int index, float x, float top, ParamRef::Kind kind, uint64_t owner,
                               const tags::Values& values, NVGcolor tint) {
    // Each setting's hash, so a picture only redraws when what it shows changed.
    uint64_t hash = 1469598103934665603ull;
    for (float f : values.v)
        hash = hashMix(hash, double(f));
    hash = hashMix(hash, double(values.channels) + 65536.0 * values.keyRoot + 1e6 * values.keyMask);
    for (const tags::LineNote& n : values.line)
        hash =
            hashMix(hashMix(hash, double(n.step) + 32.0 * double(n.pitch)), double(n.gate) + 8.0 * double(n.velocity));
    hash = hashMix(hash, double(tint.r) + 3 * double(tint.g) + 9 * double(tint.b));
    noteCaption(d, values, hash);
    if (onPattern(d))
        return layoutTile(d, index, x, top, {&tags::patternTile(), tiles::kLineTile, kind, owner, values, tint, hash});
    const std::vector<tags::TileSpec>& specs = tags::tilesOf(d.type);
    for (size_t k = 0; k < specs.size(); k++)
        x = layoutTile(d, index, x + (k > 0 ? mx::kDeviceTileGap : 0), top,
                       {&specs[k], int(k), kind, owner, values, tint, hash});
    return x;
}

void DeviceStrip::pushTag(const TagRef& t, Rect r, int index, bool first, bool last, bool dim) {
    Part part{t.spec.family == Family::Toggle ? Kind::Switch : Kind::Tag, r, index, t.ref.param, t.ref.owner};
    part.tag = int(tagRefs.size());
    part.first = first;
    part.last = last;
    part.dim = dim;
    // An automated setting wears an "A" on its corner, which shows its lane; before the box so it wins.
    if (t.spec.family != Family::Channels && ctx.module()->automated(t.ref)) {
        Part badge = part;
        badge.kind = Kind::TagBadge;
        badge.rect = Rect(r.getRight() - 12, r.pos.y - 5, 14, 13);
        parts.push_back(badge);
    }
    tagRefs.push_back(t);
    parts.push_back(part);
}

void DeviceStrip::noteCaption(const Device& d, const tags::Values& values, uint64_t hash) {
    Caption& c = captions[d.id.value];
    c.values = values;
    hash = hashMix(hash, double(d.on) + 2.0 * double(d.line.size()));
    if (c.hash == hash)
        return;
    c.hash = hash;
    c.shownWidth = -1;
    if (!d.on) {
        c.text = "Off";
        return;
    }
    if (onPattern(d)) {
        c.text = d.line.empty() ? "From the held notes" : std::to_string(d.line.size()) + " steps";
        return;
    }
    // The first picture's: what the device does. The others' show on hover.
    c.text = tags::caption(d.type, 0, values);
}

int DeviceStrip::patternNotes(const Device& d, int index, bool live) {
    TesseraModule* m = ctx.module();
    const Track* t = track();
    if (!m || !t)
        return 4;
    int most = 4;
    // A full step plays the whole chord, whatever its size: it doesn't ask for more rows.
    for (uint8_t step : d.line)
        if (step != chain::kFullStep)
            for (int row = chain::kMaxLineNotes; row > most; row--)
                if (chain::stepHas(step, row)) {
                    most = row;
                    break;
                }
    int heard = 0;
    if (live) {
        int& known = arpHeard[d.id.value];
        heard = known = std::max(known, m->arpHeld(d.id));
    }
    // What the clips send it only changes with an edit, and counting it goes through every note: kept until then.
    std::pair<uint64_t, int>& counted = arpNotesCounted[d.id.value];
    uint64_t revision = m->songRevision() + 1; // 0: not counted yet
    if (counted.first != revision) {
        const Song& song = m->song();
        ChainOwner owner = deviceActions::shownChain(ctx);
        const std::vector<Device>& devices = chain();
        std::vector<Device> before;
        if (index < kBranchBase) {
            before.assign(devices.begin(), devices.begin() + std::min<long>(index, long(devices.size())));
        } else {
            // In a playhead's own devices: the chain up to the Playheads card, then the branch up to this one.
            for (size_t i = 0; i < devices.size(); i++)
                if (const Playhead* p = devices[i].type == DeviceType::Playheads ? shownPlayhead(devices[i]) : nullptr) {
                    before.assign(devices.begin(), devices.begin() + long(i));
                    size_t k = std::min(size_t(index - kBranchBase), p->branch.size());
                    before.insert(before.end(), p->branch.begin(), p->branch.begin() + long(k));
                    break;
                }
        }
        counted = {revision, song.notesInto(*t, owner.isClip() ? song.findClip(owner.clip) : nullptr, before)};
    }
    return std::clamp(std::max({most, heard, counted.second}), 4, chain::kMaxLineNotes);
}

std::vector<tags::LineNote> DeviceStrip::lineOf(const Device& d) {
    std::vector<tags::LineNote> out;
    // On three notes a third and a fourth apart, and on up by octaves: what the rows mean without knowing the chord.
    auto height = [](int row) {
        const float steps[] = {0, 4, 7};
        return steps[row % 3] + 12.f * float(row / 3);
    };
    auto unit = chain::ArpMove(std::clamp(int(std::lround(patternValue(d.id, chain::knob::kArpMoveUnit))), 0, 2));
    const std::vector<uint8_t> line = lineToEdit(d);
    for (int k = 0; k < int(line.size()); k++) {
        auto value = [&](chain::ArpLane lane) {
            int length = std::max(1, int(std::lround(patternValue(d.id, chain::arpLaneSteps(lane)))));
            const devices::ParamInfo& info = arpInfo(chain::arpLaneFirst(lane));
            return std::clamp(patternValue(d.id, chain::arpLaneFirst(lane) + k % length) +
                                  patternValue(d.id, chain::arpLaneShift(lane)),
                              info.min, info.max);
        };
        float strong = value(chain::ArpLane::Velocity) / 100;
        if (strong <= 0)
            continue; // a rest
        float move = std::round(value(chain::ArpLane::Move));
        for (int row = 1; row <= chain::kMaxLineNotes; row++) {
            if (!chain::stepHas(line[size_t(k)], row) || (line[size_t(k)] == chain::kFullStep && row > 4))
                continue;
            int moved = unit == chain::ArpMove::Chord ? ((row - 1 + int(move)) % 4 + 4) % 4 : row - 1;
            float up = unit == chain::ArpMove::Chord ? 0 : unit == chain::ArpMove::Key ? move * 1.7f : move;
            out.push_back({k, height(moved) + up + 12 * std::round(value(chain::ArpLane::Octave)),
                           value(chain::ArpLane::Gate) / 100, strong});
        }
    }
    return out;
}

float DeviceStrip::layoutSection(const SectionSpec& spec, float x, float top, float height, bool open) {
    float w = open ? mx::kDeviceList : kRail;
    if (open) {
        layoutList(spec, Rect(x, top, w, height), -1);
        return w;
    }
    sectionPlaces[spec.key] = spec.place;
    Part section{Kind::ModSection, Rect(x, top, w, height), -1, int(spec.place.level), spec.place.device.value};
    section.tag = int(sectionLabels.size());
    section.fixed = true;
    section.section = spec.key;
    sectionLabels.push_back(railWords ? spec.railLabel : std::string());
    parts.push_back(section);
    layoutRail(spec, x, top, height);
    return w;
}

void DeviceStrip::layoutList(const SectionSpec& spec, Rect area, int device) {
    bool fixed = device < 0;
    auto push = [&](Kind kind, Rect r) {
        Part p{kind, r, device, int(spec.place.level), spec.place.device.value};
        p.fixed = fixed;
        p.section = spec.key;
        parts.push_back(p);
    };
    sectionPlaces[spec.key] = spec.place;
    push(Kind::ModSection, area);
    parts.back().tag = int(sectionLabels.size());
    sectionLabels.push_back(spec.label);
    float by = area.pos.y + (mx::kDeviceCardHeader - mx::kDeviceButton) / 2;
    if (fixed)
        push(Kind::ModFold, Rect(area.pos.x + 4, by, mx::kDeviceButton, mx::kDeviceButton));
    push(Kind::AddModulator, Rect(area.getRight() - mx::kDeviceButton - 4, by, mx::kDeviceButton, mx::kDeviceButton));
    layoutRows(spec,
               Rect(area.pos.x, area.pos.y + mx::kDeviceCardHeader, area.size.x, area.size.y - mx::kDeviceCardHeader),
               device, fixed);
}

void DeviceStrip::layoutRows(const SectionSpec& spec, Rect area, int device, bool fixed) {
    // Three rows in a block; a low one keeps whole rows.
    float tall = mx::kDeviceRow, seen = std::max(1.f, std::floor((area.size.y + 0.5f) / tall)) * tall;
    float& scroll = sectionScroll[spec.key];
    scroll = std::clamp(scroll, 0.f, std::max(0.f, float(spec.mods.size()) * tall - seen));
    // A whole row at a time, so none is ever cut.
    float first = std::round(scroll / tall);
    listsShown[spec.key] = {first, seen / tall, float(spec.mods.size())};
    float y = area.pos.y - first * tall;
    for (const Modulator* m : spec.mods) {
        Rect row(area.pos.x, y, area.size.x, tall);
        if (row.pos.y >= area.pos.y - 0.5f && row.getBottom() <= area.pos.y + seen + 0.5f) {
            Part p{Kind::ModulatorRow, row, device, 0, m->id.value};
            p.fixed = fixed;
            p.section = spec.key;
            parts.push_back(p);
        }
        y += tall;
    }
}

void DeviceStrip::layoutRailWords(bool withSwitch, float height) {
    NVGcontext* vg = APP->window->vg;
    float word = vg ? draw::textWidth(vg, railWord(), "TRACK") : 34;
    railWordRoom = word + 2 * kRailWordPad;
    // On a rail: the word, one modulator and the +. In the switch: the word in one of its halves.
    railWords = 4 + railWordRoom + kRailMod + 20 <= height && (!withSwitch || word + 6 <= height / 2 - 4);
}

void DeviceStrip::layoutRail(const SectionSpec& spec, float x, float top, float height) {
    auto push = [&](Part p) {
        p.fixed = true;
        p.section = spec.key;
        parts.push_back(p);
    };
    float headHeight = railWords ? railWordRoom : kRailTop;
    push({Kind::ModFold, Rect(x + 2, top + 2, kRail - 4, headHeight), -1, int(spec.place.level),
          spec.place.device.value});
    push({Kind::AddModulator, Rect(x + 4, top + height - 20, 18, 17), -1, int(spec.place.level),
          spec.place.device.value});
    // Its modulators' own icons, or how many there are when they don't fit.
    float y = top + headHeight + 3, bottom = top + height - 20;
    size_t n = spec.mods.size();
    if (n > kRailMost || y + float(n) * kRailMod > bottom + 1) {
        push({Kind::ModCount, Rect(x + 3, y, kRail - 6, std::min(kRailMod, std::max(0.f, bottom - y))), -1,
              int(spec.place.level), n});
        return;
    }
    for (const Modulator* m : spec.mods) {
        push({Kind::ModulatorRow, Rect(x + kRail / 2 - kRailMod / 2, y, kRailMod, kRailMod - 1), -1, 1, m->id.value});
        y += kRailMod;
    }
}

ModulatorPlace DeviceStrip::sectionPlace(const Part& p) {
    ModLevel level = ModLevel(p.param);
    const Track* t = track();
    ChainOwner owner = deviceActions::shownChain(ctx);
    TrackId tid = t ? t->id : TrackId();
    switch (level) {
    case ModLevel::Song:
        return {ModLevel::Song, TrackId(), DeviceId(), ClipId()};
    case ModLevel::Device:
        return {ModLevel::Device, tid, DeviceId(p.id), owner.clip};
    case ModLevel::Clip:
        return {ModLevel::Clip, tid, DeviceId(), owner.clip};
    case ModLevel::Track:
    default:
        return {ModLevel::Track, tid, DeviceId(), ClipId()};
    }
}

std::optional<Rect> DeviceStrip::settingsRect() const {
    for (const Part& p : parts)
        if (p.kind == Kind::Settings)
            return p.rect;
    return std::nullopt;
}

bool DeviceStrip::cardFolded(DeviceId id) const { return ctx.state().foldedDevices.count(id.value) > 0; }

void DeviceStrip::toggleCardFold(DeviceId id) {
    EditorState& st = ctx.state();
    if (st.foldedDevices.erase(id.value))
        return;
    st.foldedDevices.insert(id.value);
    ModulatorPlace place;
    if (st.openModulator && ctx.module() &&
        findModulator(ctx.module()->song(), ModulatorId(st.openModulator), &place) &&
        place.level == ModLevel::Device && place.device == id)
        st.openModulator = 0;
}

bool DeviceStrip::deviceModsShown(DeviceId id) const {
    const std::map<uint64_t, bool>& open = ctx.state().deviceModsOpen;
    auto it = open.find(id.value);
    return it != open.end() && it->second && !cardFolded(id);
}

float DeviceStrip::layoutCard(const Device& d, int index, float x, float top, NVGcolor tint) {
    NVGcontext* vg = APP->window->vg;
    const theme::Palette& c = theme::colors();
    bool folded = cardFolded(d.id), modsShown = deviceModsShown(d.id);
    sectionPlaces[deviceSection(d.id)] = {ModLevel::Device, TrackId(), d.id, ClipId()};
    float start = x;
    // Its modulators' part first, at its left: the list, then what is open of the one picked there.
    if (modsShown) {
        SectionSpec spec;
        spec.place = {ModLevel::Device, TrackId(), d.id, ClipId()};
        for (const Modulator& m : d.modulators)
            spec.mods.push_back(&m);
        spec.key = deviceSection(d.id);
        spec.label = "Modulators";
        layoutList(spec, Rect(x, top, mx::kDeviceList, cardHeight), index);
        x += mx::kDeviceList;
        if (const Modulator* open = openOn(d.id)) {
            float wide = ModulatorPopover::widthFor(*open);
            parts.push_back({Kind::Settings, Rect(x, top, wide, cardHeight), index, -1, open->id.value});
            x += wide;
        }
    }
    // The title row over the device's own part, left to right: grip, modulators, power, icon, name, playhead tabs;
    // then from the right end: menu, chance and what only some devices have; a caption takes what is left between.
    float by = top + (mx::kDeviceCardHeader - mx::kDeviceButton) / 2;
    auto button = [&](Kind kind, float left, float width, int param = -1, uint64_t id = 0) {
        parts.push_back({kind, Rect(left, by, width, mx::kDeviceButton), index, param, id ? id : d.id.value});
    };
    float hx = x + (index < kBranchBase ? kGrip : 4); // a playhead's own devices keep their order: no grip
    {
        draw::TextStyle count{theme::fonts::uiStrong(), mx::kDeviceTagText, c.text0};
        float w = mx::kDeviceButton + 1;
        if (!d.modulators.empty())
            w += (vg ? std::ceil(draw::textWidth(vg, count, std::to_string(d.modulators.size()))) : 7) + 5;
        button(Kind::Modulators, hx, w);
        hx += w + 2;
    }
    button(Kind::Power, hx, mx::kDeviceButton);
    hx += mx::kDeviceButton + 3 + mx::kDeviceCellIcon + 5;
    draw::TextStyle nameStyle{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0};
    hx += (vg ? std::ceil(draw::textWidth(vg, nameStyle, nameOf(d))) : 80) + 5;
    const Playhead* shown = d.type == DeviceType::Playheads ? shownPlayhead(d) : nullptr;
    if (d.type == DeviceType::Playheads && !folded) {
        // The playheads as tabs. A tab's dot turns it on or off; its name shows it.
        draw::TextStyle tabStyle{theme::fonts::uiStrong(), mx::kDeviceTagText, c.text0};
        hx += 3;
        for (size_t k = 0; k < d.playheads.size(); k++) {
            const Playhead& p = d.playheads[k];
            std::string label = p.solo ? "S · " + p.name : p.name;
            float w = kChipDot + (vg ? std::ceil(draw::textWidth(vg, tabStyle, label)) : 60) + 7;
            button(Kind::PlayheadChip, hx, w, int(k), p.id.value);
            hx += w + 1;
        }
        if (int(d.playheads.size()) < playheads::kMaxPlayheads) {
            button(Kind::AddPlayhead, hx, mx::kDeviceButton);
            hx += mx::kDeviceButton;
        }
        hx += 5;
    }
    bool chance = !folded && rollsDice(d), motion = !folded && d.type == DeviceType::Motion;
    bool pattern = !folded && onPattern(d);
    float chanceWide = chance ? tiles::chanceWidth(d.variation, ownLine(d)) : 0;
    float rightNeed = 4 + mx::kDeviceButton + (chance ? chanceWide + 2 : 0) + (pattern ? mx::kDeviceButton + 2 : 0) +
                      (motion ? kMotionCount + kMotionJoin + kMotionLeave + 12 : 0);
    float headerWidth = hx - x + 6 + rightNeed;

    float width = headerWidth;
    if (!folded) {
        float bx = x + mx::kDeviceBodyPad, right = bx + 250; // no playhead yet: the hint's room
        if (d.type != DeviceType::Playheads || shown) {
            tags::Values values = valuesOf(d, shown);
            if (pattern)
                values.line = lineOf(d);
            right = layoutTiles(d, index, bx, top, shown ? ParamRef::Kind::Playhead : ParamRef::Kind::Device,
                                shown ? shown->id.value : d.id.value, values, tint);
        }
        width = std::max(headerWidth, right + mx::kDeviceBodyPad - x);
    }
    float end = x + width; // where the device's own part ends
    Rect card(start, top, end - start, folded ? mx::kDeviceCardHeader : cardHeight);
    if (pattern) {
        // The written line's grid stands beside the settings, as tall as the block.
        parts.push_back({Kind::PatternGrid, Rect(end, top, kPatternGridWidth, cardHeight), index,
                         patternNotes(d, index), d.id.value});
        card.size.x += kPatternGridWidth;
    }

    float rx = end - 4 - mx::kDeviceButton;
    button(Kind::Menu, rx, mx::kDeviceButton);
    if (pattern) {
        rx -= 2 + mx::kDeviceButton;
        button(Kind::PatternReset, rx, mx::kDeviceButton);
    }
    if (chance) {
        rx -= 2 + chanceWide;
        button(Kind::Chance, rx, chanceWide);
    }
    if (motion) {
        // Which notes move: "+ Selected" adds the piano roll's selection, "− Selected" takes it out again, "6 notes"
        // selects them there.
        rx -= 5 + kMotionLeave;
        button(Kind::MotionLeave, rx, kMotionLeave);
        rx -= 3 + kMotionJoin;
        button(Kind::MotionJoin, rx, kMotionJoin);
        rx -= 3 + kMotionCount;
        button(Kind::MotionNotes, rx, kMotionCount);
    }
    // What a device with several pictures does, in words; with one picture the words are in it.
    bool several = tags::tilesOf(d.type).size() > 1 && !pattern && (d.type != DeviceType::Playheads || shown);
    if (!folded && several && rx - 6 - (hx + 6) > kCaptionRoom)
        parts.push_back({Kind::Caption, Rect(hx + 6, by, rx - 6 - (hx + 6), mx::kDeviceButton), index, -1, d.id.value});
    parts.push_back({Kind::CardHeader, Rect(x, top, width, mx::kDeviceCardHeader), index, -1, d.id.value});
    parts.push_back({Kind::Card, card, index, -1, d.id.value});
    return card.getRight();
}

const Modulator* DeviceStrip::openOn(DeviceId id) const {
    TesseraModule* m = ctx.module();
    ModulatorPlace place;
    const Modulator* open = m && ctx.state().openModulator
                                ? findModulator(m->song(), ModulatorId(ctx.state().openModulator), &place)
                                : nullptr;
    return open && place.level == ModLevel::Device && place.device == id ? open : nullptr;
}

const Device* DeviceStrip::cardDevice(int index) {
    const Track* t = track();
    if (!t)
        return nullptr;
    if (index < kBranchBase) {
        const std::vector<Device>& devices = chain();
        return index >= 0 && index < int(devices.size()) ? &devices[size_t(index)] : nullptr;
    }
    const Playhead* p = branchPlayhead();
    int k = index - kBranchBase;
    return p && k < int(p->branch.size()) ? &p->branch[size_t(k)] : nullptr;
}

int DeviceStrip::motionNoteCount(DeviceId id) {
    TesseraModule* m = ctx.module();
    if (!m)
        return 0;
    // Counted once per song revision: every clip of the song is read.
    if (motionCountRevision != m->songRevision()) {
        motionCounts.clear();
        for (const auto& [key, clip] : m->song().clips)
            for (const Note& n : clip.notes)
                if (n.motion.valid())
                    motionCounts[n.motion.value]++;
        motionCountRevision = m->songRevision();
    }
    auto it = motionCounts.find(id.value);
    return it == motionCounts.end() ? 0 : it->second;
}

const Playhead* DeviceStrip::branchPlayhead() {
    const Device* d = deviceActions::playheadsDevice(ctx);
    return d ? shownPlayhead(*d) : nullptr;
}

const Playhead* DeviceStrip::shownPlayhead(const Device& d) const {
    for (const Playhead& p : d.playheads)
        if (p.id.value == ctx.state().selectedPlayhead)
            return &p;
    return d.playheads.empty() ? nullptr : &d.playheads.front();
}

const DeviceStrip::Part* DeviceStrip::partAt(Vec pos) const {
    for (const Part& p : parts) {
        if (p.kind == Kind::Frame || p.kind == Kind::Caption || p.kind == Kind::Settings)
            continue; // only drawn (the settings are their own view over it): the parts on it take the clicks
        bool inChain = !p.fixed && p.kind != Kind::ClosedBar;
        if (inChain && pos.x < chainLeft)
            continue; // the modulator list covers what scrolled under it
        if (p.kind == Kind::ModSection || p.kind == Kind::Card)
            continue; // under their own parts: tried after them
        if (p.rect.contains(pos))
            return &p;
    }
    // A device's modulators are a part of its block, so its section is tried before the block.
    for (Kind under : {Kind::ModSection, Kind::Card})
        for (const Part& p : parts)
            if (p.kind == under && p.rect.contains(pos) && (p.fixed || pos.x >= chainLeft))
                return &p;
    return nullptr;
}

bool DeviceStrip::reachableNow(const ParamRef& ref) {
    TesseraModule* m = ctx.module();
    if (!m || !ctx.mappingModulator)
        return false;
    Modulation route;
    route.target = ref;
    ModulatorPlace place;
    if (!findModulator(m->song(), ModulatorId(ctx.mappingModulator), &place))
        return false;
    return reachable(m->song(), place, ModulatorId(ctx.mappingModulator), route);
}

void DeviceStrip::sampleScopes() {
    TesseraModule* m = ctx.module();
    scopeHead = (scopeHead + 1) % 40;
    forEachModulator(m->song(), [&](const Modulator& mod, const ModulatorPlace&) {
        float v = m->modulatorOutput(mod.id);
        if (mods::bipolar(mod.type, mod.params.data()))
            v = (v + 1) / 2;
        scopes[mod.id.value][size_t(scopeHead)] = std::clamp(v, 0.f, 1.f);
    });
}

void DeviceStrip::step() {
    // The pointer left the strip: nothing is hovered any more (the hover note under a tag goes too).
    if (!hasGesture() && !Rect(Vec(), box.size).contains(localMouse()))
        hovered = -1;
    updateTip();
    tileLayer->box = Rect(Vec(), box.size);
    tileLayer->beginFrame();
    if (ctx.module()) {
        const Track* t = track();
        if (t && t->id != shownTrack) {
            shownTrack = t->id;
            scrollX = 0;
            sectionScroll.clear();
            focusedTag.reset();
        }
        const Clip* clip = deviceActions::shownNoteClip(ctx);
        if ((clip ? clip->id : ClipId()) != shownClip) {
            // Another clip: it shows the chain it plays through.
            shownClip = clip ? clip->id : ClipId();
            ctx.trackChainOpened = false;
            scrollX = 0;
        }
        const std::vector<Device>& devices = chain();
        if (ctx.state().selectedDevice &&
            !(t && findDevice(ctx.module()->song(), DeviceId(ctx.state().selectedDevice)) &&
              std::any_of(devices.begin(), devices.end(),
                          [&](const Device& d) { return d.id.value == ctx.state().selectedDevice; })))
            ctx.state().selectedDevice = 0;
        if (ctx.mappingModulator && !findModulator(ctx.module()->song(), ModulatorId(ctx.mappingModulator)))
            ctx.mappingModulator = 0;
        // What was selected and is gone (deleted, undone, another track shown) leaves the selection.
        {
            EditorState& st = ctx.state();
            const Song& song = ctx.module()->song();
            auto gone = [&](std::vector<uint64_t>& list, auto missing) {
                list.erase(std::remove_if(list.begin(), list.end(), missing), list.end());
            };
            gone(st.stripDevices, [&](uint64_t id) {
                return !std::any_of(devices.begin(), devices.end(), [&](const Device& d) { return d.id.value == id; });
            });
            gone(st.stripModulators, [&](uint64_t id) { return !findModulator(song, ModulatorId(id)); });
        }
        float most = std::max(0.f, contentWidth - (box.size.x - chainLeft));
        scrollX = std::clamp(scrollX, 0.f, most);
        layoutParts();
        sampleScopes();
        if (focusedTag && !findParam(ctx.module()->song(), focusedTag->ref))
            focusedTag.reset();
    }
    tileLayer->clipLeft = chainLeft;
    tileLayer->endFrame();
    bool open = ctx.module() && track() && deviceActions::stripOpen(ctx) && !squeezed();
    chainLayer->visible = tagLayer->visible = open;
    if (open) {
        auto [chainKey, tagKey] = stripKeys();
        for (CachedLayer* layer : {chainLayer, tagLayer}) {
            layer->box.pos = Vec();
            layer->setSize(box.size);
        }
        chainLayer->setKey(chainKey);
        tagLayer->setKey(tagKey);
    }
    InteractiveView::step();
}

bool DeviceStrip::handleAction(Action action) {
    TesseraModule* m = ctx.module();
    if (!m || !deviceActions::stripOpen(ctx))
        return false;
    // The arrow keys step the tag last touched.
    if (focusedTag && focusedTag->spec.family != Family::Channels && findParam(m->song(), focusedTag->ref)) {
        int delta = action == Action::TransposeUp || action == Action::NudgeRight  ? 1
                    : action == Action::TransposeDown || action == Action::NudgeLeft ? -1
                                                                                     : 0;
        if (delta != 0) {
            setIndex(*focusedTag, indexOf(*focusedTag) + delta);
            return true;
        }
    }
    switch (action) {
    case Action::Copy:
        copySelection();
        return ctx.state().stripSelected();
    case Action::Cut:
        if (!ctx.state().stripSelected())
            return false;
        cutSelection();
        return true;
    case Action::SelectAll:
        // While the strip has the focus, select all acts on its cards, never on the notes under it.
        selectAllInStrip();
        return true;
    case Action::SelectNone: {
        EditorState& st = ctx.state();
        st.stripDevices.clear();
        st.stripModulators.clear();
        st.stripSections.clear();
        return true;
    }
    case Action::Paste:
    case Action::PasteAtMouse: {
        const StripClipboard& cb = stripClipboard();
        if (cb.label.empty())
            return false;
        pasteItems({cb.devices, cb.modulators, cb.songModulators, cb.label}, pasteIndexAfter(-1), "Pasted",
                   pasteTarget(nullptr));
        return true;
    }
    case Action::Delete:
        if (!ctx.state().stripSelected())
            return false;
        deleteSelection();
        return true;
    case Action::Duplicate:
        if (!ctx.state().stripSelected())
            return false;
        duplicateSelection();
        return true;
    default:
        return false;
    }
}

void DeviceStrip::openPanel(const TagRef& t, std::optional<Rect> at) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    focusedTag = t;
    panelTag = t;
    std::weak_ptr<DeviceStrip*> weak = self;
    EditorContext* c = &ctx;
    TagPanelSpec spec;
    spec.tint = t.tint;
    // Under its cell, so the picture above shows what each choice would do.
    for (size_t i = 0; i < parts.size() && !at; i++)
        if ((parts[i].kind == Kind::Tag || parts[i].kind == Kind::Switch) && parts[i].tag >= 0 &&
            tagRefs[size_t(parts[i].tag)] == t)
            at = parts[i].rect;
    if (at) {
        Vec a = getAbsoluteOffset(at->pos), b = getAbsoluteOffset(at->getBottomRight());
        spec.tagBox = Rect(a, b.minus(a));
        spec.reset = [weak, t] {
            if (auto s = weak.lock())
                (*s)->resetTag(t);
        };
        spec.below = b.y;
        spec.centerX = (a.x + b.x) / 2;
    }
    if (t.spec.family == Family::Channels) {
        const Device* d = findDevice(m->song(), DeviceId(t.ref.owner));
        if (!d)
            return;
        DeviceId id = d->id;
        spec.title = "Channels";
        spec.channels = true;
        spec.mask = channelsOf(*d);
        spec.previewMask = [weak, id](uint16_t mask) {
            if (auto s = weak.lock())
                (*s)->channelPreview = std::make_pair(id.value, mask);
        };
        spec.pickMask = [weak, id](uint16_t mask) {
            if (auto s = weak.lock()) {
                (*s)->channelPreview.reset();
                (*s)->setChannels(id, mask);
            }
        };
        openTagPanel(std::move(spec));
        return;
    }
    const devices::ParamInfo* info = deviceActions::infoOf(m->song(), t.ref);
    spec.title = t.spec.family == Family::Direction ? "Direction" : info ? info->name : "";
    spec.list = listOf(t);
    spec.current = indexOf(t);
    for (int i = 0; i < spec.list.size(); i++)
        if (const char* icon = tags::choiceIcon(t.type, t.ref.param, i); icon[0])
            spec.icons.push_back(icon);
    spec.preview = [weak, t](int i) {
        auto s = weak.lock();
        if (!s)
            return;
        DeviceStrip* strip = *s;
        if (t.spec.family == Family::Direction) {
            if (i < 0)
                strip->directionPreview.reset();
            else
                strip->directionPreview = std::make_pair(t.ref.owner, i);
            return;
        }
        TesseraModule* mm = strip->ctx.module();
        const devices::ParamInfo* p = mm ? deviceActions::infoOf(mm->song(), t.ref) : nullptr;
        if (i < 0 || !p)
            strip->knobPreview.reset();
        else
            strip->knobPreview = std::make_pair(t.ref, devices::normalize(*p, strip->listOf(t).values[size_t(i)]));
    };
    spec.pick = [weak, t](int i) {
        if (auto s = weak.lock()) {
            (*s)->knobPreview.reset();
            (*s)->directionPreview.reset();
            (*s)->setIndex(t, i);
        }
    };
    if (t.spec.family == Family::Direction) {
        spec.steps = playheads::orderStepNames();
        ParamRef step = t.ref;
        step.param = uint16_t(playheads::knob::kOrderStep);
        if (const float* v = findParam(m->song(), step))
            spec.step = int(std::lround(devices::display(*devices::playheadParamInfo(playheads::knob::kOrderStep), *v)));
        PlayheadId id(t.ref.owner);
        spec.pickStep = [c, id](int s) {
            deviceActions::setPlayheadValues(*c, id, {{playheads::knob::kOrderStep, float(s)}}, "Set step size");
        };
    }
    ParamRef ref = t.ref;
    spec.links.push_back({"Modulate, automate…", [c, ref] { deviceActions::openKnobMenu(*c, ref); }});
    openTagPanel(std::move(spec));
}

// ---- Input ----------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> DeviceStrip::startGesture(Vec pos, int button, Modifiers mods) {
    const Part* hit = partAt(pos);
    TesseraModule* m = ctx.module();
    if (button != GLFW_MOUSE_BUTTON_LEFT || !hit || !m)
        return nullptr;
    Part p = *hit;
    EditorContext* c = &ctx;
    switch (p.kind) {
    case Kind::Tag: {
        TagRef t = tagRefs[size_t(p.tag)];
        focusedTag = t;
        if (ctx.mappingModulator) {
            if (t.spec.family == Family::Channels || !reachableNow(t.ref))
                return nullptr;
            ModulatorId mod(ctx.mappingModulator);
            ParamRef ref = t.ref;
            // A click without a drag adds a modulation of +50%.
            return std::make_unique<ClickOrDrag>(std::make_unique<AmountDrag>(*this, ctx, mod, ref, pos), pos,
                                                 [c, mod, ref] {
                                                     TesseraModule* mm = c->module();
                                                     if (!mm || movesAlready(mm->song(), mod, ref))
                                                         return;
                                                     Modulation route;
                                                     route.target = ref;
                                                     route.amount = 0.5f;
                                                     mm->perform(addRoute(mm->song(), mod, route));
                                                 });
        }
        if (t.spec.family == Family::Channels)
            return nullptr; // a click opens its panel
        return std::make_unique<ClickOrDrag>(std::make_unique<TagDrag>(*this, ctx, t, pos), pos,
                                             [this, t] { openPanel(t); });
    }
    case Kind::ModulatorRow: {
        const Modulator* mod = findModulator(m->song(), ModulatorId(p.id));
        if (!mod || ctx.mappingModulator)
            return nullptr;
        // A Macro's row is a fader: only its icon at the left end drags it to another section, and its upright fader
        // on a folded rail never does. Any other row or icon drags from anywhere; a click without a drag opens it.
        bool upright = p.param != 0;
        bool byDot = !upright && pos.x < p.rect.pos.x + 26;
        if (!isMacro(*mod) || byDot) {
            std::weak_ptr<DeviceStrip*> weak = self;
            ModulatorId id = mod->id;
            return std::make_unique<ClickOrDrag>(std::make_unique<ModulatorDrag>(*this, ctx, id), pos, [weak, pos] {
                if (auto s = weak.lock())
                    (*s)->click(pos, GLFW_MOUSE_BUTTON_LEFT, Modifiers::fromGlfw(APP->window->getMods()));
            });
        }
        uint64_t id = p.id, section = p.section;
        std::weak_ptr<DeviceStrip*> weak = self;
        return std::make_unique<ClickOrDrag>(
            std::make_unique<MacroDrag>(*this, ctx, macroRef(*mod), mod->name, shownValue(macroRef(*mod)),
                                        upright ? std::max(p.rect.size.y * 3, 60.f) : p.rect.size.x, upright, pos),
            pos, [c, id, section, weak] {
                Modifiers now = Modifiers::fromGlfw(APP->window->getMods());
                if (auto s = weak.lock())
                    (*s)->selectInStrip(Kind::ModulatorRow, id, section, now);
                if (!now.ctrl && !now.shift)
                    c->state().openModulator = c->state().openModulator == id ? 0 : id;
            });
    }
    case Kind::PatternGrid: {
        const Device* d = findDevice(m->song(), DeviceId(p.id));
        if (!d)
            return nullptr;
        PatternGeometry g(p.rect, p.param);
        int row = g.rowAt(pos.y);
        if (row < 0)
            return nullptr;
        int lane = row - PatternGeometry::kFirstLane;
        if (ctx.mappingModulator) {
            // Mapping: a value step takes the modulator like a tag does, a click at +50%, a drag for how far. A
            // row's name takes it for every step of the row (its whole-row setting).
            if (lane < 0 || pos.x >= g.cellsRight())
                return nullptr;
            int knob = pos.x < g.cellsX() ? chain::arpLaneShift(chain::ArpLane(lane))
                                          : chain::arpLaneFirst(chain::ArpLane(lane)) + g.columnAt(pos.x);
            ParamRef ref{ParamRef::Kind::Device, d->id.value, uint16_t(knob)};
            if (!reachableNow(ref))
                return nullptr;
            ModulatorId mod(ctx.mappingModulator);
            return std::make_unique<ClickOrDrag>(std::make_unique<AmountDrag>(*this, ctx, mod, ref, pos), pos,
                                                 [c, mod, ref] {
                                                     TesseraModule* mm = c->module();
                                                     if (!mm || movesAlready(mm->song(), mod, ref))
                                                         return;
                                                     Modulation route;
                                                     route.target = ref;
                                                     route.amount = 0.5f;
                                                     mm->perform(addRoute(mm->song(), mod, route));
                                                 });
        }
        int length = lane < 0 ? (d->line.empty() ? chain::kMaxLineSteps : int(d->line.size()))
                              : int(std::lround(patternValue(d->id, chain::arpLaneSteps(chain::ArpLane(lane)))));
        // A row's end (its line, or its length on the right) sets how long it is; a value step is dragged.
        bool onEnd = pos.x >= g.cellsRight() || (length < chain::kMaxLineSteps && std::fabs(pos.x - g.endX(length)) <= 4);
        if (onEnd && pos.x >= g.cellsX())
            return std::make_unique<PatternLengthDrag>(*this, d->id, lane < 0 ? -1 : lane, g, length, pos,
                                                       pos.x >= g.cellsRight());
        if (lane >= 0 && pos.x >= g.cellsX())
            return std::make_unique<PatternDrag>(*this, ctx, d->id, chain::ArpLane(lane), g.columnAt(pos.x), g, pos);
        if (lane < 0 && pos.x >= g.cellsX() && pos.x < g.cellsRight())
            return std::make_unique<PatternNoteDrag>(*this, d->id, g.rowValue(row), g.columnAt(pos.x), g,
                                                     lineToEdit(*d), d->line.empty());
        if (lane >= 0) {
            // A row's name is its setting for every step: it drags and opens like a cell.
            TagRef t = rowSetting(d->id, chain::ArpLane(lane), tintOf(*d, p.device));
            Rect name(g.area.pos.x, g.laneY(lane), PatternGeometry::kLabel, g.laneRow);
            focusedTag = t;
            return std::make_unique<ClickOrDrag>(std::make_unique<TagDrag>(*this, ctx, t, pos), pos,
                                                 [this, t, name] { openPanel(t, name); });
        }
        return nullptr;
    }
    case Kind::CardHeader: {
        if (p.device >= kBranchBase)
            return nullptr; // branch devices stay in their branch: a click selects them
        std::vector<Rect> cards;
        for (const Part& q : parts)
            if (q.kind == Kind::Card && q.device < kBranchBase)
                cards.push_back(q.rect);
        DeviceId device(p.id);
        std::weak_ptr<DeviceStrip*> weak = self;
        return std::make_unique<ClickOrDrag>(
            std::make_unique<CardDrag>(*this, ctx, device, cards), pos, [weak, device] {
                if (auto s = weak.lock())
                    (*s)->selectInStrip(Kind::Card, device.value, 0, Modifiers::fromGlfw(APP->window->getMods()));
            });
    }
    default:
        return nullptr;
    }
}

void DeviceStrip::click(Vec pos, int button, Modifiers mods) {
    TesseraModule* m = ctx.module();
    const Track* t = track();
    if (!m || !t)
        return;
    const Part* hit = partAt(pos);
    if (!hit || (hit->kind != Kind::Tag && hit->kind != Kind::Switch))
        focusedTag.reset();
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        std::weak_ptr<DeviceStrip*> weak = self;
        auto top = [weak](int pasteIndex, std::optional<ModulatorPlace> into) {
            return [weak, pasteIndex, into](rack::ui::Menu* menu) {
                if (auto s = weak.lock())
                    (*s)->appendEditItems(menu, pasteIndex, false, into);
            };
        };
        if (!hit) {
            // Empty strip: paste at the end of the chain.
            if (!stripClipboard().label.empty()) {
                rack::ui::Menu* menu = menus::open();
                appendEditItems(menu, -1);
            }
            return;
        }
        // A right-click on something not selected selects it alone first, so the menu acts on what it names.
        auto pick = [&](Kind kind, uint64_t id, uint64_t section) {
            Part probe{kind, Rect(), -1, -1, id};
            probe.section = section;
            if (!partSelected(probe))
                selectInStrip(kind, id, section, Modifiers());
        };
        switch (hit->kind) {
        case Kind::Card:
        case Kind::CardHeader:
        case Kind::Power:
        case Kind::Modulators:
        case Kind::Menu:
        case Kind::Tile:
        case Kind::Chance:
        case Kind::PatternReset:
            openCardMenu(*hit);
            return;
        case Kind::ModulatorRow:
            pick(Kind::ModulatorRow, hit->id, hit->section);
            deviceActions::openModulatorMenu(ctx, ModulatorId(hit->id), top(pasteIndexAfter(-1), pasteTarget(hit)));
            return;
        case Kind::PatternGrid: {
            TesseraModule* mm = ctx.module();
            const Device* d = mm ? findDevice(mm->song(), DeviceId(hit->id)) : nullptr;
            if (!d)
                return;
            // A value step has its setting's menu: type it, reset it, modulate it, automate it.
            PatternGeometry g(hit->rect, hit->param);
            int row = g.rowAt(pos.y);
            if (row >= PatternGeometry::kFirstLane && pos.x < g.cellsRight()) {
                // A step's own setting, or on the row's name the setting for every step of the row.
                auto lane = chain::ArpLane(row - PatternGeometry::kFirstLane);
                int knob = pos.x < g.cellsX() ? chain::arpLaneShift(lane) : chain::arpLaneFirst(lane) + g.columnAt(pos.x);
                deviceActions::openKnobMenu(ctx, {ParamRef::Kind::Device, d->id.value, uint16_t(knob)});
                return;
            }
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::label("Pattern"));
            DeviceId id = d->id;
            std::weak_ptr<DeviceStrip*> weak = self;
            menu->addChild(menus::item(icons::kReset, "Reset", "all rows", [weak, id] {
                if (auto st = weak.lock())
                    (*st)->resetPattern(id);
            }));
            return;
        }
        case Kind::ModSection:
        case Kind::ModCount:
        case Kind::ModFold: {
            pick(Kind::ModSection, 0, hit->section);
            rack::ui::Menu* menu = menus::open();
            for (const Part& p : parts)
                if (p.kind == Kind::ModSection && p.section == hit->section && p.tag >= 0 &&
                    size_t(p.tag) < sectionLabels.size())
                    menu->addChild(menus::label(sectionLabels[size_t(p.tag)]));
            appendEditItems(menu, pasteIndexAfter(-1), true, pasteTarget(hit));
            return;
        }
        default:
            break;
        }
        switch (hit->kind) {
        case Kind::Tag:
        case Kind::Switch:
            openPanel(tagRefs[size_t(hit->tag)]);
            break;
        case Kind::PlayheadChip:
            ctx.state().selectedPlayhead = hit->id;
            deviceActions::openPlayheadMenu(ctx, PlayheadId(hit->id));
            break;
        default:
            break;
        }
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    if (!hit) {
        // Empty space ends mapping and drops the selection.
        ctx.mappingModulator = 0;
        ctx.state().selectedDevice = 0;
        ctx.state().stripDevices.clear();
        ctx.state().stripModulators.clear();
        ctx.state().stripSections.clear();
        return;
    }
    switch (hit->kind) {
    case Kind::ClosedBar:
        // Squeezed, the bar can't open further: it says how to make room instead.
        if (!squeezed())
            deviceActions::setStripOpen(ctx, true);
        break;
    case Kind::AddModulator:
        deviceActions::openModulatorBrowserAt(ctx, sectionPlace(*hit));
        break;
    case Kind::PatternReset:
        resetPattern(DeviceId(hit->id));
        break;
    case Kind::Chance: {
        menus::Anchor under(Rect(getAbsoluteOffset(hit->rect.pos), hit->rect.size.mult(getAbsoluteZoom())));
        deviceActions::openChanceMenu(ctx, DeviceId(hit->id), ModulatorId());
        break;
    }
    case Kind::Modulators:
        toggleDeviceMods(DeviceId(hit->id));
        break;
    case Kind::ModCount:
    case Kind::ModFold: {
        EditorState& st = ctx.state();
        ModLevel level = ModLevel(hit->param);
        bool narrow = box.size.x < kNarrowStrip;
        // Folding the section that holds the open settings closes them, so it really folds.
        bool open = false;
        for (const Part& q : parts)
            if (q.kind == Kind::ModSection && q.section == hit->section)
                open = q.rect.size.x > kRail + 1;
        if (open && ctx.state().openModulator) {
            ModulatorPlace place;
            if (findModulator(m->song(), ModulatorId(ctx.state().openModulator), &place) &&
                (place.level == level || (level == ModLevel::Track && place.level == ModLevel::Clip)))
                st.openModulator = 0;
        }
        if (level == ModLevel::Song)
            (narrow ? st.songModsOpenNarrow : st.songModsOpen) = !open;
        else
            (narrow ? st.trackModsOpenNarrow : st.trackModsOpen) = !open;
        break;
    }
    case Kind::SourceTrack:
        ctx.trackChainOpened = false;
        m->perform(playTrackChain(m->song(), ClipId(hit->id)));
        break;
    case Kind::SourceOwn:
        ctx.trackChainOpened = false;
        m->perform(playOwnChain(m->song(), ClipId(hit->id), m->ids()));
        deviceActions::setStripOpen(ctx, true);
        break;
    case Kind::ChainStub: {
        const Clip* clip = m->song().findClip(ClipId(hit->id));
        if (!clip)
            break;
        if (clip->usesOwnChain())
            ctx.trackChainOpened = !ctx.trackChainOpened; // open the other chain, or go back
        else
            m->perform(playOwnChain(m->song(), clip->id, m->ids())); // play through the kept one again
        scrollX = 0;
        break;
    }
    case Kind::ModulatorRow: {
        ctx.mappingModulator = 0;
        selectInStrip(Kind::ModulatorRow, hit->id, hit->section, mods);
        if (mods.ctrl || mods.shift)
            break; // adding to the selection leaves the settings as they are
        // A second click closes what the first one opened: the settings, and a Curve's drawing with them.
        ModulatorId id(hit->id);
        bool drawing = deviceActions::curveShown(ctx, id);
        if (drawing || ctx.state().openModulator == hit->id) {
            ctx.state().openModulator = 0;
            if (drawing)
                ctx.state().lowerLane = 0;
        } else {
            deviceActions::openModulatorSettings(ctx, id);
        }
        break;
    }
    case Kind::Power:
        if (const Device* d = findDevice(m->song(), DeviceId(hit->id)))
            m->perform(setDeviceOn(m->song(), d->id, !d->on));
        break;
    case Kind::Menu:
        openCardMenu(*hit);
        break;
    case Kind::Tag:
        // Only channel sets get here (other tags open their panel through their gesture).
        if (!ctx.mappingModulator)
            openPanel(tagRefs[size_t(hit->tag)]);
        break;
    case Kind::TagBadge: {
        // The automated setting's lane, in the arranger or the clip.
        std::vector<FoundLane> lanes = lanesTurning(m->song(), tagRefs[size_t(hit->tag)].ref);
        if (!lanes.empty())
            deviceActions::showLane(ctx, lanes.front().owner, lanes.front().lane->id);
        break;
    }
    case Kind::Switch: {
        TagRef tag = tagRefs[size_t(hit->tag)];
        focusedTag = tag;
        if (ctx.mappingModulator)
            break;
        if (const float* v = findParam(m->song(), tag.ref))
            deviceActions::setKnob(ctx, tag.ref, *v >= 0.5f ? 0.f : 1.f);
        break;
    }
    case Kind::Insert:
        if (hit->device >= kBranchBase) {
            if (const Playhead* p = branchPlayhead())
                deviceActions::openBranchBrowser(ctx, p->id, hit->device - kBranchBase);
        } else {
            deviceActions::openDeviceBrowser(ctx, deviceActions::shownChain(ctx), hit->device);
        }
        break;
    case Kind::FramePlus:
    case Kind::Slot:
        deviceActions::openBranchBrowser(ctx, PlayheadId(hit->id), -1);
        break;
    case Kind::CardHeader:
    case Kind::Tile:
    case Kind::Card:
        selectInStrip(Kind::Card, hit->id, 0, mods);
        ctx.mappingModulator = 0;
        break;
    case Kind::ModSection:
        selectInStrip(Kind::ModSection, 0, hit->section, mods);
        break;
    case Kind::AddTile:
        deviceActions::openDeviceBrowser(ctx, deviceActions::shownChain(ctx), -1);
        break;
    case Kind::PlayheadChip:
        ctx.state().selectedPlayhead = hit->id;
        // The dot at the chip's left end turns it off or on; with Alt it solos it.
        if (pos.x < hit->rect.pos.x + kChipDot)
            deviceActions::togglePlayheadOn(ctx, mods.alt);
        break;
    case Kind::MotionNotes: {
        // Its notes in the shown clip, selected.
        const Clip* clip = m->song().findClip(ctx.state().selectedClip);
        if (!clip)
            break;
        NoteSelection sel;
        sel.clip = clip->id;
        for (const Note& n : clip->notes)
            if (n.motion.value == hit->id)
                sel.notes.insert(n.id);
        ctx.state().selection = sel;
        break;
    }
    case Kind::MotionJoin: {
        const NoteSelection& sel = ctx.state().selection;
        if (sel.empty() || !sel.clip.valid()) {
            ctx.toast("Select notes in the piano roll, then click + Selected");
            break;
        }
        std::vector<NoteId> notes(sel.notes.begin(), sel.notes.end());
        m->perform(setNotesMotion(m->song(), sel.clip, notes, DeviceId(hit->id)));
        break;
    }
    case Kind::MotionLeave: {
        // Only the selected notes that move with this device leave it; the rest of the selection is untouched.
        const NoteSelection& sel = ctx.state().selection;
        const Clip* clip = sel.clip.valid() ? m->song().findClip(sel.clip) : nullptr;
        std::vector<NoteId> notes;
        if (clip)
            for (const Note& n : clip->notes)
                if (n.motion.value == hit->id && sel.notes.count(n.id))
                    notes.push_back(n.id);
        if (notes.empty()) {
            ctx.toast("Select notes of this Motion in the piano roll, then click − Selected");
            break;
        }
        m->perform(setNotesMotion(m->song(), sel.clip, notes, DeviceId()));
        break;
    }
    case Kind::AddPlayhead: {
        PlayheadId added;
        if (CommandPtr add = addPlayhead(m->song(), DeviceId(hit->id), m->ids(), &added)) {
            m->perform(std::move(add));
            ctx.state().selectedPlayhead = added.value;
        }
        break;
    }
    default:
        break;
    }
}

void DeviceStrip::doubleClick(Vec pos, Modifiers mods) {
    const Part* hit = partAt(pos);
    if (hit && hit->kind == Kind::ModulatorRow && ctx.module()) {
        const Modulator* mod = findModulator(ctx.module()->song(), ModulatorId(hit->id));
        if (mod && isMacro(*mod)) {
            const devices::ParamInfo* info = devices::paramInfo(mod->type, 0);
            deviceActions::setKnob(ctx, macroRef(*mod), info ? devices::normalize(*info, info->def) : 0.f);
            // The first click opened its settings; a double-click only resets.
            ctx.state().openModulator = 0;
            return;
        }
    }
    if (hit && hit->kind == Kind::PatternGrid && !ctx.mappingModulator) {
        PatternGeometry g(hit->rect, hit->param);
        int row = g.rowAt(pos.y);
        if (row >= PatternGeometry::kFirstLane && pos.x >= g.cellsX() && pos.x < g.cellsRight()) {
            int knob = chain::arpLaneFirst(chain::ArpLane(row - PatternGeometry::kFirstLane)) + g.columnAt(pos.x);
            commitPattern(DeviceId(hit->id), {{knob, arpInfo(knob).def}}, std::string("Reset ") + arpInfo(knob).name);
        } else if (row >= 0 && pos.x >= g.cellsRight()) {
            setPatternLength(DeviceId(hit->id), row < PatternGeometry::kFirstLane ? -1 : row - PatternGeometry::kFirstLane, chain::kMaxLineSteps);
        }
        return;
    }
    if (hit && hit->kind == Kind::CardHeader) {
        toggleCardFold(DeviceId(hit->id));
        return;
    }
    if (!hit || (hit->kind != Kind::Tag && hit->kind != Kind::Switch) || ctx.mappingModulator)
        return;
    resetTag(tagRefs[size_t(hit->tag)]);
}

void DeviceStrip::resetTag(const TagRef& t) {
    focusedTag = t;
    if (t.spec.family == Family::Channels)
        setChannels(DeviceId(t.ref.owner), 0);
    else if (indexOf(t) != listOf(t).def)
        setIndex(t, listOf(t).def);
}

void DeviceStrip::wheel(Vec pos, Vec delta, Modifiers mods) {
    const Part* hit = partAt(pos);
    // A scroll goes on when a setting or a Macro comes under a still pointer, instead of starting to change it.
    double now = rack::system::getTime();
    bool scrolling = now - scrolledTime < kScrollGoesOn && pos.minus(scrolledAt).norm() < 4;
    auto keepScrolling = [&] {
        scrolledTime = now;
        scrolledAt = pos;
    };
    // Over a Pattern value step the wheel steps it (Vel and Gate by 5%); over a row's length it steps the length.
    if (hit && !scrolling && hit->kind == Kind::PatternGrid && std::fabs(delta.y) > std::fabs(delta.x) &&
        !ctx.mappingModulator) {
        PatternGeometry g(hit->rect, hit->param);
        int row = g.rowAt(pos.y);
        int way = delta.y > 0 ? 1 : -1;
        DeviceId id(hit->id);
        if (row >= PatternGeometry::kFirstLane && pos.x < g.cellsRight()) {
            auto lane = chain::ArpLane(row - PatternGeometry::kFirstLane);
            int knob = pos.x < g.cellsX() ? chain::arpLaneShift(lane) : chain::arpLaneFirst(lane) + g.columnAt(pos.x);
            const devices::ParamInfo& info = arpInfo(knob);
            float step = lane == chain::ArpLane::Velocity || lane == chain::ArpLane::Gate ? 5.f : 1.f;
            float v = std::clamp(patternValue(id, knob) + step * float(way), info.min, info.max);
            commitPattern(id, {{knob, v}}, info.name);
            return;
        }
        if (row >= 0 && pos.x >= g.cellsRight()) {
            const Device* d = ctx.module() ? findDevice(ctx.module()->song(), id) : nullptr;
            int length = row < PatternGeometry::kFirstLane ? (d && !d->line.empty() ? int(d->line.size()) : chain::kMaxLineSteps)
                                 : int(std::lround(patternValue(id, chain::arpLaneSteps(chain::ArpLane(row - PatternGeometry::kFirstLane)))));
            setPatternLength(id, row < PatternGeometry::kFirstLane ? -1 : row - PatternGeometry::kFirstLane, length + way);
            return;
        }
    }
    // Over a Macro, the wheel turns it (1%, Ctrl finer); elsewhere in a section it scrolls the section's rows.
    if (hit && hit->section && std::fabs(delta.y) > std::fabs(delta.x)) {
        TesseraModule* m = ctx.module();
        const Modulator* mod =
            m && hit->kind == Kind::ModulatorRow ? findModulator(m->song(), ModulatorId(hit->id)) : nullptr;
        if (mod && isMacro(*mod) && !scrolling) {
            float step = (mods.ctrl ? 0.002f : 0.01f) * (delta.y > 0 ? 1.f : -1.f);
            deviceActions::setKnob(ctx, macroRef(*mod), std::clamp(shownValue(macroRef(*mod)) + step, 0.f, 1.f));
            return;
        }
        sectionScroll[hit->section] -= delta.y * 0.5f;
        keepScrolling();
        return;
    }
    if (pos.x < chainLeft)
        return;
    // A vertical turn over a tag steps it once; anything else scrolls the chain.
    if (hit && !scrolling && hit->kind == Kind::Tag && !ctx.mappingModulator &&
        std::fabs(delta.y) > std::fabs(delta.x)) {
        TagRef t = tagRefs[size_t(hit->tag)];
        if (t.spec.family != Family::Channels) {
            focusedTag = t;
            setIndex(t, indexOf(t) + (delta.y > 0 ? 1 : -1));
            return;
        }
    }
    // A row wider than the strip scrolls sideways.
    float most = std::max(0.f, contentWidth - (box.size.x - chainLeft));
    scrollX = std::clamp(scrollX - (delta.x != 0 ? delta.x : delta.y), 0.f, most);
    keepScrolling();
}

CursorShape DeviceStrip::hoverCursor(Vec pos, Modifiers mods) {
    const Part* hit = partAt(pos);
    hovered = hit ? int(hit - parts.data()) : -1;
    if (!hit)
        return CursorShape::Arrow;
    switch (hit->kind) {
    case Kind::Tag: {
        const TagRef& t = tagRefs[size_t(hit->tag)];
        if (ctx.mappingModulator)
            return reachableNow(t.ref) ? CursorShape::ResizeV : CursorShape::NotAllowed;
        return t.spec.family == Family::Channels || t.spec.iconOnly() ? CursorShape::Hand : CursorShape::ResizeH;
    }
    case Kind::CardHeader:
        return hit->device < kBranchBase ? CursorShape::Move : CursorShape::Arrow;
    case Kind::PatternGrid: {
        PatternGeometry g(hit->rect, hit->param);
        int row = g.rowAt(pos.y);
        if (ctx.mappingModulator) {
            if (row < PatternGeometry::kFirstLane || pos.x >= g.cellsRight())
                return CursorShape::NotAllowed;
            auto lane = chain::ArpLane(row - PatternGeometry::kFirstLane);
            ParamRef ref{ParamRef::Kind::Device, hit->id,
                         uint16_t(pos.x < g.cellsX() ? chain::arpLaneShift(lane)
                                                     : chain::arpLaneFirst(lane) + g.columnAt(pos.x))};
            return reachableNow(ref) ? CursorShape::ResizeV : CursorShape::NotAllowed;
        }
        if (row < 0 || pos.x < g.cellsX())
            return row >= PatternGeometry::kFirstLane ? CursorShape::ResizeH : CursorShape::Arrow;
        if (pos.x >= g.cellsRight())
            return CursorShape::ResizeH;
        return row >= PatternGeometry::kFirstLane ? CursorShape::ResizeV : CursorShape::Hand;
    }
    case Kind::Card:
    case Kind::Tile:
    case Kind::Caption:
    case Kind::ModSection:
    case Kind::Settings:
        return CursorShape::Arrow;
    case Kind::ModulatorRow: {
        const Modulator* mod = ctx.module() ? findModulator(ctx.module()->song(), ModulatorId(hit->id)) : nullptr;
        if (mod && isMacro(*mod) && !ctx.mappingModulator)
            return hit->param != 0 ? CursorShape::ResizeV : CursorShape::ResizeH;
        return CursorShape::Hand;
    }
    default:
        return CursorShape::Hand;
    }
}

// ---- Drawing --------------------------------------------------------------------------------------------------

void DeviceStrip::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, dc.ground);
    nvgFill(vg);
    nvgBeginPath(vg);
    nvgRect(vg, 0, box.size.y - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
    const Track* t = ctx.module() ? track() : nullptr;
    if (!t)
        return;
    if (!deviceActions::stripOpen(ctx) || squeezed()) {
        drawClosed(vg);
        return;
    }
    nvgSave(vg);
    nvgIntersectScissor(vg, 0, 0, box.size.x, box.size.y);
    drawSections(vg, true);
    drawSwitch(vg);
    nvgRestore(vg);
}

namespace {

/// A small plus with arms `arm` long, centred on `m`.
void drawPlus(NVGcontext* vg, Vec m, float arm, NVGcolor color) {
    nvgBeginPath(vg);
    nvgRect(vg, m.x - arm, m.y - 0.65f, 2 * arm, 1.3f);
    nvgRect(vg, m.x - 0.65f, m.y - arm, 1.3f, 2 * arm);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

/// A dashed outline just inside `r`: something that isn't there yet, to add.
void dashedOutline(NVGcontext* vg, Rect r, NVGcolor color) {
    constexpr float kStep = 6, kDash = 3.5f;
    float left = r.pos.x + 0.5f, right = r.getRight() - 0.5f, up = r.pos.y + 0.5f, down = r.getBottom() - 0.5f;
    nvgBeginPath(vg);
    for (float x = left + 2; x < right - 2; x += kStep)
        for (float y : {up, down}) {
            nvgMoveTo(vg, x, y);
            nvgLineTo(vg, std::min(x + kDash, right - 2), y);
        }
    for (float y = up + 2; y < down - 2; y += kStep)
        for (float x : {left, right}) {
            nvgMoveTo(vg, x, y);
            nvgLineTo(vg, x, std::min(y + kDash, down - 2));
        }
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1);
    nvgStroke(vg);
}

/// Text written upward, centred on `m`.
void verticalText(NVGcontext* vg, const draw::TextStyle& style, Vec m, const std::string& text) {
    nvgSave(vg);
    nvgTranslate(vg, m.x, m.y);
    nvgRotate(vg, float(-M_PI / 2));
    draw::text(vg, style, 0, 0, text);
    nvgRestore(vg);
}

} // namespace

std::pair<uint64_t, uint64_t> DeviceStrip::stripKeys() {
    TesseraModule* m = ctx.module();
    auto mixRef = [](uint64_t h, const ParamRef& r) {
        return hashMix(hashMix(hashMix(h, double(r.kind)), double(r.owner)), double(r.param));
    };
    uint64_t h = hashMix(0, double(m->songRevision()));
    for (double v : {double(box.size.x), double(box.size.y), double(scrollX), double(chainLeft),
                     double(hasGesture()), double(tagPanelOpen()), double(ctx.mappingModulator),
                     double(ctx.state().selectedDevice), double(ctx.trackChainOpened), double(shownClip.value)})
        h = hashMix(h, v);
    for (const std::vector<uint64_t>* list :
         {&ctx.state().stripDevices, &ctx.state().stripModulators, &ctx.state().stripSections}) {
        h = hashMix(h, double(list->size()));
        for (uint64_t x : *list)
            h = hashMix(h, double(x));
    }
    h = hashMix(h, focusedTag ? 1 + double(focusedTag->spec.family) : 0);
    if (focusedTag)
        h = mixRef(h, focusedTag->ref);
    h = hashMix(h, panelTag ? 1 + double(panelTag->spec.family) : 0);
    if (panelTag)
        h = mixRef(h, panelTag->ref);
    if (knobPreview)
        h = hashMix(mixRef(h, knobPreview->first), double(knobPreview->second));
    if (amountPreview)
        h = hashMix(mixRef(h, amountPreview->first), double(amountPreview->second));
    if (directionPreview)
        h = hashMix(hashMix(h, double(directionPreview->first)), double(directionPreview->second));
    if (channelPreview)
        h = hashMix(hashMix(h, double(channelPreview->first)), double(channelPreview->second));
    for (const Part& p : parts) {
        for (double v : {double(p.kind), double(p.rect.pos.x), double(p.rect.pos.y), double(p.rect.size.x),
                         double(p.rect.size.y), double(p.device), double(p.param), double(p.id), double(p.tag),
                         double(p.tile), double(p.first), double(p.last), double(p.dim)})
            h = hashMix(h, v);
    }
    // A tag that a modulator or a lane moves changes as it plays: it is drawn live, every frame, over the layer.
    tagLive.assign(tagRefs.size(), false);
    for (size_t i = 0; i < tagRefs.size(); i++) {
        const TagRef& t = tagRefs[i];
        tagLive[i] = t.spec.family != Family::Channels && (modulationsOn(m->song(), t.ref) > 0 || m->automated(t.ref));
    }
    // Each layer repaints only for hovering what it lights up: the tags theirs, the chain its buttons and links.
    Kind hot = hovered >= 0 && size_t(hovered) < parts.size() ? parts[size_t(hovered)].kind : Kind::ClosedBar;
    bool onTag = hot == Kind::Tag || hot == Kind::Switch || hot == Kind::TagBadge;
    bool onChain = !onTag && hot != Kind::ClosedBar && hot != Kind::Tile && hot != Kind::Card && hot != Kind::Frame &&
                   hot != Kind::Caption && hot != Kind::PatternGrid && hot != Kind::AddModulator &&
                   hot != Kind::ModulatorRow && hot != Kind::ModCount && hot != Kind::ModSection &&
                   hot != Kind::ModFold && hot != Kind::Settings && hot != Kind::SourceTrack && hot != Kind::SourceOwn;
    uint64_t tagHover = onTag ? hashMix(h, double(hovered)) : hashMix(h, hasGesture() && hovered >= 0 ? -2 : -1);
    return {hashMix(h, onChain ? double(hovered) : -1), tagHover};
}

void DeviceStrip::paintChain(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    nvgSave(vg);
    nvgIntersectScissor(vg, chainLeft, 0, box.size.x - chainLeft, box.size.y);
    // A clip's own chain sits on a wash of its colour, so it never reads as the track's.
    if (deviceActions::shownChain(ctx).isClip()) {
        nvgBeginPath(vg);
        nvgRect(vg, chainLeft, 0, box.size.x - chainLeft, box.size.y - 1);
        nvgFillColor(vg, nvgLerpRGBA(dc.ground, clipTint(), 0.07f));
        nvgFill(vg);
    }
    const Playhead* branch = branchPlayhead();
    NVGcolor branchColor = branch ? theme::playheadColor(branch->color) : c.accent;
    std::string only = branch ? branch->name + " only" : "";
    draw::TextStyle spine{theme::fonts::uiStrong(), 10, branchColor, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    float radius = mx::kDeviceCardRadius;
    // Grounds first: the blocks sit on them.
    for (size_t i = 0; i < parts.size(); i++) {
        const Part& p = parts[i];
        bool hot = int(i) == hovered;
        if (p.kind == Kind::Settings && p.device < 0 && !p.fixed) {
            // Song or track settings in a narrow pane scroll with the chain, away from their list: their own outline.
            draw::roundedRect(vg, p.rect.grow(Vec(1, 1)), radius + 1, dc.modsEdge);
        } else if (p.kind == Kind::Frame) {
            draw::roundedRect(vg, p.rect, radius, nvgLerpRGBA(dc.ground, branchColor, 0.07f));
            verticalText(vg, spine, Vec(p.rect.pos.x + mx::kDeviceSpine / 2, p.rect.getCenter().y),
                         draw::ellipsize(vg, spine, only, p.rect.size.y - 10));
        } else if (p.kind == Kind::Slot) {
            draw::roundedRect(vg, p.rect, radius, nvgLerpRGBA(dc.ground, branchColor, hot ? 0.13f : 0.05f));
            if (hot)
                draw::roundedRectStroke(vg, p.rect, radius, branchColor, 1);
            else
                dashedOutline(vg, p.rect, nvgTransRGBAf(branchColor, 0.6f));
            Vec plus(p.rect.getCenter().x, p.rect.pos.y + 11);
            drawPlus(vg, plus, 4, branchColor);
            float from = plus.y + 7, to = p.rect.getBottom() - 3;
            verticalText(vg, spine, Vec(plus.x, (from + to) / 2), draw::ellipsize(vg, spine, only, to - from));
        }
    }
    for (size_t i = 0; i < parts.size(); i++) {
        const Part& p = parts[i];
        bool hot = int(i) == hovered;
        switch (p.kind) {
        case Kind::Insert:
        case Kind::FramePlus: {
            // In a playhead's frame, in its colour.
            bool own = p.kind == Kind::FramePlus || p.device >= kBranchBase;
            if (hot)
                draw::roundedRect(vg, p.rect.shrink(Vec(1, 0)), mx::kDeviceCardRadius,
                                  nvgTransRGBAf(own ? branchColor : c.text0, own ? 0.3f : 0.12f));
            drawPlus(vg, p.rect.getCenter(), 4, own ? branchColor : hot ? c.text0 : dc.idle);
            break;
        }
        case Kind::ChainStub:
            drawStub(vg, p, hot);
            break;
        case Kind::AddTile: {
            Rect r = p.rect;
            if (hot)
                draw::roundedRect(vg, r, mx::kDeviceCardRadius, nvgTransRGBAf(c.text0, 0.12f));
            if (!chain().empty()) {
                // After the last block: a plain +.
                drawPlus(vg, r.getCenter(), 4.5f, hot ? c.text0 : c.text1);
                break;
            }
            dashedOutline(vg, r, hot ? c.text2 : dc.tagEdge);
            draw::TextStyle add{theme::fonts::ui(), theme::metrics::kTextUi, hot ? c.text0 : c.text1,
                                NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            float w = 14 + draw::textWidth(vg, add, "Add device"), left = r.getCenter().x - w / 2;
            drawPlus(vg, Vec(left + 4, r.getCenter().y), 3.5f, add.color);
            draw::text(vg, add, left + 14, r.getCenter().y, "Add device");
            const Clip* shown = deviceActions::shownNoteClip(ctx);
            if (chain().empty() && !(shown && shown->hasOwnChain)) {
                draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextUi, c.text2,
                                     NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
                draw::text(vg, hint, r.getRight() + 14, r.getCenter().y,
                           draw::ellipsize(
                               vg, hint, "Devices change the notes on their way out: arpeggiator, chord, scale, echo…",
                               box.size.x - r.getRight() - 20));
            }
            break;
        }
        case Kind::Card:
            drawCard(vg, p);
            break;
        default:
            break;
        }
    }
    // The frame's line lies over its blocks, so it runs unbroken around them.
    for (const Part& p : parts)
        if (p.kind == Kind::Frame)
            draw::roundedRectStroke(vg, p.rect.grow(Vec(1, 1)), radius + 1, nvgTransRGBAf(branchColor, 0.85f), 1.3f);
    nvgRestore(vg);
}

void DeviceStrip::paintTags(NVGcontext* vg) {
    nvgSave(vg);
    nvgIntersectScissor(vg, chainLeft, 0, box.size.x - chainLeft, box.size.y);
    for (size_t i = 0; i < parts.size(); i++)
        if ((parts[i].kind == Kind::Tag || parts[i].kind == Kind::Switch) && !isLive(parts[i]))
            drawTag(vg, parts[i], int(i) == hovered);
    // Each picture's name, over the picture, where a device has several.
    draw::TextStyle name{theme::fonts::ui(), mx::kDeviceTileText, theme::colors().text2,
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    for (const Part& p : parts)
        if (p.kind == Kind::Tile && p.tag >= 0 && size_t(p.tag) < tileNames.size())
            draw::text(vg, name, p.rect.pos.x + 5, p.rect.pos.y + 8.5f, tileNames[size_t(p.tag)]);
    nvgRestore(vg);
}

bool DeviceStrip::isLive(const Part& p) const {
    return p.tag >= 0 && size_t(p.tag) < tagLive.size() && tagLive[size_t(p.tag)];
}

void DeviceStrip::drawCard(NVGcontext* vg, const Part& cardPart) {
    const Device* dp = cardDevice(cardPart.device);
    if (!dp)
        return;
    const Device& d = *dp;
    int index = cardPart.device;
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    Rect r = cardPart.rect;
    float radius = mx::kDeviceCardRadius;
    bool selected = partSelected(cardPart);
    NVGcolor tint = tintOf(d, index);
    // Its outline lies around it, one for the whole block, its modulators' part included.
    NVGcolor border = selected ? c.select : dc.cardEdge;
    // A device modulator being mapped outlines its own device: the only one it may reach.
    if (ctx.mappingModulator) {
        ModulatorPlace place;
        if (findModulator(ctx.module()->song(), ModulatorId(ctx.mappingModulator), &place) &&
            place.level == ModLevel::Device && place.device == d.id)
            border = deviceActions::colorOf(ModulatorId(ctx.mappingModulator));
    }
    draw::roundedRect(vg, r.grow(selected ? Vec(1.5f, 1.5f) : Vec(1, 1)), radius + 1, border);
    draw::roundedRect(vg, r, radius, dc.card);

    float mid = r.pos.y + mx::kDeviceCardHeader / 2;
    draw::TextStyle small{theme::fonts::ui(), mx::kDeviceTagText, c.text1, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    for (size_t i = 0; i < parts.size(); i++) {
        const Part& p = parts[i];
        if (p.device != index)
            continue;
        bool hot = int(i) == hovered;
        switch (p.kind) {
        case Kind::CardHeader:
            if (index < kBranchBase) {
                // The grip, faint: the title is what you drag.
                nvgBeginPath(vg);
                for (int col = 0; col < 2; col++)
                    for (int row = -1; row <= 1; row++)
                        nvgCircle(vg, p.rect.pos.x + 5 + float(col) * 3, mid + float(row) * 3, 0.8f);
                nvgFillColor(vg, hot || int(d.id.value) == int(draggedDevice) ? c.text0 : dc.idle);
                nvgFill(vg);
            }
            break;
        case Kind::Power: {
            tiles::drawTitleButton(vg, p.rect, icons::dev::kPower, d.on ? tint : hot ? c.text0 : dc.idle, hot);
            Rect icon(p.rect.getRight() + 3, mid - mx::kDeviceCellIcon / 2, mx::kDeviceCellIcon, mx::kDeviceCellIcon);
            draw::linePaths(vg, tags::iconOf(d.type), icon, d.on ? tint : dc.idle);
            draw::TextStyle name{theme::fonts::uiStrong(), theme::metrics::kTextUi, d.on ? c.text0 : c.text2,
                                 NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            draw::text(vg, name, icon.getRight() + 5, mid, nameOf(d));
            break;
        }
        case Kind::Modulators: {
            // How many modulators the device has of its own, in the first one's colour; lit while they show.
            bool open = deviceModsShown(d.id), any = !d.modulators.empty();
            NVGcolor color = any ? deviceActions::colorOf(d.modulators.front().id) : hot || open ? c.text0 : c.text1;
            tiles::drawTitleButton(vg, p.rect, icons::dev::kWave, color, hot, open,
                                   any ? std::to_string(d.modulators.size()) : "");
            break;
        }
        case Kind::Menu:
            tiles::drawTitleButton(vg, p.rect, icons::kMore, hot ? c.text0 : c.text1, hot);
            break;
        case Kind::PlayheadChip:
            drawPlayheadChip(vg, d, p, hot);
            break;
        case Kind::PatternReset:
            tiles::drawTitleButton(vg, p.rect, icons::dev::kReset, hot ? c.text0 : c.text1, hot);
            break;
        case Kind::Chance:
            tiles::drawChance(vg, p.rect, d.variation, hot, ownLine(d));
            break;
        case Kind::AddPlayhead:
            tiles::drawTitleButton(vg, p.rect, icons::kAdd, hot ? c.text0 : c.text1, hot);
            break;
        case Kind::MotionNotes:
        case Kind::MotionJoin:
        case Kind::MotionLeave: {
            NVGcolor color = theme::playheadColor(d.color);
            bool count = p.kind == Kind::MotionNotes;
            int notes = count ? motionNoteCount(d.id) : 0;
            bool lit = count && notes > 0;
            draw::roundedRect(vg, p.rect, radius,
                              lit   ? nvgLerpRGBA(dc.tag, color, hot ? 0.4f : 0.25f)
                              : hot ? dc.tagHover
                                    : dc.tag);
            small.color = lit || (hot && !count) ? c.text0 : count ? c.text2 : c.text1;
            draw::text(vg, small, p.rect.getCenter().x, mid,
                       count                        ? (notes == 1 ? "1 note" : std::to_string(notes) + " notes")
                       : p.kind == Kind::MotionJoin ? "+ Selected"
                                                    : "− Selected");
            break;
        }
        default:
            break;
        }
    }
    if (d.type == DeviceType::Playheads && d.playheads.empty() && !cardFolded(d.id)) {
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextUi, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        float hx = r.pos.x;
        for (const Part& p : parts)
            if (p.kind == Kind::CardHeader && p.device == index)
                hx = p.rect.pos.x + 10;
        draw::text(vg, hint, hx, (r.pos.y + mx::kDeviceCardHeader + r.getBottom()) / 2,
                   "Add a playhead with + to read the clip");
    }
}

void DeviceStrip::drawCaptions(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    draw::TextStyle right{theme::fonts::ui(), mx::kDeviceCaptionText, c.text2, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    draw::TextStyle inside{theme::fonts::ui(), mx::kDeviceTileText, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    for (const Part& p : parts) {
        if (p.kind != Kind::Caption || p.rect.getRight() < chainLeft || p.rect.pos.x > box.size.x)
            continue;
        auto it = captions.find(p.id);
        if (it == captions.end())
            continue;
        Caption& caption = it->second;
        const draw::TextStyle& style = p.param == 1 ? inside : right;
        if (caption.shownWidth != p.rect.size.x) {
            caption.shownWidth = p.rect.size.x;
            caption.shown = draw::ellipsize(vg, style, caption.text, p.rect.size.x);
        }
        draw::text(vg, style, p.param == 1 ? p.rect.pos.x : p.rect.getRight(), p.rect.getCenter().y, caption.shown);
    }
}

std::string DeviceStrip::tagTip(const TagRef& t) {
    // Each lane and modulation, with the values it moves the setting between.
    const devices::ParamInfo* info = deviceActions::infoOf(ctx.module()->song(), t.ref);
    auto valueText = [&](float n) {
        if (!info || t.spec.family == Family::Channels)
            return std::string();
        if (t.spec.family == Family::Direction)
            return devices::format(*info, n);
        const tags::ValueList& list = listOf(t);
        return list.values.empty() ? devices::format(*info, n)
                                   : list.labels[size_t(list.nearest(devices::display(*info, n)))];
    };
    // An icon has no words: its name and value are here.
    std::string text = t.spec.family == Family::Direction ? "Direction" : info ? info->name : "";
    if (t.spec.family == Family::Toggle) {
        bool on = shownValue(t.ref) >= 0.5f;
        text += std::string(on ? ": on" : ": off") + ". Click to switch it " + (on ? "off" : "on");
    } else if (t.spec.family == Family::Channels) {
        const Device* d = findDevice(ctx.module()->song(), DeviceId(t.ref.owner));
        text += (d ? ": " + tags::channelsText(channelsOf(*d)) : "") + ". Click to pick, double-click for any";
    } else {
        const tags::ValueList& list = listOf(t);
        int i = indexOf(t);
        text += (i >= 0 && i < list.size() ? ": " + list.labels[size_t(i)] : "") +
                ". Click for every choice, drag or scroll to change, double-click to reset";
    }
    for (const Span& sp : spansOn(t.ref))
        if (!sp.who.empty())
            text += "\n" + sp.who + ": " + valueText(sp.from) + " to " + valueText(sp.to);
    if (t.spec.family != Family::Channels && ctx.module()->automated(t.ref))
        text += "\nClick the A to show its lane";
    return text;
}

std::string DeviceStrip::cardTip(const Part& p) {
    const Device* d = p.device >= 0 ? cardDevice(p.device) : nullptr;
    bool rail = p.kind == Kind::ModFold && p.fixed;
    ModLevel level = ModLevel(p.param);
    std::string whose = level == ModLevel::Song ? "the song's" : level == ModLevel::Clip ? "the clip's" : "the track's";
    switch (p.kind) {
    case Kind::ModFold:
        return rail ? "Show or fold " + whose + " modulators" : "";
    case Kind::ModCount:
        return "Show " + whose + " modulators";
    case Kind::ModulatorRow: {
        // On a rail a modulator is an icon: its name is here.
        const Modulator* mod = p.param != 0 ? findModulator(ctx.module()->song(), ModulatorId(p.id)) : nullptr;
        return mod ? mod->name +
                         (isMacro(*mod) ? ": drag up or down, click for its settings" : ": click for its settings")
                   : "";
    }
    case Kind::AddModulator:
        return p.device >= 0 && d ? "Add a modulator that moves only " + nameOf(*d)
                                  : "Add a modulator to " + whose + " list";
    case Kind::Insert:
        return "Add a device here";
    case Kind::FramePlus:
    case Kind::Slot:
        return "Add a device that only this playhead plays through";
    case Kind::AddTile:
        return "Add a device at the end";
    default:
        break;
    }
    if (!d)
        return "";
    switch (p.kind) {
    case Kind::Power:
        return d->on ? "On. Click to switch " + nameOf(*d) + " off: notes pass through it unchanged"
                     : "Off. Click to switch " + nameOf(*d) + " on";
    case Kind::Modulators:
        return (deviceModsShown(d->id) ? "Hide" : "Show") + std::string(" the modulators of ") + nameOf(*d) +
               (d->modulators.empty() ? ", to add the first one" : "");
    case Kind::Menu:
        return "More: rename, fold, copy, move, delete";
    case Kind::CardHeader:
        return p.device >= kBranchBase ? "Double-click to fold or unfold. Right-click for more"
                                       : "Drag to move, Ctrl+drag to copy, double-click to fold or unfold";
    case Kind::Tile:
        // With one picture its words are in it already.
        return tags::tilesOf(d->type).size() > 1 && captions.count(p.id) && p.tile != tiles::kLineTile
                   ? tags::caption(d->type, p.tile, captions[p.id].values)
                   : "";
    case Kind::Chance:
        return ownLine(*d)        ? "Custom pattern. Click to change"
               : d->variation < 1 ? "Random seed: new each pass. Click to change"
                                  : "Random seed: " + std::to_string(d->variation) + ". Click to change";
    case Kind::AddPlayhead:
        return "Add a playhead";
    case Kind::MotionNotes:
        return "Select the notes that move with it";
    case Kind::MotionJoin:
        return "The selected notes move with it";
    case Kind::MotionLeave:
        return "The selected notes stop moving with it";
    default:
        return "";
    }
}

void DeviceStrip::updateTip() {
    std::string want;
    if (hovered >= 0 && size_t(hovered) < parts.size() && ctx.module() && !hasGesture() && !ctx.mappingModulator &&
        !tagPanelOpen() && !menus::openMenu()) {
        const Part& p = parts[size_t(hovered)];
        want = (p.kind == Kind::Tag || p.kind == Kind::Switch || p.kind == Kind::TagBadge) && p.tag >= 0
                   ? tagTip(tagRefs[size_t(p.tag)])
                   : cardTip(p);
    }
    if (hovered >= 0 && size_t(hovered) < parts.size() && ctx.module() && !hasGesture() &&
        (parts[size_t(hovered)].kind == Kind::SourceTrack || parts[size_t(hovered)].kind == Kind::SourceOwn)) {
        const Part& p = parts[size_t(hovered)];
        if (const Clip* clip = ctx.module()->song().findClip(ClipId(p.id))) {
            std::string name = clip->name.empty() ? std::string("This clip") : clip->name;
            bool own = clip->usesOwnChain();
            if (p.kind == Kind::SourceTrack)
                want = own ? name + " skips the track's devices. Click to play it through them again"
                           : name + " plays through the track's devices, like every clip on the track";
            else
                want = own                 ? name + " plays through its own devices: the track's are skipped for it"
                       : clip->hasOwnChain ? "Click: " + name + " plays through its own devices again"
                                           : "Click: " + name + " gets its own devices, a copy of the track's";
        }
    }
    if (hovered >= 0 && size_t(hovered) < parts.size() && parts[size_t(hovered)].kind == Kind::PlayheadChip &&
        ctx.module() && !hasGesture()) {
        const Part& p = parts[size_t(hovered)];
        if (const Playhead* ph = findPlayhead(ctx.module()->song(), PlayheadId(p.id))) {
            bool on = playheads::isOn(*ph);
            if (localMouse().x < p.rect.pos.x + kChipDot)
                want = ph->name + (on ? ": on. Click to turn it off" : ": off. Click to turn it on") + " (" +
                       shortcutLabel(Action::MutePlayhead) + " for the shown one). Alt+click solos it";
            else
                want = ph->name + ": click to show its settings. Right-click for more";
        }
    }
    if (hovered >= 0 && size_t(hovered) < parts.size() && ctx.module() && !hasGesture()) {
        const Part& p = parts[size_t(hovered)];
        if (p.kind == Kind::PatternReset)
            want = "Starts the line again from a plain rising arpeggio: notes 1 2 3 4, every row back to its default";
        if (p.kind == Kind::PatternGrid && !menus::openMenu()) {
            PatternGeometry g(p.rect, p.param);
            Vec mouse = localMouse();
            int row = g.rowAt(mouse.y);
            if (ctx.mappingModulator)
                want = row >= PatternGeometry::kFirstLane && mouse.x < g.cellsX()
                           ? "Click: the modulator moves every step of this row by 50%. Drag up or down for how far"
                       : row >= PatternGeometry::kFirstLane && mouse.x < g.cellsRight()
                           ? "Click: the modulator moves this step by 50%. Drag up or down for how far"
                           : "";
            else if (row >= PatternGeometry::kFirstLane && mouse.x < g.cellsX()) {
                static const char* const kRows[] = {"Velocity", "Gate", "Octave", "Move"};
                auto lane = chain::ArpLane(row - PatternGeometry::kFirstLane);
                want = std::string(kRows[int(lane)]) +
                       ", every step: " + stepText(lane, patternValue(DeviceId(p.id), chain::arpLaneShift(lane))) +
                       ". Click for every choice, drag or scroll to change, right-click to modulate or automate";
            } else if (row >= 0 && mouse.x >= g.cellsRight())
                want = "This row's length in steps: drag left or right (its end line follows), turn the wheel, or "
                       "double-click for 16. Rows of different lengths "
                       "drift against each other";
            else if (row >= PatternGeometry::kFirstLane && mouse.x >= g.cellsX()) {
                int knob = chain::arpLaneFirst(chain::ArpLane(row - PatternGeometry::kFirstLane)) + g.columnAt(mouse.x);
                want = std::string(arpInfo(knob).name) + " " +
                       stepText(chain::ArpLane(row - PatternGeometry::kFirstLane), patternValue(DeviceId(p.id), knob)) +
                       (row - PatternGeometry::kFirstLane == int(chain::ArpLane::Gate) ? ": drag up or down, or sideways to make it longer"
                                                              : ": drag up or down, or sideways to paint a run") +
                       ". Click the top or bottom half to step it; double-click resets; right-click to automate";
            } else if (row >= 0 && row < PatternGeometry::kFirstLane && mouse.x >= g.cellsX())
                want = "Click: this held note plays on this step (1 is the lowest); light several for a chord, none "
                       "for a rest. Drag along the row to light or clear a run. Past the notes held, rows wrap around";
        }
    }
    if (want != tipText) {
        tipText = want;
        tip.leave();
        tip.setText(want);
        if (!want.empty())
            tip.enter();
    }
    tip.step();
}

void DeviceStrip::drawPlayheadChip(NVGcontext* vg, const Device& d, const Part& part, bool hot) {
    const theme::Palette& c = theme::colors();
    if (part.param < 0 || part.param >= int(d.playheads.size()))
        return;
    const Playhead& p = d.playheads[size_t(part.param)];
    const Playhead* shown = shownPlayhead(d);
    bool selected = shown && shown->id == p.id;
    NVGcolor color = theme::playheadColor(p.color);
    if (selected || hot)
        draw::roundedRect(vg, part.rect, mx::kDeviceCardRadius,
                          selected ? nvgLerpRGBA(c.bg2, color, 0.22f) : nvgTransRGBAf(c.text0, 0.1f));
    Vec mid = part.rect.getCenter();
    // Its dot: filled when it plays, hollow when it is off; a curve or a lane on its On switches it as the song plays.
    bool on = deviceActions::playheadPlaysNow(ctx, p);
    nvgBeginPath(vg);
    nvgCircle(vg, part.rect.pos.x + 8.5f, mid.y, on ? 3.5f : 3);
    if (!on) {
        nvgStrokeColor(vg, color);
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
    } else {
        nvgFillColor(vg, color);
        nvgFill(vg);
    }
    draw::TextStyle name{selected ? theme::fonts::uiStrong() : theme::fonts::ui(), mx::kDeviceTagText,
                         selected ? c.text0 : (on ? c.text1 : c.text2), NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::string label = p.solo ? "S · " + p.name : p.name;
    draw::text(vg, name, part.rect.pos.x + kChipDot, mid.y, label);
}

void DeviceStrip::drawTag(NVGcontext* vg, const Part& part, bool hot) {
    if (part.tag < 0 || part.tag >= int(tagRefs.size()))
        return;
    TesseraModule* m = ctx.module();
    const TagRef& t = tagRefs[size_t(part.tag)];
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    const Device* d = cardDevice(part.device);
    const devices::ParamInfo* info = deviceActions::infoOf(m->song(), t.ref);
    if (!d || !info)
        return;
    Rect r = part.rect;
    float radius = mx::kDeviceTagRadius;
    bool mapping = ctx.mappingModulator != 0;
    bool lit = mapping && t.spec.family != Family::Channels && reachableNow(t.ref);
    bool automated = t.spec.family != Family::Channels && m->automated(t.ref);
    NVGcolor laneColor = c.accent;
    if (automated) {
        std::vector<FoundLane> lanes = lanesTurning(m->song(), t.ref);
        if (!lanes.empty())
            laneColor = deviceActions::laneColor(m->song(), lanes.front());
    }
    bool active = focusedTag && *focusedTag == t &&
                  ((hasGesture() && hovered >= 0) || (panelTag && *panelTag == t && tagPanelOpen()));
    nvgSave(vg);
    nvgGlobalAlpha(vg, (d->on ? 1.f : 0.4f) * (mapping && !lit ? 0.3f : 1.f));

    tiles::Cell cell{r,       t.spec.icon, "",       hot ? c.text0 : c.text1, hot ? dc.tagHover : dc.tag,
                     c.text0, part.first,  part.last};
    std::optional<NVGcolor> edge;
    if (lit) {
        NVGcolor mc = deviceActions::colorOf(ModulatorId(ctx.mappingModulator));
        cell.face = nvgLerpRGBA(dc.tag, mc, 0.25f);
        edge = mc;
    } else if (automated) {
        // A lane sets it: the whole cell takes the lane's colour.
        cell.face = nvgLerpRGBA(dc.tag, laneColor, hot ? 0.34f : 0.26f);
        cell.ink = nvgLerpRGBA(c.text0, laneColor, 0.35f);
    }
    if (active)
        edge = t.tint;
    else if (!edge && focusedTag && *focusedTag == t)
        edge = nvgTransRGBAf(t.tint, 0.6f);

    bool idle = part.dim;
    if (t.spec.family == Family::Toggle) {
        // Tinted while on, faint while off; as it plays now when something moves it.
        idle = idle || shownValue(t.ref) < 0.5f;
        cell.icons = t.tint;
    } else {
        if (t.spec.family != Family::Channels)
            if (const char* own = tags::choiceIcon(t.type, t.ref.param, indexOf(t)); own[0])
                cell.icon = own;
        if (t.spec.iconOnly()) {
            cell.icons = t.tint;
        } else {
            tags::Values v;
            if (t.spec.family == Family::Channels)
                v.channels = channelsOf(*d);
            else if (t.spec.family == Family::Direction) {
                ParamRef step = t.ref;
                step.param = uint16_t(playheads::knob::kOrderStep);
                if (const float* s = findParam(m->song(), step))
                    v.v[size_t(playheads::knob::kOrderStep)] =
                        devices::display(*devices::playheadParamInfo(playheads::knob::kOrderStep), *s);
            }
            cell.label = tagLabel(*this, t, v);
        }
    }
    if (idle)
        cell.icons = cell.ink = dc.idle;
    tiles::drawCell(vg, cell);
    if (edge)
        draw::roundedRectStroke(vg, r, radius, *edge, active || lit ? 1.5f : 1);

    // Along its bottom edge, the depth line: how far each lane and modulation moves it across its whole range, and
    // where it is now. A second one runs just over the first; the hover note names them all.
    if (t.spec.family != Family::Channels) {
        std::vector<Span> spans = spansOn(t.ref);
        float x0 = r.pos.x + 2, w = r.size.x - 4;
        for (size_t k = 0; k < spans.size() && k < 2; k++) {
            float y = r.getBottom() - 2 - float(k) * 2.5f;
            draw::roundedRect(vg, Rect(x0, y, w, 2), 1, nvgTransRGBAf(spans[k].color, 0.28f));
            float a = x0 + spans[k].from * w, b = x0 + spans[k].to * w;
            draw::roundedRect(vg, Rect(a, y, std::max(2.f, b - a), 2), 1, spans[k].color);
        }
        if (!spans.empty()) {
            float live = std::clamp(shownValue(t.ref), 0.f, 1.f);
            nvgBeginPath(vg);
            nvgCircle(vg, x0 + live * w, r.getBottom() - 1, 2);
            nvgFillColor(vg, c.text0);
            nvgFill(vg);
        }
    }
    // On its corner: an "A" in the lane's colour when a lane sets it (a click shows the lane).
    Vec corner(r.getRight() - 5, r.pos.y + 2);
    if (automated) {
        bool badgeHot = hovered >= 0 && parts[size_t(hovered)].kind == Kind::TagBadge &&
                        parts[size_t(hovered)].tag == part.tag;
        nvgBeginPath(vg);
        nvgCircle(vg, corner.x, corner.y, badgeHot ? 6.5f : 5.5f);
        nvgFillColor(vg, laneColor);
        nvgFill(vg);
        nvgStrokeColor(vg, dc.card);
        nvgStrokeWidth(vg, 1.5f);
        nvgStroke(vg);
        draw::TextStyle a{theme::fonts::uiStrong(), 8, c.onTile, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, a, corner.x, corner.y + 0.5f, "A");
    }
    nvgRestore(vg);
}

namespace {

/// Names a list of clips as a sentence does: "Fill", "Fill and Break", "Fill, Break and Outro".
std::string namesOf(const std::vector<std::string>& names) {
    std::string out;
    for (size_t i = 0; i < names.size(); i++)
        out += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
    return out;
}

/// A clip's name as the strip says it.
std::string clipName(const Clip& clip) { return clip.name.empty() ? "This clip" : clip.name; }

/// The clips on a track that play through their own chain, other than `except`.
std::vector<std::string> skippers(const Song& song, const Track& t, ClipId except) {
    std::vector<std::string> names;
    std::vector<ClipId> seen;
    auto add = [&](ClipId id) {
        const Clip* c = song.findClip(id);
        if (!c || id == except || !c->usesOwnChain() || std::find(seen.begin(), seen.end(), id) != seen.end())
            return;
        seen.push_back(id);
        names.push_back(clipName(*c));
    };
    for (const ClipSlot& s : t.slots)
        if (s.clip)
            add(*s.clip);
    for (const ArrangerClip& a : t.arrangement)
        add(a.clip);
    return names;
}

/// Writes `text` from `x`, `y` in lines no wider than `width`, at most `lines` of them (the last cut short).
void wrapText(NVGcontext* vg, const draw::TextStyle& style, float x, float y, float width, float lineHeight,
              const std::string& text, int lines) {
    std::string rest = text;
    for (int line = 0; line < lines && !rest.empty(); line++) {
        size_t take = rest.size();
        if (line + 1 < lines)
            while (take > 0 && draw::textWidth(vg, style, rest.substr(0, take)) > width) {
                size_t space = rest.rfind(' ', take - 1);
                take = space == std::string::npos ? 0 : space;
            }
        if (take == 0)
            take = rest.size();
        std::string part = rest.substr(0, take);
        draw::text(vg, style, x, y + float(line) * lineHeight,
                   line + 1 < lines ? part : draw::ellipsize(vg, style, part, width));
        rest = take < rest.size() ? rest.substr(take + 1) : "";
    }
}

} // namespace

void DeviceStrip::drawStub(NVGcontext* vg, const Part& part, bool hot) {
    const theme::Palette& c = theme::colors();
    const Song& song = ctx.module()->song();
    const Track* t = track();
    const Clip* clip = song.findClip(ClipId(part.id));
    if (!t || !clip)
        return;
    // It shows the track's chain while the clip's own is shown, and the clip's otherwise.
    bool showsTrack = clip->usesOwnChain() && !ctx.trackChainOpened;
    NVGcolor color = showsTrack ? theme::track(t->color) : clipTint();
    const std::vector<Device>& devices = showsTrack ? t->devices : clip->devices;
    Rect r = part.rect;
    if (hot) {
        draw::roundedRect(vg, r, mx::kDeviceCardRadius, nvgTransRGBAf(color, 0.08f));
        draw::roundedRectStroke(vg, r, mx::kDeviceCardRadius, nvgTransRGBAf(color, 0.7f), 1);
    } else {
        dashedOutline(vg, r, nvgTransRGBAf(color, 0.5f));
    }
    float x = r.pos.x + 9, w = r.size.x - 18;
    draw::roundedRect(vg, Rect(x, r.pos.y + 8, 7, 7), 1.5f, color);
    draw::TextStyle head{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::string title = showsTrack ? "The track's devices" : clipName(*clip) + "'s own";
    draw::text(vg, head, x + 12, r.pos.y + 12, draw::ellipsize(vg, head, title, w - 12));
    std::string list;
    for (const Device& d : devices)
        list += (list.empty() ? "" : " · ") + nameOf(d);
    if (list.empty())
        list = showsTrack ? "None" : "None: plays dry";
    draw::TextStyle body{theme::fonts::ui(), mx::kDeviceCaptionText, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    bool roomy = r.size.y >= 80;
    wrapText(vg, body, x, r.pos.y + 29, w, 13, list, roomy ? 2 : 1);
    std::string state = showsTrack             ? "Skipped for " + clipName(*clip)
                        : clip->usesOwnChain() ? "What " + clipName(*clip) + " plays through"
                                               : "Kept, off for now";
    std::string action = showsTrack ? "Edit them" : clip->usesOwnChain() ? "Back to them" : "Play through them";
    draw::TextStyle dim{theme::fonts::ui(), mx::kDeviceCaptionText, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    if (roomy)
        draw::text(vg, dim, x, r.getBottom() - 27, draw::ellipsize(vg, dim, state, w));
    draw::TextStyle link{theme::fonts::ui(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, link, x, r.getBottom() - 12, action);
    nvgBeginPath(vg);
    nvgRect(vg, x, r.getBottom() - 6, draw::textWidth(vg, link, action), 1);
    nvgFillColor(vg, c.text2);
    nvgFill(vg);
}

void DeviceStrip::drawClosed(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    const Track* t = track();
    bool hot = hovered >= 0;
    if (hot) {
        nvgBeginPath(vg);
        nvgRect(vg, 0, 0, box.size.x, box.size.y - 1);
        nvgFillColor(vg, c.bg2);
        nvgFill(vg);
    }
    float mid = box.size.y / 2;
    nvgBeginPath(vg);
    nvgMoveTo(vg, 11, mid - 3.5f);
    nvgLineTo(vg, 14.5f, mid);
    nvgLineTo(vg, 11, mid + 3.5f);
    nvgStrokeColor(vg, c.text1);
    nvgStrokeWidth(vg, 1.3f);
    nvgStroke(vg);
    draw::TextStyle dim{theme::fonts::ui(), theme::metrics::kTextUi, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle name{theme::fonts::ui(), theme::metrics::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float x = 22;
    draw::text(vg, dim, x, mid, "Devices");
    x += draw::textWidth(vg, dim, "Devices") + 10;
    const std::vector<Device>& devices = chain();
    if (deviceActions::shownChain(ctx).isClip()) {
        tiles::drawOwnMark(vg, x, mid, true);
        x += theme::metrics::kOwnMarkWidth + 8;
    }
    for (size_t i = 0; i < devices.size(); i++) {
        if (i > 0) {
            draw::text(vg, dim, x, mid, "→");
            x += draw::textWidth(vg, dim, "→") + 6;
        }
        name.color = devices[i].on ? c.text1 : c.text2;
        draw::text(vg, name, x, mid, nameOf(devices[i]));
        x += draw::textWidth(vg, name, nameOf(devices[i])) + 6;
    }
    size_t mods = modulatorRows(ctx.module()->song(), *t, deviceActions::shownChain(ctx)).size();
    if (mods > 0)
        draw::text(vg, dim, x + 4, mid, "· " + std::to_string(mods) + (mods == 1 ? " modulator" : " modulators"));
    if (squeezed()) {
        if (mods > 0)
            x += draw::textWidth(vg, dim, "· " + std::to_string(mods) + " modulators") + 14;
        draw::TextStyle hint{theme::fonts::ui(), theme::metrics::kTextUi, c.accent, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        draw::text(vg, hint, x, mid,
                   draw::ellipsize(vg, hint, "No room to show them here: drag the divider up, or open the full editor",
                                   box.size.x - x - 8));
    }
}

void DeviceStrip::drawSections(NVGcontext* vg, bool fixed) {
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    const Song& song = ctx.module()->song();
    float radius = mx::kDeviceCardRadius;
    draw::TextStyle head{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle name{theme::fonts::ui(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle value{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0,
                          NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    draw::TextStyle hint{theme::fonts::ui(), 10.5f, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_TOP};
    std::map<uint64_t, bool> sectionOpen;
    for (const Part& p : parts)
        if (p.kind == Kind::ModSection && p.fixed == fixed)
            sectionOpen[p.section] = p.rect.size.x > kRail + 1;
    for (size_t i = 0; i < parts.size(); i++) {
        const Part& p = parts[i];
        if (p.fixed != fixed || !p.section)
            continue;
        bool hot = int(i) == hovered;
        bool open = sectionOpen[p.section];
        switch (p.kind) {
        case Kind::ModSection: {
            bool picked = partSelected(p);
            const std::string& label =
                p.tag >= 0 && size_t(p.tag) < sectionLabels.size() ? sectionLabels[size_t(p.tag)] : std::string();
            if (fixed) {
                // One outline around the list and the settings open beside it.
                Rect whole = p.rect;
                for (const Part& q : parts)
                    if (q.kind == Kind::Settings && q.device < 0 && std::fabs(q.rect.pos.x - p.rect.getRight()) < 1)
                        whole.size.x += q.rect.size.x;
                draw::roundedRect(vg, whole.grow(picked ? Vec(1.5f, 1.5f) : Vec(1, 1)), radius + 1,
                                  picked ? c.select : dc.modsEdge);
                draw::roundedRect(vg, whole, radius, dc.mods);
            } else {
                // A device's: a darker part of its block, at its left end.
                nvgBeginPath(vg);
                nvgRoundedRectVarying(vg, p.rect.pos.x, p.rect.pos.y, p.rect.size.x, p.rect.size.y, radius, 0, 0,
                                      radius);
                nvgFillColor(vg, dc.mods);
                nvgFill(vg);
                if (picked)
                    draw::roundedRectStroke(vg, p.rect, radius, c.select, 1.5f);
            }
            if (!open) {
                if (!label.empty()) {
                    // Folded: its word up the rail.
                    draw::TextStyle up = railWord();
                    verticalText(vg, up, Vec(p.rect.getCenter().x, p.rect.pos.y + 2 + railWordRoom / 2), label);
                }
                break;
            }
            float left = p.rect.pos.x + (fixed ? 26 : 9);
            draw::text(vg, head, left, p.rect.pos.y + mx::kDeviceCardHeader / 2,
                       draw::ellipsize(vg, head, label, p.rect.getRight() - 26 - left));
            const ListShown& list = listsShown[p.section];
            if (list.all > list.seen) {
                // More rows than fit: a slim bar at the edge shows where in the list this is.
                float tall = list.seen * mx::kDeviceRow, each = (tall - 4) / list.all;
                draw::roundedRect(vg,
                                  Rect(p.rect.getRight() - 4,
                                       p.rect.pos.y + mx::kDeviceCardHeader + 2 + list.first * each, 2.5f,
                                       list.seen * each),
                                  1.2f, c.line2);
            }
            if (list.all < 1 && p.rect.size.y > 80)
                draw::textBox(vg, hint, p.rect.pos.x + 9, p.rect.pos.y + mx::kDeviceCardHeader + 4, p.rect.size.x - 16,
                              "LFOs, envelopes, ramps and Macros that turn settings for you.");
            break;
        }
        case Kind::ModFold:
            if (hot)
                draw::roundedRect(vg, p.rect, mx::kDeviceTagRadius, nvgTransRGBAf(c.text0, 0.12f));
            if (open)
                drawFoldArrow(vg, p.rect.getCenter(), true, hot ? c.text0 : c.text1);
            else if (!railWords)
                drawLevelIcon(vg, ModLevel(p.param), p.rect.getCenter(), kRailIcon, hot ? c.text0 : c.text1);
            break;
        case Kind::AddModulator:
            if (hot)
                draw::roundedRect(vg, p.rect, mx::kDeviceTagRadius, nvgTransRGBAf(c.text0, 0.12f));
            drawPlus(vg, p.rect.getCenter(), 4, hot ? c.text0 : c.text1);
            break;
        case Kind::ModCount: {
            // More than a rail shows one by one: how many.
            if (p.rect.size.y < 10)
                break;
            draw::roundedRect(vg, p.rect, mx::kDeviceTagRadius, hot ? dc.tagHover : dc.modsRow);
            draw::TextStyle count{theme::fonts::uiStrong(), theme::metrics::kTextUi, hot ? c.text0 : c.text1,
                                  NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
            draw::text(vg, count, p.rect.getCenter().x, p.rect.getCenter().y, std::to_string(p.id));
            break;
        }
        case Kind::ModulatorRow: {
            const Modulator* mod = findModulator(song, ModulatorId(p.id));
            if (!mod)
                break;
            NVGcolor color = deviceActions::colorOf(mod->id);
            bool isOpen = ctx.state().openModulator == p.id || deviceActions::curveShown(ctx, mod->id);
            bool mapping = ctx.mappingModulator == p.id, macro = isMacro(*mod);
            float level = macro ? shownValue(macroRef(*mod)) : 0, mid = p.rect.getCenter().y;
            constexpr float icon = mx::kDeviceCellIcon;
            // On a rail its icon alone in a small cell; in a list a band across, with its name.
            bool rail = p.param != 0;
            float round = rail ? mx::kDeviceTagRadius : 0;
            if (isOpen || hot)
                draw::roundedRect(vg, p.rect, round, isOpen ? dc.modsRow : nvgTransRGBAf(c.text0, 0.06f));
            if (mapping)
                draw::roundedRect(vg, p.rect, round, nvgTransRGBAf(color, 0.22f));
            if (macro) {
                // A Macro is a fader: filled to its value, along its row or up its cell.
                Rect fill = p.rect;
                if (rail) {
                    fill.size.y *= level;
                    fill.pos.y = p.rect.getBottom() - fill.size.y;
                } else {
                    fill.size.x *= level;
                }
                draw::roundedRect(vg, p.rect, round, nvgTransRGBAf(color, 0.08f));
                draw::roundedRect(vg, fill, round, nvgTransRGBAf(color, 0.3f));
            }
            if (partSelected(p)) {
                draw::roundedRect(vg, p.rect, round, nvgTransRGBAf(c.select, 0.14f));
                draw::roundedRect(vg, Rect(p.rect.pos.x, p.rect.pos.y, 2, p.rect.size.y), 0, c.select);
            }
            float ix = rail ? p.rect.getCenter().x - icon / 2 : p.rect.pos.x + 9;
            draw::linePaths(vg, tags::iconOf(mod->type), Rect(ix, mid - icon / 2, icon, icon), color);
            if (rail)
                break;
            float x = ix + icon + 6, right = p.rect.getRight() - 8;
            if (macro) {
                std::string v = std::to_string(int(std::lround(level * 100))) + "%";
                draw::text(vg, value, right, mid, v);
                right -= draw::textWidth(vg, value, v) + 6;
            } else if (auto it = scopes.find(mod->id.value); it != scopes.end()) {
                // What it puts out now, live.
                Rect g(right - 24, mid - 5.5f, 24, 11);
                nvgBeginPath(vg);
                for (int k = 0; k < 40; k++) {
                    float v = it->second[size_t((scopeHead + 1 + k) % 40)];
                    float px = g.pos.x + g.size.x * float(k) / 39.f, py = g.getBottom() - v * g.size.y;
                    k == 0 ? nvgMoveTo(vg, px, py) : nvgLineTo(vg, px, py);
                }
                nvgStrokeColor(vg, nvgTransRGBAf(color, 0.75f));
                nvgStrokeWidth(vg, 1.2f);
                nvgStroke(vg);
                right -= 30;
            }
            draw::text(vg, name, x, mid, draw::ellipsize(vg, name, mod->name, right - x));
            break;
        }
        default:
            break;
        }
    }
}

void DeviceStrip::drawSwitch(NVGcontext* vg) {
    const Part* trackHalf = nullptr;
    const Part* ownHalf = nullptr;
    for (const Part& p : parts) {
        if (p.kind == Kind::SourceTrack)
            trackHalf = &p;
        if (p.kind == Kind::SourceOwn)
            ownHalf = &p;
    }
    if (!trackHalf || !ownHalf)
        return;
    const theme::Palette& c = theme::colors();
    const Clip* clip = ctx.module()->song().findClip(ClipId(trackHalf->id));
    const Track* t = track();
    if (!clip || !t)
        return;
    bool own = clip->usesOwnChain();
    Rect pill(trackHalf->rect.pos.x, trackHalf->rect.pos.y, trackHalf->rect.size.x,
              ownHalf->rect.getBottom() - trackHalf->rect.pos.y);
    float radius = mx::kDeviceCardRadius;
    draw::roundedRect(vg, pill.grow(Vec(1, 1)), radius + 1, theme::deviceColors().modsEdge);
    draw::roundedRect(vg, pill, radius, theme::recessed(c, c.bg0, 0.7f));
    for (const Part* half : {trackHalf, ownHalf}) {
        bool on = (half == ownHalf) == own;
        bool hot = hovered >= 0 && &parts[size_t(hovered)] == half;
        Rect r = half->rect.shrink(Vec(1, 1));
        if (on || hot)
            draw::roundedRect(vg, r, radius - 1, !on ? c.bg2 : half == ownHalf ? clipTint() : theme::track(t->color));
        NVGcolor ink = on ? c.onTile : hot ? c.text0 : c.text1;
        if (railWords) {
            draw::TextStyle word = railWord();
            word.color = ink;
            verticalText(vg, word, r.getCenter(), half == ownHalf ? "CLIP" : "TRACK");
        } else if (float icon = std::min(kRailIcon, r.size.y - 4); icon >= 8) {
            drawLevelIcon(vg, half == ownHalf ? ModLevel::Clip : ModLevel::Track, r.getCenter(), icon, ink);
        }
    }
}

// ---- The Pattern grid ------------------------------------------------------------------------------------------

float DeviceStrip::patternValue(DeviceId device, int knob) {
    if (patternPreviewDevice == device.value) {
        auto it = stepPreview.find(knob);
        if (it != stepPreview.end())
            return it->second;
    }
    return devices::display(arpInfo(knob), shownValue({ParamRef::Kind::Device, device.value, uint16_t(knob)}));
}


void DeviceStrip::commitPattern(DeviceId device, const std::vector<std::pair<int, float>>& settings,
                                const std::string& name) {
    TesseraModule* m = ctx.module();
    const Device* d = m ? findDevice(m->song(), device) : nullptr;
    if (!d)
        return;
    // A first edit makes the line its own: the dice switch then reads Yours.
    int32_t variation = d->line.empty() ? variationNumber(d->variation) : d->variation;
    if (CommandPtr set = setArpPattern(m->song(), device, lineToEdit(*d), variation, settings, name))
        m->perform(std::move(set));
}

void DeviceStrip::setPatternLength(DeviceId device, int row, int length) {
    TesseraModule* m = ctx.module();
    const Device* d = m ? findDevice(m->song(), device) : nullptr;
    if (!d)
        return;
    length = std::clamp(length, 1, chain::kMaxLineSteps);
    std::string name = "Pattern length " + std::to_string(length);
    if (row >= 0) {
        commitPattern(device, {{chain::arpLaneSteps(chain::ArpLane(row)), float(length)}}, name);
        return;
    }
    std::vector<uint8_t> line = lineToEdit(*d);
    uint64_t seed = rack::random::u64();
    while (int(line.size()) < length)
        line.push_back(chain::generatedLineStep(seed, int(line.size())));
    line.resize(size_t(length));
    if (CommandPtr set = setArpPattern(m->song(), device, line, variationNumber(d->variation), {}, name))
        m->perform(std::move(set));
}

void DeviceStrip::resetPattern(DeviceId device) {
    TesseraModule* m = ctx.module();
    const Device* d = m ? findDevice(m->song(), device) : nullptr;
    if (!d)
        return;
    std::vector<uint8_t> line;
    for (int k = 0; k < chain::kMaxLineSteps; k++)
        line.push_back(chain::stepOf(k % 4 + 1));
    std::vector<std::pair<int, float>> settings;
    for (int k = chain::knob::kArpMoveUnit; k < chain::knob::kArpParamCount; k++)
        settings.push_back({k, arpInfo(k).def});
    if (CommandPtr set = setArpPattern(m->song(), device, line, variationNumber(d->variation), settings, "Reset Pattern"))
        m->perform(std::move(set));
}

void DeviceStrip::drawPatternGrid(NVGcontext* vg, const Part& grid) {
    const Device* d = cardDevice(grid.device);
    TesseraModule* m = ctx.module();
    if (!d || !m)
        return;
    const theme::Palette& c = theme::colors();
    const theme::DeviceColors& dc = theme::deviceColors();
    NVGcolor tint = tintOf(*d, grid.device);
    PatternGeometry g(grid.rect, grid.param);
    DeviceId id = d->id;
    nvgBeginPath(vg);
    nvgRoundedRectVarying(vg, grid.rect.pos.x, grid.rect.pos.y, grid.rect.size.x, grid.rect.size.y, 0,
                          mx::kDeviceCardRadius, mx::kDeviceCardRadius, 0);
    nvgFillColor(vg, dc.screen);
    nvgFill(vg);
    // The line as written, or as a note row being painted would leave it.
    const std::vector<uint8_t>& line = lineDraft && lineDraft->first == id.value ? lineDraft->second : d->line;
    bool own = !line.empty();
    bool fresh = d->variation < 0 && own;
    bool previewing = patternPreviewDevice == id.value;
    // Each row's length (row -1: the notes) and the step it plays now, from the step the engine played last.
    auto lengthOf = [&](int row) {
        if (previewing && lengthPreview && lengthPreview->first == row)
            return lengthPreview->second;
        if (row < 0)
            return own ? int(line.size()) : chain::kMaxLineSteps;
        return std::clamp(int(std::lround(patternValue(id, chain::arpLaneSteps(chain::ArpLane(row))))), 1,
                          chain::kMaxLineSteps);
    };
    int64_t played = m->arpStep(id);
    bool mapping = ctx.mappingModulator != 0;
    NVGcolor mappingColor = mapping ? deviceActions::colorOf(ModulatorId(ctx.mappingModulator)) : c.accent;
    auto playingAt = [&](int length) { return played >= 0 ? int(played % int64_t(length)) : -1; };
    NVGcolor cellFill = nvgTransRGBAf(c.text2, 0.13f), beatFill = nvgTransRGBAf(c.text2, 0.22f);
    NVGcolor playing = nvgTransRGBAf(c.text0, 0.85f);
    draw::TextStyle label{theme::fonts::ui(), 9.5f, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle number{theme::fonts::mono(), 9.5f, c.text2, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    auto outline = [&](Rect cell) { draw::roundedRectStroke(vg, cell.grow(Vec(0.5f, 0.5f)), 2.5f, playing, 1.3f); };
    // A row shorter than 16 steps ends in a line across the gap after its last step: drag it to change the length.
    auto endLine = [&](float top, float bottom, int length) {
        if (length >= chain::kMaxLineSteps)
            return;
        nvgBeginPath(vg);
        nvgRoundedRect(vg, g.endX(length) - 1, top - 1, 2, bottom - top + 2, 1);
        nvgFillColor(vg, nvgTransRGBAf(c.text0, 0.8f));
        nvgFill(vg);
    };

    int notes = lengthOf(-1), notesAt = playingAt(notes);
    // What a value step plays now: its own setting plus its row's setting for every step, within the step's range.
    auto liveStep = [&](chain::ArpLane lane, int col) {
        int k = chain::arpLaneFirst(lane) + col;
        const devices::ParamInfo& info = arpInfo(k);
        return std::clamp(patternValue(id, k) + patternValue(id, chain::arpLaneShift(lane)), info.min, info.max);
    };
    auto unit = chain::ArpMove(std::clamp(int(std::lround(patternValue(id, chain::knob::kArpMoveUnit))), 0, 2));
    // How many notes chord moves wrap around: what it holds while playing, else the most its clips send it.
    int held = m->arpHeld(id);
    if (held <= 0) {
        auto counted = arpNotesCounted.find(id.value);
        held = counted != arpNotesCounted.end() && counted->second.second > 0 ? counted->second.second : g.notes;
    }
    // The grid shows what each step plays in this pass of the notes row: the value rows have their own lengths, so
    // step `col` reads each row at its own place, with the modulators as they are now.
    int64_t passStart = played >= 0 ? played - played % int64_t(notes) : 0;
    auto liveAt = [&](chain::ArpLane lane, int col) {
        return liveStep(lane, int((passStart + col) % int64_t(lengthOf(int(lane)))));
    };
    draw::TextStyle noteLabel = label;
    noteLabel.size = std::min(label.size, g.noteRow + 1.5f);
    noteLabel.align = NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE;
    for (int r = 0; r < g.noteRows(); r++)
        draw::text(vg, noteLabel, g.area.pos.x + (PatternGeometry::kLabel - 4) / 2, g.rowMid(r),
                   std::to_string(g.rowValue(r)));
    for (int col = 0; col < chain::kMaxLineSteps; col++) {
        bool in = col < notes;
        uint8_t step = own && in && col < int(line.size()) ? line[size_t(col)] : 0;
        // A step at 0% velocity is a rest: its notes stay written but nothing plays.
        bool silent = step != 0 && liveAt(chain::ArpLane::Velocity, col) <= 0;
        int move = unit == chain::ArpMove::Chord && step != 0 ? int(std::lround(liveAt(chain::ArpLane::Move, col))) : 0;
        // The rows the step plays now: as written, or moved by chord notes, wrapping around the notes held.
        uint8_t plays = 0;
        for (int q = 1; q <= chain::kMaxLineNotes && !silent; q++)
            if (chain::stepHas(step, q))
                plays |= chain::stepOf(move == 0 ? q : (((q - 1 + move) % held) + held) % held + 1);
        for (int r = 0; r < g.noteRows(); r++) {
            int note = g.rowValue(r);
            Rect cell = g.noteCell(r, col);
            bool written = chain::stepHas(step, note), now = chain::stepHas(plays, note);
            NVGcolor base = col % 4 == 0 ? beatFill : cellFill;
            NVGcolor fill = now ? nvgTransRGBAf(tint, fresh ? 0.45f : 1.f) : base;
            if (!in)
                fill.a *= 0.35f; // past the row's end: fainter than the steps that play
            if (mapping)
                fill.a *= 0.3f; // a modulator can't light a note cell
            draw::roundedRect(vg, cell, 2, fill);
            // Written here but not playing here now (moved away, or a rest): an outline.
            if (written && !now)
                draw::roundedRectStroke(vg, cell.shrink(Vec(0.75f, 0.75f)), 2, nvgTransRGBAf(tint, 0.75f), 1.2f);
            if (col == notesAt && own)
                outline(cell);
        }
    }
    endLine(g.noteY(0), g.noteY(g.notes - 1) + g.noteRow, notes);
    draw::text(vg, number, g.area.getRight(), g.rowMid(g.notes - 1), std::to_string(notes));

    for (int l = 0; l < chain::kArpLaneCount; l++) {
        auto lane = chain::ArpLane(l);
        int first = chain::arpLaneFirst(lane);
        int length = lengthOf(l), at = playingAt(length);
        float mid = g.rowMid(PatternGeometry::kFirstLane + l);
        // The row's name stands for its setting for every step: lit while mapping, outlined when something moves it.
        ParamRef rowRef{ParamRef::Kind::Device, id.value, uint16_t(chain::arpLaneShift(lane))};
        Rect name(g.area.pos.x, g.laneY(l) - 0.5f, PatternGeometry::kLabel - 4, g.laneRow + 1);
        if (mapping && reachableNow(rowRef))
            draw::roundedRectStroke(vg, name, 2.5f, mappingColor, 1.5f);
        else if (std::optional<NVGcolor> moved = modulatorColorOn(rowRef))
            draw::roundedRectStroke(vg, name, 2.5f, *moved, 1.2f);
        else if (m->automated(rowRef))
            draw::roundedRectStroke(vg, name, 2.5f, c.accent, 1.2f);
        // Its icon, in the device's colour while the row's setting for every step is set.
        float shift = patternValue(id, chain::arpLaneShift(lane));
        bool named = hovered >= 0 && size_t(hovered) < parts.size() && &parts[size_t(hovered)] == &grid &&
                     localMouse().x < g.cellsX() && g.rowAt(localMouse().y) == PatternGeometry::kFirstLane + l;
        float size = std::min(12.f, g.laneRow + 2);
        draw::linePaths(vg, tags::settingIcon(DeviceType::Arpeggiator, chain::arpLaneShift(lane)),
                        Rect(name.getCenter().x - size / 2, mid - size / 2, size, size),
                        std::fabs(shift) > 1e-3f ? tint
                        : named                  ? c.text0
                                                 : c.text1);
        for (int col = 0; col < chain::kMaxLineSteps; col++) {
            Rect cell = g.laneCell(l, col);
            bool in = col < length;
            ParamRef ref{ParamRef::Kind::Device, id.value, uint16_t(first + col)};
            // While mapping, the steps the modulator can reach are lit in its colour and the rest fade.
            bool lit = mapping && reachableNow(ref);
            nvgSave(vg);
            nvgGlobalAlpha(vg, (in ? 1.f : 0.35f) * (mapping && !lit ? 0.3f : 1.f));
            draw::roundedRect(vg, cell, 3, col % 4 == 0 ? beatFill : cellFill);
            float v = patternValue(id, first + col);
            NVGcolor bar = nvgTransRGBAf(tint, col == at ? 0.95f : 0.6f);
            switch (lane) {
            case chain::ArpLane::Velocity: {
                float h = cell.size.y * std::clamp(v / 100, 0.f, 1.f);
                draw::roundedRect(vg, Rect(cell.pos.x, cell.getBottom() - h, cell.size.x, h), 2, bar);
                if (v <= 0) {
                    // 0% plays nothing: the step is a rest.
                    draw::TextStyle rest{theme::fonts::ui(), std::min(8.f, g.laneRow), c.text2,
                                         NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
                    draw::text(vg, rest, cell.getCenter().x, cell.getCenter().y, "rest");
                }
                break;
            }
            case chain::ArpLane::Gate: {
                float w = cell.size.x * std::clamp(v / 100, 0.f, 1.f);
                draw::roundedRect(vg, Rect(cell.pos.x, cell.pos.y, w, cell.size.y), 2, bar);
                if (v > 100) {
                    // Longer than its step: it runs into the next one.
                    draw::TextStyle on{theme::fonts::uiStrong(), 9, c.text0, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
                    draw::text(vg, on, cell.getRight() - 3, cell.getCenter().y, "\xE2\x86\x92");
                }
                break;
            }
            case chain::ArpLane::Octave:
            case chain::ArpLane::Move:
            default: {
                int n = int(std::lround(v));
                if (n != 0) {
                    NVGcolor way = n > 0 ? dc.stepUp : dc.stepDown;
                    draw::roundedRect(vg, cell, 3, nvgTransRGBAf(way, 0.16f));
                    draw::TextStyle text{theme::fonts::mono(), std::min(9.5f, g.laneRow + 1), way,
                                         NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
                    bool barBelow = modulationsOn(m->song(), {ParamRef::Kind::Device, id.value, uint16_t(first + col)}) > 0 ||
                                    m->automated({ParamRef::Kind::Device, id.value, uint16_t(first + col)});
                    draw::text(vg, text, cell.getCenter().x, cell.getCenter().y + (barBelow ? -1.5f : 0.5f),
                               stepText(lane, v));
                }
                break;
            }
            }
            if (std::fabs(shift) > 1e-3f && in) {
                // With the row's setting for every step: what this step plays now, a line on Vel and Gate, a small
                // number on Oct and Move.
                float live = liveStep(lane, col);
                NVGcolor mark = nvgTransRGBAf(c.text0, 0.9f);
                if (lane == chain::ArpLane::Velocity) {
                    float y = cell.getBottom() - cell.size.y * std::clamp(live / 100, 0.f, 1.f);
                    draw::roundedRect(vg, Rect(cell.pos.x + 2, y - 0.75f, cell.size.x - 4, 1.5f), 0.75f, mark);
                } else if (lane == chain::ArpLane::Gate) {
                    float x = cell.pos.x + cell.size.x * std::clamp(live / 100, 0.f, 1.f);
                    draw::roundedRect(vg, Rect(x - 0.75f, cell.pos.y + 2, 1.5f, cell.size.y - 4), 0.75f, mark);
                } else {
                    draw::TextStyle small{theme::fonts::mono(), 7, mark, NVG_ALIGN_RIGHT | NVG_ALIGN_TOP};
                    draw::text(vg, small, cell.getRight() - 1, cell.pos.y, stepText(lane, live));
                }
            }
            // A step a modulator moves is outlined in its colour, like a tag, and like a tag it has a depth bar:
            // along its bottom, how far each modulator and lane moves it across its range, and a dot where it is now.
            if (std::optional<NVGcolor> moved = modulatorColorOn(ref))
                draw::roundedRectStroke(vg, cell.shrink(Vec(0.5f, 0.5f)), 3, *moved, 1.2f);
            std::vector<Span> spans = spansOn(ref);
            if (!spans.empty()) {
                Rect bar(cell.pos.x + 2, cell.getBottom() - 2.5f, cell.size.x - 4, 2);
                draw::roundedRect(vg, bar, 1, nvgTransRGBAf(dc.tagEdge, 0.8f));
                for (const Span& span : spans) {
                    float a = bar.pos.x + span.from * bar.size.x, b = bar.pos.x + span.to * bar.size.x;
                    draw::roundedRect(vg, Rect(a, bar.pos.y, std::max(3.f, b - a), bar.size.y), 1.5f, span.color);
                }
                float live = std::clamp(devices::normalize(arpInfo(first + col), v), 0.f, 1.f);
                nvgBeginPath(vg);
                nvgCircle(vg, bar.pos.x + live * bar.size.x, bar.getCenter().y, 1.8f);
                nvgFillColor(vg, c.text0);
                nvgFill(vg);
                nvgStrokeColor(vg, dc.screen);
                nvgStrokeWidth(vg, 1);
                nvgStroke(vg);
            }
            if (lit)
                draw::roundedRectStroke(vg, cell.shrink(Vec(0.5f, 0.5f)), 3, mappingColor, 1.5f);
            if (m->automated(ref)) {
                draw::roundedRect(vg, Rect(cell.pos.x, cell.pos.y, 8, 8), 2, c.accent);
                draw::TextStyle a{theme::fonts::uiStrong(), 7, c.onTile, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
                draw::text(vg, a, cell.pos.x + 4, cell.pos.y + 4.5f, "A");
            }
            nvgRestore(vg);
            if (col == at && own)
                outline(cell);
        }
        endLine(g.laneY(l), g.laneY(l) + g.laneRow, length);
        draw::text(vg, number, g.area.getRight(), mid, std::to_string(length));
    }
    if (!own) {
        draw::TextStyle hint{theme::fonts::ui(), 10, c.text1, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        Vec at(g.cellsX() + (g.cellsRight() - g.cellsX()) / 2, g.rowMid(g.noteRows() / 2));
        std::string text = "Made from the held notes \xC2\xB7 click a step to write your own";
        float w = draw::textWidth(vg, hint, text) + 14;
        draw::roundedRect(vg, Rect(at.x - w / 2, at.y - 9, w, 18), 4, nvgTransRGBAf(dc.screen, 0.92f));
        draw::text(vg, hint, at.x, at.y, text);
    }
}

void DeviceStrip::commitLine(DeviceId device, const std::vector<uint8_t>& line, const std::string& name) {
    TesseraModule* m = ctx.module();
    const Device* d = m ? findDevice(m->song(), device) : nullptr;
    if (!d)
        return;
    if (CommandPtr set = setArpPattern(m->song(), device, line, variationNumber(d->variation), {}, name))
        m->perform(std::move(set));
}

// ---- Selecting, copying and pasting ---------------------------------------------------------------------------

void DeviceStrip::selectInStrip(Part::Kind kind, uint64_t id, uint64_t section, Modifiers mods) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    const Song& song = m->song();
    EditorState& st = ctx.state();
    auto isSongMod = [&](uint64_t modId) {
        ModulatorPlace place;
        return findModulator(song, ModulatorId(modId), &place) && place.level == ModLevel::Song;
    };
    bool songItem = kind == Kind::ModSection ? section == kSongSection : kind == Kind::ModulatorRow && isSongMod(id);
    bool hadSong = std::count(st.stripSections.begin(), st.stripSections.end(), kSongSection) > 0 ||
                   std::any_of(st.stripModulators.begin(), st.stripModulators.end(), isSongMod);
    bool hadOther =
        !st.stripDevices.empty() ||
        std::any_of(st.stripModulators.begin(), st.stripModulators.end(), [&](uint64_t x) { return !isSongMod(x); }) ||
        std::any_of(st.stripSections.begin(), st.stripSections.end(), [](uint64_t x) { return x != kSongSection; });
    auto clear = [&] {
        st.stripDevices.clear();
        st.stripModulators.clear();
        st.stripSections.clear();
    };
    std::vector<uint64_t>& list = kind == Kind::Card           ? st.stripDevices
                                  : kind == Kind::ModulatorRow ? st.stripModulators
                                                               : st.stripSections;
    uint64_t key = kind == Kind::ModSection ? section : id;
    if (!mods.ctrl && !mods.shift) {
        clear();
        list.push_back(key);
    } else {
        if ((songItem && hadOther) || (!songItem && hadSong))
            clear();
        // Shift: the run from the last one picked, in the order they show (cards in the chain, rows in a section).
        std::vector<uint64_t> order;
        for (const Part& p : parts)
            if ((kind == Kind::Card && p.kind == Kind::Card) ||
                (kind == Kind::ModulatorRow && p.kind == Kind::ModulatorRow && p.section == section))
                order.push_back(p.id);
        auto last = list.empty() ? order.end() : std::find(order.begin(), order.end(), list.back());
        auto here = std::find(order.begin(), order.end(), key);
        if (mods.shift && last != order.end() && here != order.end()) {
            auto [a, b] = std::minmax(last, here);
            for (auto it = a; it <= b; ++it)
                if (std::find(list.begin(), list.end(), *it) == list.end())
                    list.push_back(*it);
        } else if (auto at = std::find(list.begin(), list.end(), key); at != list.end()) {
            list.erase(at);
        } else {
            list.push_back(key);
        }
    }
    // A whole section holds its rows: picking it drops its rows; picking a row in it leaves the section.
    if (kind == Kind::ModSection)
        for (const Part& p : parts)
            if (p.kind == Kind::ModulatorRow && p.section == section)
                st.stripModulators.erase(std::remove(st.stripModulators.begin(), st.stripModulators.end(), p.id),
                                         st.stripModulators.end());
    if (kind == Kind::ModulatorRow)
        st.stripSections.erase(std::remove(st.stripSections.begin(), st.stripSections.end(), section),
                               st.stripSections.end());
    st.selectedDevice = st.stripDevices.empty() ? 0 : st.stripDevices.back();
}

bool DeviceStrip::partSelected(const Part& p) const {
    const EditorState& st = ctx.state();
    auto has = [](const std::vector<uint64_t>& v, uint64_t x) { return std::find(v.begin(), v.end(), x) != v.end(); };
    if (p.kind == Kind::Card)
        return has(st.stripDevices, p.id);
    if (p.kind == Kind::ModulatorRow)
        return has(st.stripModulators, p.id);
    if (p.kind == Kind::ModSection)
        return has(st.stripSections, p.section);
    return false;
}

DeviceStrip::Copied DeviceStrip::gatherSelection() {
    Copied out;
    TesseraModule* m = ctx.module();
    if (!m)
        return out;
    const Song& song = m->song();
    const EditorState& st = ctx.state();
    std::vector<std::string> names;
    for (uint64_t id : st.stripDevices)
        if (const Device* d = findDevice(song, DeviceId(id))) {
            out.devices.push_back(*d);
            names.push_back(nameOf(*d));
        }
    auto selectedDevice = [&](DeviceId id) {
        return std::find(st.stripDevices.begin(), st.stripDevices.end(), id.value) != st.stripDevices.end();
    };
    for (uint64_t id : st.stripModulators) {
        ModulatorPlace place;
        const Modulator* mod = findModulator(song, ModulatorId(id), &place);
        if (!mod || (place.level == ModLevel::Device && selectedDevice(place.device)))
            continue; // a card's own modulators travel with it
        (place.level == ModLevel::Song ? out.songModulators : out.modulators).push_back(*mod);
        names.push_back(mod->name);
    }
    for (uint64_t key : st.stripSections) {
        const Part* section = nullptr;
        for (const Part& p : parts)
            if (p.kind == Kind::ModSection && p.section == key)
                section = &p;
        if (!section)
            continue;
        ModLevel level = ModLevel(section->param);
        std::vector<const Modulator*> mods;
        std::string what;
        if (level == ModLevel::Song) {
            for (const Modulator& x : song.modulators)
                out.songModulators.push_back(x);
            names.push_back("the song's " + std::to_string(song.modulators.size()) + " modulators");
            continue;
        }
        if (level == ModLevel::Device) {
            const Device* d = findDevice(song, DeviceId(section->id));
            if (!d || selectedDevice(d->id))
                continue;
            for (const Modulator& x : d->modulators)
                out.modulators.push_back(x);
            names.push_back(nameOf(*d) + "'s " + std::to_string(d->modulators.size()) + " modulators");
            continue;
        }
        const std::vector<Modulator>& shown = deviceActions::shownModulators(ctx);
        for (const Modulator& x : shown)
            out.modulators.push_back(x);
        names.push_back(std::string(level == ModLevel::Clip ? "the clip's " : "the track's ") +
                        std::to_string(shown.size()) + " modulators");
    }
    for (size_t i = 0; i < names.size(); i++)
        out.label += (i ? " + " : "") + names[i];
    return out;
}

void DeviceStrip::copySelection(bool quiet) {
    Copied items = gatherSelection();
    if (items.empty())
        return;
    StripClipboard& cb = stripClipboard();
    cb.devices = items.devices;
    cb.modulators = items.modulators;
    cb.songModulators = items.songModulators;
    cb.label = items.label;
    if (!quiet)
        ctx.toast("Copied " + items.label);
}

void DeviceStrip::duplicateSelection() {
    Copied items = gatherSelection();
    TesseraModule* m = ctx.module();
    if (!m || items.empty())
        return;
    // One device: right after itself, so one in a playhead's own chain stays there.
    if (items.devices.size() == 1 && items.modulators.empty() && items.songModulators.empty()) {
        if (CommandPtr copy = duplicateDevice(m->song(), items.devices.front().id, m->ids())) {
            m->perform(std::move(copy));
            ctx.toast("Duplicated " + items.label);
        } else {
            ctx.toast("The chain is full");
        }
        return;
    }
    pasteItems(items, pasteIndexAfter(-1), "Duplicated");
}

void DeviceStrip::moveCard(DeviceId id, int way) {
    TesseraModule* m = ctx.module();
    const std::vector<Device>& devices = chain();
    for (size_t i = 0; m && i < devices.size(); i++)
        if (devices[i].id == id) {
            // `to` counts places in the chain as it is, so one to the right is past the next device.
            int to = way < 0 ? int(i) - 1 : int(i) + 2;
            if (to >= 0 && to <= int(devices.size()))
                deviceActions::performChainEdit(ctx, moveDevice(m->song(), id, deviceActions::shownChain(ctx), to));
            return;
        }
}

void DeviceStrip::toggleDeviceMods(DeviceId id) {
    EditorState& st = ctx.state();
    bool open = deviceModsShown(id);
    st.foldedDevices.erase(id.value);
    st.deviceModsOpen[id.value] = !open;
    ModulatorPlace place;
    if (open && st.openModulator && ctx.module() &&
        findModulator(ctx.module()->song(), ModulatorId(st.openModulator), &place) && place.level == ModLevel::Device &&
        place.device == id)
        st.openModulator = 0;
}

void DeviceStrip::openCardMenu(const Part& card) {
    DeviceId id(card.id);
    Part probe{Kind::Card, Rect(), -1, -1, id.value};
    // On something not selected it selects it alone first, so the menu acts on what it names.
    if (!partSelected(probe))
        selectInStrip(Kind::Card, id.value, 0, Modifiers());
    std::weak_ptr<DeviceStrip*> weak = self;
    int pasteIndex = pasteIndexAfter(card.device);
    std::optional<ModulatorPlace> into = pasteTarget(&card);
    bool folded = cardFolded(id), inBranch = card.device >= kBranchBase;
    int last = int(chain().size()) - 1, index = card.device;
    deviceActions::openDeviceMenu(
        ctx, id,
        [weak, id, folded](rack::ui::Menu* menu) {
            menu->addChild(menus::item(folded ? icons::kOpen : icons::kInto, folded ? "Unfold" : "Fold",
                                       "Double-click title", [weak, id] {
                                           if (auto s = weak.lock())
                                               (*s)->toggleCardFold(id);
                                       }));
        },
        [weak, id, pasteIndex, into, inBranch, last, index](rack::ui::Menu* menu) {
            auto s = weak.lock();
            if (!s)
                return;
            (*s)->appendEditItems(menu, pasteIndex, false, into);
            menu->addChild(menus::item(icons::kDuplicate, "Duplicate", shortcutLabel(Action::Duplicate), [weak] {
                if (auto st = weak.lock())
                    (*st)->duplicateSelection();
            }));
            if (!inBranch) {
                menu->addChild(menus::separator());
                for (int way : {-1, 1})
                    menu->addChild(menus::item(
                        way < 0 ? icons::kLeft : icons::kRight, way < 0 ? "Move left" : "Move right", "",
                        [weak, id, way] {
                            if (auto st = weak.lock())
                                (*st)->moveCard(id, way);
                        },
                        way < 0 ? index <= 0 : index >= last));
            }
            menu->addChild(menus::separator());
            menu->addChild(menus::item(icons::kDelete, "Delete", shortcutLabel(Action::Delete), [weak] {
                if (auto st = weak.lock())
                    (*st)->deleteSelection();
            }));
        });
}

void DeviceStrip::cutSelection() {
    copySelection(true);
    deleteSelection("Cut");
}

void DeviceStrip::selectAllInStrip() {
    EditorState& st = ctx.state();
    st.stripDevices.clear();
    st.stripModulators.clear();
    st.stripSections.clear();
    for (const Device& d : chain())
        st.stripDevices.push_back(d.id.value);
}

void DeviceStrip::pasteItems(const Copied& items, int index, const char* verb, std::optional<ModulatorPlace> into) {
    TesseraModule* m = ctx.module();
    if (!m || items.empty())
        return;
    int dropped = 0;
    CommandPtr command = pasteChainItems(m->song(), deviceActions::shownChain(ctx), index, items.devices,
                                         items.modulators, items.songModulators, m->ids(), &dropped, into);
    if (!command) {
        ctx.toast(into ? "Nothing to paste: " + placeName(*into) + " has no room for more modulators"
                       : "Nothing to paste here: the chain or its modulator sections are full");
        return;
    }
    m->perform(std::move(command));
    ctx.toast(std::string(verb) + " " + items.label + (into ? " into " + placeName(*into) : "") +
              (dropped > 0 ? " · " + std::to_string(dropped) + (dropped == 1 ? " move" : " moves") +
                                 " left behind: out of reach here"
                           : ""));
}

void DeviceStrip::drawModulatorDrag(NVGcontext* vg, const ModulatorDragShown& drag) {
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    const Modulator* mod = m ? findModulator(m->song(), ModulatorId(drag.id)) : nullptr;
    if (!mod)
        return;
    nvgSave(vg);
    nvgIntersectScissor(vg, 0, 0, box.size.x, box.size.y);
    // A move leaves a dashed outline where the row was; a copy leaves the original as it is.
    if (!drag.copy)
        for (const Part& p : parts)
            if (p.kind == Kind::ModulatorRow && p.id == drag.id) {
                nvgBeginPath(vg);
                nvgRect(vg, p.rect.pos.x, p.rect.pos.y, p.rect.size.x, p.rect.size.y);
                nvgFillColor(vg, nvgTransRGBAf(c.bg0, 0.6f));
                nvgFill(vg);
                draw::roundedRectStroke(vg, p.rect, 3, c.line2, 1);
            }
    // The section under the pointer: lit where it can take it, amber where moves would go, faint when full.
    bool warn = drag.landing.lost > 0;
    const Part* target = nullptr;
    for (const Part& p : parts)
        if (drag.section && ((p.kind == Kind::ModSection && p.section == drag.section) ||
                             (!target && p.kind == Kind::Card && deviceSection(DeviceId(p.id)) == drag.section)))
            target = &p;
    if (target) {
        NVGcolor edge = !drag.landing.room ? c.line2 : warn ? c.queue : c.accent;
        draw::roundedRect(vg, target->rect, mx::kDeviceCardRadius, nvgTransRGBAf(edge, 0.10f));
        draw::roundedRectStroke(vg, target->rect, mx::kDeviceCardRadius, edge, 1.5f);
    }
    // The row under the pointer, with a green "+ Copy" while Ctrl copies it.
    draw::TextStyle name{theme::fonts::uiStrong(), 12, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle badge{theme::fonts::uiStrong(), 10, c.ink, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    float textW = draw::textWidth(vg, name, mod->name);
    float badgeW = drag.copy ? draw::textWidth(vg, badge, "+ Copy") + 12 : 0;
    Rect ghost(drag.pos.x + 10, drag.pos.y - 11, 22 + textW + (badgeW > 0 ? badgeW + 6 : 0) + 8, 22);
    ghost.pos.x = std::min(ghost.pos.x, box.size.x - ghost.size.x - 2);
    ghost.pos.y = std::clamp(ghost.pos.y, 2.f, box.size.y - ghost.size.y - 2);
    draw::roundedRect(vg, ghost, 5, c.bg2);
    draw::roundedRectStroke(vg, ghost, 5, drag.copy ? c.play : c.accent, 1);
    draw::linePaths(vg, tags::iconOf(mod->type), Rect(ghost.pos.x + 5, ghost.getCenter().y - 6.5f, 13, 13),
                    deviceActions::colorOf(mod->id));
    draw::text(vg, name, ghost.pos.x + 20, ghost.getCenter().y, mod->name);
    if (badgeW > 0) {
        Rect b(ghost.pos.x + 20 + textW + 6, ghost.getCenter().y - 7, badgeW, 14);
        draw::roundedRect(vg, b, 7, c.play);
        draw::text(vg, badge, b.getCenter().x, b.getCenter().y, "+ Copy");
    }
    nvgRestore(vg);
}

uint64_t DeviceStrip::sectionUnder(Vec pos) const {
    for (const Part& p : parts)
        if (p.kind == Kind::ModSection && p.rect.contains(pos))
            return p.section;
    for (const Part& p : parts)
        if (p.kind == Kind::Card && p.rect.contains(pos))
            return deviceSection(DeviceId(p.id));
    return 0;
}

void DeviceStrip::dropModulator(const ModulatorDragShown& drag) {
    TesseraModule* m = ctx.module();
    auto place = sectionPlaces.find(drag.section);
    const Modulator* mod = m ? findModulator(m->song(), ModulatorId(drag.id)) : nullptr;
    if (!mod || place == sectionPlaces.end())
        return;
    if (!drag.landing.room) {
        ctx.toast(placeName(place->second) + " has no room for another modulator");
        return;
    }
    if (drag.copy) {
        Copied items;
        items.modulators = {*mod};
        items.label = mod->name;
        pasteItems(items, -1, "Copied", place->second);
        return;
    }
    if (drag.landing.same)
        return;
    int dropped = 0;
    std::string name = mod->name;
    if (CommandPtr move = moveModulator(m->song(), mod->id, place->second, &dropped)) {
        deviceActions::performChainEdit(ctx, std::move(move), "Move " + name);
        ctx.toast("Moved " + name + " to " + placeName(place->second) +
                  (dropped > 0 ? " · " + std::to_string(dropped) + (dropped == 1 ? " move" : " moves") +
                                     " out of reach removed (Ctrl+Z brings them back)"
                               : ""));
    }
}

void DeviceStrip::deleteSelection(const char* verb) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    Copied items = gatherSelection();
    auto all = std::make_unique<CompoundCommand>(std::string(std::strcmp(verb, "Cut") == 0 ? "Cut " : "Delete ") +
                                                 items.label);
    Song work = m->song();
    auto add = [&](CommandPtr c) {
        if (!c)
            return;
        c->apply(work);
        all->add(std::move(c));
    };
    for (const Device& d : items.devices)
        add(removeDevice(work, d.id));
    for (const std::vector<Modulator>* list : {&items.modulators, &items.songModulators})
        for (const Modulator& mod : *list)
            if (findModulator(work, mod.id))
                add(removeModulator(work, mod.id));
    if (all->empty())
        return;
    deviceActions::performChainEdit(ctx, std::move(all), std::string(verb) + " " + items.label, true);
    EditorState& st = ctx.state();
    st.stripDevices.clear();
    st.stripModulators.clear();
    st.stripSections.clear();
    st.selectedDevice = 0;
}

int DeviceStrip::pasteIndexAfter(int cardIndex) {
    if (cardIndex >= 0 && cardIndex < kBranchBase)
        return cardIndex + 1;
    int after = -1;
    const std::vector<Device>& devices = chain();
    for (size_t i = 0; i < devices.size(); i++)
        if (std::count(ctx.state().stripDevices.begin(), ctx.state().stripDevices.end(), devices[i].id.value))
            after = int(i) + 1;
    return after;
}

std::optional<ModulatorPlace> DeviceStrip::pasteTarget(const Part* clicked) {
    TesseraModule* m = ctx.module();
    const StripClipboard& cb = stripClipboard();
    if (!m || (cb.modulators.empty() && cb.songModulators.empty()))
        return std::nullopt;
    auto sectionAt = [&](uint64_t key) -> std::optional<ModulatorPlace> {
        auto it = sectionPlaces.find(key);
        return it != sectionPlaces.end() ? std::optional<ModulatorPlace>(it->second) : std::nullopt;
    };
    // Devices pasted after a card keep their modulators where they were, so moves between them hold.
    auto cardSection = [&](uint64_t device) -> std::optional<ModulatorPlace> {
        if (!cb.devices.empty())
            return std::nullopt;
        return ModulatorPlace{ModLevel::Device, TrackId(), DeviceId(device), ClipId()};
    };
    if (clicked) {
        switch (clicked->kind) {
        case Kind::ModSection:
        case Kind::ModFold:
        case Kind::ModCount:
        case Kind::ModulatorRow:
            return sectionAt(clicked->section);
        case Kind::Card:
        case Kind::CardHeader:
        case Kind::Power:
        case Kind::Modulators:
        case Kind::Menu:
        case Kind::Tile:
        case Kind::Chance:
        case Kind::PatternReset:
            return cardSection(clicked->id);
        default:
            return std::nullopt;
        }
    }
    const EditorState& st = ctx.state();
    if (!st.stripSections.empty())
        return sectionAt(st.stripSections.back());
    if (!st.stripModulators.empty()) {
        ModulatorPlace place;
        if (findModulator(m->song(), ModulatorId(st.stripModulators.back()), &place))
            return place;
    }
    if (!st.stripDevices.empty())
        return cardSection(st.stripDevices.back());
    return std::nullopt;
}

std::string DeviceStrip::placeName(const ModulatorPlace& place) {
    switch (place.level) {
    case ModLevel::Song:
        return "the song";
    case ModLevel::Track:
        return "the track";
    case ModLevel::Clip:
        return "the clip";
    case ModLevel::Device:
    default: {
        TesseraModule* m = ctx.module();
        const Device* d = m ? findDevice(m->song(), place.device) : nullptr;
        return d ? nameOf(*d) : "the device";
    }
    }
}

void DeviceStrip::appendEditItems(rack::ui::Menu* menu, int pasteIndex, bool full, std::optional<ModulatorPlace> into) {
    std::weak_ptr<DeviceStrip*> weak = self;
    Copied items = gatherSelection();
    if (!items.empty())
        menu->addChild(menus::item(icons::kCut, "Cut " + items.label, shortcutLabel(Action::Cut), [weak] {
            if (auto s = weak.lock())
                (*s)->cutSelection();
        }));
    if (!items.empty())
        menu->addChild(menus::item(icons::kCopy, "Copy " + items.label, shortcutLabel(Action::Copy), [weak] {
            if (auto s = weak.lock())
                (*s)->copySelection();
        }));
    const StripClipboard& cb = stripClipboard();
    if (!cb.label.empty())
        menu->addChild(menus::item(icons::kPaste, "Paste " + cb.label + (into ? " into " + placeName(*into) : ""),
                                   shortcutLabel(Action::Paste), [weak, pasteIndex, into] {
                                       if (auto s = weak.lock()) {
                                           const StripClipboard& now = stripClipboard();
                                           (*s)->pasteItems(
                                               {now.devices, now.modulators, now.songModulators, now.label}, pasteIndex,
                                               "Pasted", into);
                                       }
                                   }));
    if (!items.empty() && full) {
        menu->addChild(menus::item(icons::kDuplicate, "Duplicate", shortcutLabel(Action::Duplicate), [weak] {
            if (auto s = weak.lock())
                (*s)->duplicateSelection();
        }));
        menu->addChild(menus::item(icons::kDelete, "Delete", shortcutLabel(Action::Delete), [weak] {
            if (auto s = weak.lock())
                (*s)->deleteSelection();
        }));
    }
}

void DeviceStrip::drawForeground(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    if (!ctx.module() || !deviceActions::stripOpen(ctx) || squeezed())
        return;
    nvgSave(vg);
    nvgIntersectScissor(vg, chainLeft, 0, box.size.x - chainLeft, box.size.y);
    // The cards' own modulator sections: drawn every frame, for their live graphs and Macro levels.
    drawSections(vg, false);
    drawCaptions(vg);
    for (const Part& p : parts)
        if (p.kind == Kind::PatternGrid)
            drawPatternGrid(vg, p);
    for (size_t i = 0; i < parts.size(); i++)
        if ((parts[i].kind == Kind::Tag || parts[i].kind == Kind::Switch) && isLive(parts[i]))
            drawTag(vg, parts[i], int(i) == hovered);
    // The device being moved fades where it was, and a line shows where it lands.
    for (const Part& p : parts)
        if (p.kind == Kind::Card && draggedDevice && p.id == draggedDevice)
            draw::roundedRect(vg, p.rect, mx::kDeviceCardRadius, nvgTransRGBAf(theme::deviceColors().ground, 0.6f));
    if (dropIndex >= 0)
        for (const Part& p : parts)
            if ((p.kind == Kind::Insert && p.device == dropIndex) ||
                (p.kind == Kind::AddTile && dropIndex >= int(chain().size()))) {
                float x = p.kind == Kind::Insert ? p.rect.getCenter().x : p.rect.pos.x - 6;
                draw::roundedRect(vg, Rect(x - 1.5f, cardTop - 2, 3, cardHeight + 4), 1.5f, c.accent);
            }
    nvgRestore(vg);
    if (modulatorDrag)
        drawModulatorDrag(vg, *modulatorDrag);
    // Under the strip when the pane has room there; otherwise over the top of the cards.
    float bannerY = roomBelow >= 28 ? box.size.y + 4 : 2;
    drawMappingBanner(vg, ctx, chainLeft, bannerY, 20, box.size.x - chainLeft - 8);
}

namespace {

/// While mapping, what to do, in the modulator's colour: a pill floating just under the strip, over the notes'
/// ruler, where there is always room. False when not mapping.
bool drawMappingBanner(NVGcontext* vg, EditorContext& ctx, float x, float y, float height, float maxWidth) {
    TesseraModule* m = ctx.module();
    const Modulator* mod =
        m && ctx.mappingModulator ? findModulator(m->song(), ModulatorId(ctx.mappingModulator)) : nullptr;
    if (!mod || maxWidth < 60)
        return false;
    const theme::Palette& c = theme::colors();
    NVGcolor color = deviceActions::colorOf(mod->id);
    draw::TextStyle strong{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0,
                           NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle text{theme::fonts::ui(), theme::metrics::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    std::string title = "Mapping " + mod->name;
    std::string hint =
        "click a lit setting: " + mod->name + " moves it by 50%. Drag it up or down for more or less  ·  Esc when done";
    float w = std::min(maxWidth, 26 + draw::textWidth(vg, strong, title) + 10 + draw::textWidth(vg, text, hint) + 10);
    Rect pill(x, y, w, height);
    draw::roundedRect(vg, pill, 4, c.bg1);
    draw::roundedRect(vg, pill, 4, nvgTransRGBAf(color, 0.14f));
    draw::roundedRectStroke(vg, pill, 4, color, 1);
    nvgBeginPath(vg);
    nvgCircle(vg, pill.pos.x + 10, pill.getCenter().y, 4);
    nvgFillColor(vg, color);
    nvgFill(vg);
    float tx = pill.pos.x + 20;
    draw::text(vg, strong, tx, pill.getCenter().y, title);
    tx += draw::textWidth(vg, strong, title) + 10;
    draw::text(vg, text, tx, pill.getCenter().y, draw::ellipsize(vg, text, hint, pill.getRight() - tx - 6));
    return true;
}

} // namespace

} // namespace tessera
