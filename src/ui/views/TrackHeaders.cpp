#include "TrackHeaders.hpp"

#include "../../model/DeviceLookup.hpp"
#include "../../model/LaneModulators.hpp"
#include "../../model/Render.hpp"
#include "../../model/TempoMap.hpp"

#include "../../model/AudioEdits.hpp"
#include "AudioClipDraw.hpp"
#include "MixerPane.hpp"

#include "../../model/Sends.hpp"
#include "../../model/TrackCommands.hpp"
#include "../../module/OutputModuleBase.hpp"
#include "../../module/Registry.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/AudioActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/DrumActions.hpp"
#include "../editing/SendActions.hpp"
#include "../editing/Sources.hpp"
#include "../editing/TrackActions.hpp"
#include "../interaction/ClickOrDrag.hpp"
#include "../interaction/Navigation.hpp"
#include "../interaction/Shortcuts.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/InlineTextField.hpp"
#include "../widgets/Menus.hpp"
#include "Arranger.hpp"
#include "ArrangerLanes.hpp"
#include "AutomationEditor.hpp"

#include <algorithm>

namespace tessera {

using rack::math::Rect;
using rack::math::Vec;

namespace {

constexpr float kPad = 8;
constexpr float kIndent = 12;
constexpr float kButtonW = 20;
constexpr float kButtonH = 16;
constexpr float kButtonGap = 3;
// Below this column width (the in-panel editor), buttons shrink so the track name keeps its room.
constexpr float kCompactWidth = 180;
constexpr float kButtonWCompact = 16;
constexpr float kButtonHCompact = 14;
constexpr float kButtonGapCompact = 2;
constexpr float kArmWidth = 16;
constexpr float kArmWidthCompact = 13;
constexpr float kTileWidth = 18;
constexpr float kTileWidthCompact = 16;
constexpr float kNameGap = 6;
constexpr float kDrumMarkWidth = 16;
constexpr float kEdgeZone = 4;
constexpr float kFoldZone = 22;
constexpr float kCompactHeight = 24;
constexpr float kExpandedHeight = 96;
constexpr float kRowTopPad = 6;
constexpr float kAddIcon = 20; // a button of the rows that add something
constexpr float kAddRing = 10; // the small knob of Volume and Pan there
constexpr float kAddRowHeight = 28;
constexpr float kLevelBarH = 6;
constexpr float kLevelHitH = 12;
constexpr float kPanSize = 16;
constexpr float kDbTextWidth = 44;
constexpr float kMinFromWidth = 34; // narrower than this, the words go rather than squeeze the name
constexpr float kMixMinName = 26;   // a mix row's name, shortest
constexpr float kMixMinLevel = 36;  // a mix row's level, shortest before the pan goes
constexpr float kWidthEdge = 4;     // the column's right edge: drag to widen it
constexpr float kMinHeaderWidth = 100, kMaxHeaderWidth = 400;
constexpr float kMixIndent = 14; // a part's sends sit this much further in than the part
constexpr float kMixArrow = 11;  // a mix fold's arrow, before its dots
constexpr float kMixDot = 4;     // one dot per row a mix fold hides, three to a line, two lines at most
constexpr int kMixDotsShown = 6; // more rows than this show five dots and a "+"

/// Drags a track's bottom edge. With Alt every track takes the new height.
class ResizeLaneGesture : public DragGesture {
  public:
    ResizeLaneGesture(EditorContext& ctx, AutomationId lane, float startY)
        : ctx(ctx), lane(lane), startY(startY), startHeight(ctx.state().laneHeight(lane)) {}
    void update(Vec pos, Modifiers mods) override {
        height = std::clamp(startHeight + (pos.y - startY), TrackAxis::kMinHeight, TrackAxis::kMaxHeight);
        ctx.state().laneHeights[lane.value] = height;
    }
    void cancel() override { ctx.state().laneHeights[lane.value] = startHeight; }
    std::string readout() const override { return std::to_string(int(height)) + " px"; }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    EditorContext& ctx;
    AutomationId lane;
    float startY;
    double startHeight;
    double height = 0;
};

class ResizeTrackGesture : public DragGesture {
  public:
    ResizeTrackGesture(EditorContext& ctx, TrackId track, float startY)
        : ctx(ctx), track(track), startY(startY), startHeights(ctx.state().trackHeights),
          startHeight(ctx.state().trackHeight(track)) {}

    void update(Vec pos, Modifiers mods) override {
        ctx.state().trackHeights = startHeights;
        double h = std::clamp(startHeight + (pos.y - startY), TrackAxis::kMinHeight, TrackAxis::kMaxHeight);
        if (mods.alt) {
            for (const Track& t : ctx.module()->song().tracks)
                ctx.state().trackHeights[t.id.value] = h;
        } else {
            ctx.state().trackHeights[track.value] = h;
        }
        height = h;
    }
    void cancel() override { ctx.state().trackHeights = startHeights; }
    std::string readout() const override { return std::to_string(int(height)) + " px"; }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    EditorContext& ctx;
    TrackId track;
    float startY;
    std::map<uint64_t, double> startHeights;
    double startHeight;
    double height = 0;
};

/// Drags tracks (or a whole group) to a new place; an insertion line shows where they will land.
class ReorderGesture : public DragGesture {
  public:
    ReorderGesture(EditorContext& ctx, TrackHeaders& headers, std::vector<TrackId> ids, std::optional<GroupId> ownGroup)
        : ctx(ctx), headers(headers), ids(std::move(ids)), ownGroup(ownGroup) {}

    void update(Vec pos, Modifiers mods) override {
        target = headers.dropTargetAt(pos.y);
        if (ownGroup) {
            // A group moves as a whole and stays itself; groups don't nest. Dropped inside another group, it
            // lands just before that group.
            if (target.group && *target.group != *ownGroup) {
                const Song& song = ctx.module()->song();
                for (const TrackGroup& g : song.groups)
                    if (g.id == *target.group && !g.tracks.empty())
                        target.before = song.trackIndex(g.tracks.front());
            }
            target.group = ownGroup;
        }
    }
    void commit() override { trackActions::move(ctx, ids, target.before, target.group); }
    void drawOverlay(NVGcontext* vg) override {
        float x = target.indented ? kIndent : 0;
        nvgBeginPath(vg);
        nvgRect(vg, x, target.lineY - 1, headers.box.size.x - x, 2);
        nvgFillColor(vg, theme::colors().accent);
        nvgFill(vg);
    }
    std::string readout() const override {
        return ids.size() == 1 ? "Move track" : "Move " + std::to_string(ids.size()) + " tracks";
    }
    CursorShape cursor() const override { return CursorShape::Move; }
    bool autoScrollY() const override { return true; }

  private:
    EditorContext& ctx;
    TrackHeaders& headers;
    std::vector<TrackId> ids;
    std::optional<GroupId> ownGroup;
    TrackHeaders::DropTarget target;
};

/// A small drum shell, drawn before a drum track's name; instrument tracks need no mark.
void drawDrumMark(NVGcontext* vg, float x, float cy, NVGcolor color) {
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.2f);
    nvgBeginPath(vg);
    nvgEllipse(vg, x + 5, cy - 1.5f, 4.5f, 2);
    nvgMoveTo(vg, x + 0.5f, cy - 1.5f);
    nvgLineTo(vg, x + 0.5f, cy + 2);
    nvgMoveTo(vg, x + 9.5f, cy - 1.5f);
    nvgLineTo(vg, x + 9.5f, cy + 2);
    nvgStroke(vg);
    nvgBeginPath(vg);
    nvgEllipse(vg, x + 5, cy + 2, 4.5f, 2);
    nvgStroke(vg);
}

/// The jack mark for "no output module plays this track", in the queue colour so it reads as a warning.
void drawMissingOutput(NVGcontext* vg, Rect r, bool hover, NVGcolor color) {
    if (hover)
        draw::roundedRect(vg, r, 3, theme::colors().line0);
    Vec c = r.getCenter();
    nvgBeginPath(vg);
    nvgCircle(vg, c.x, c.y, 4);
    nvgStrokeColor(vg, color);
    nvgStrokeWidth(vg, 1.3f);
    nvgStroke(vg);
    nvgBeginPath(vg);
    nvgCircle(vg, c.x, c.y, 1.3f);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

void drawFoldArrow(NVGcontext* vg, float x, float cy, bool folded, NVGcolor color) {
    nvgBeginPath(vg);
    if (folded) {
        nvgMoveTo(vg, x, cy - 4);
        nvgLineTo(vg, x + 5, cy);
        nvgLineTo(vg, x, cy + 4);
    } else {
        nvgMoveTo(vg, x - 1, cy - 2.5f);
        nvgLineTo(vg, x + 7, cy - 2.5f);
        nvgLineTo(vg, x + 3, cy + 2.5f);
    }
    nvgClosePath(vg);
    nvgFillColor(vg, color);
    nvgFill(vg);
}

void drawSmallButton(NVGcontext* vg, Rect r, const char* label, bool on, bool hover, NVGcolor onColor) {
    const theme::Palette& c = theme::colors();
    NVGcolor fill = on ? onColor : hover ? c.line0 : c.bg2;
    draw::roundedRect(vg, r, 3, fill);
    draw::TextStyle style{theme::fonts::uiStrong(), theme::metrics::kTextRuler, on ? c.ink : c.text1,
                          NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    draw::text(vg, style, r.getCenter().x, r.getCenter().y + 0.5f, label);
}

} // namespace

// ---- Geometry -----------------------------------------------------------------------------------------------

float TrackHeaders::lineY(float top, float h) {
    // Centered in compact rows; otherwise on the row's first line.
    return std::min(top + kRowTopPad + kButtonH / 2, top + h / 2);
}

float TrackHeaders::indentOf(const TrackRow& row) const { return row.inGroup ? kIndent : 0; }

bool TrackHeaders::compact() const { return box.size.x < kCompactWidth; }

Rect TrackHeaders::soloRect(float top, float h) {
    float w = compact() ? kButtonWCompact : kButtonW;
    float bh = compact() ? kButtonHCompact : kButtonH;
    float pad = compact() ? kPad / 2 : kPad;
    return Rect(box.size.x - pad - w, lineY(top, h) - bh / 2, w, bh);
}

Rect TrackHeaders::muteRect(float top, float h) {
    Rect s = soloRect(top, h);
    float gap = compact() ? kButtonGapCompact : kButtonGap;
    return Rect(s.pos.x - gap - s.size.x, s.pos.y, s.size.x, s.size.y);
}

Rect TrackHeaders::armRect(float top, float h) {
    Rect m = muteRect(top, h);
    float w = compact() ? kArmWidthCompact : kArmWidth;
    return Rect(m.pos.x - (compact() ? kButtonGapCompact : kButtonGap) - w, m.pos.y, w, m.size.y);
}

Rect TrackHeaders::outputRect(float top, float h) {
    Rect a = armRect(top, h);
    float w = compact() ? kArmWidthCompact : kArmWidth;
    return Rect(a.pos.x - w, a.pos.y, w, a.size.y);
}

bool TrackHeaders::missingOutput(const Track& track) {
    TesseraModule* m = ctx.module();
    return m && m->song().hasNotes(track) && !Registry::get().hasOutputFor(m->id, track.id);
}

Rect TrackHeaders::nameRect(int row) {
    const TrackRow& r = owner.rows[size_t(row)];
    float top = float(owner.tracks.trackTop(row));
    float h = float(owner.tracks.trackHeight(row));
    float y = lineY(top, h);
    if (r.kind == TrackRow::Kind::Group)
        return Rect(kFoldZone + 14, y - 9, box.size.x - kFoldZone - 14 - kPad, 18);
    const Track* t = ctx.module() ? ctx.module()->song().findTrack(r.track) : nullptr;
    float x = indentOf(r) + (compact() ? kTileWidthCompact : kTileWidth) + kNameGap;
    Rect fold = trackMixFold(row, top, h);
    if (fold.size.x > 0)
        x = fold.getRight() + 4;
    if (t && t->type == TrackType::Drum)
        x += kDrumMarkWidth;
    bool noOutput = t && missingOutput(*t);
    float right = noOutput ? outputRect(top, h).pos.x : armRect(top, h).pos.x;
    return Rect(x, y - 9, std::max(0.f, right - 4 - x), 18);
}

Rect TrackHeaders::addRowRect() {
    float top = float(owner.tracks.contentHeight() - owner.tracks.scroll());
    return Rect(kPad / 2, top + 4, box.size.x - kPad, kAddRowHeight - 8);
}

bool TrackHeaders::showsMaster() const {
    TesseraModule* m = ctx.module();
    // The tempo lane lives under it, also in a song that only sends notes and CV.
    return m && (m->makesSound() || tempoLane(m->song()));
}

Rect TrackHeaders::masterRowRect() {
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++)
        if (owner.rows[i].kind == TrackRow::Kind::Master) {
            float top = float(owner.tracks.trackTop(int(i)));
            float h = float(owner.tracks.trackHeight(int(i)));
            return Rect(kPad / 2, top + (h - kMasterRowHeight) / 2, box.size.x - kPad, kMasterRowHeight);
        }
    return Rect();
}

Rect TrackHeaders::masterLanesRect() {
    Rect level = masterLevelRect();
    if (level.size.x <= 0)
        return Rect();
    return Rect(level.pos.x - 17, masterRowRect().getCenter().y - 7, 14, 14);
}

Rect TrackHeaders::masterLevelRect() {
    Rect row = masterRowRect();
    if (row.size.x <= 0)
        return Rect();
    // Room for "Master" and its lanes arrow before the bar.
    float x = row.pos.x + (compact() ? kTileWidthCompact : kTileWidth) + kNameGap + 56;
    float right = row.getRight() - 8 - kDbTextWidth;
    return Rect(x, row.getCenter().y - kLevelHitH / 2, std::max(40.f, right - x), kLevelHitH);
}

void TrackHeaders::openAddMenu() {
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    bool full = !trackActions::canAdd(ctx.module()->song(), 1);
    menu->addChild(menus::label(full ? trackActions::kTracksFull : "Add"));
    menu->addChild(menus::item(
        icons::kNotes, "Instrument track", shortcutLabel(Action::AddInstrumentTrack),
        [c] { trackActions::add(*c, TrackType::Instrument); }, full));
    menu->addChild(menus::item(
        icons::kDrum, "Drum track", shortcutLabel(Action::AddDrumTrack),
        [c] { trackActions::add(*c, TrackType::Drum); }, full));
    menu->addChild(menus::item(
        icons::kAudio, "Audio track", "or drop audio files", [c] { trackActions::add(*c, TrackType::Audio); }, full));
}

namespace {

/// The text of a button that adds something.
draw::TextStyle addText(NVGcolor color) {
    return {theme::fonts::ui(), theme::metrics::kTextRuler, color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
}

/// Lays the buttons of an "add" row out from `x`. In a narrow column the "⋯" gives way first (a right-click opens the
/// same menu), then the names, then the buttons at the end.
template <typename Buttons>
void placeAddButtons(Buttons& buttons, float x, float top, float h, float right) {
    NVGcontext* vg = APP->window->vg;
    float size = std::min(kAddIcon, h - 2);
    auto widthOf = [&](const auto& b, bool names) {
        if (!b.ring)
            return size;
        return names ? 5 + kAddRing + 4 + draw::textWidth(vg, addText(NVGcolor()), b.text) + 5 : size;
    };
    float all = 0;
    for (const auto& b : buttons)
        all += widthOf(b, true);
    if (x + all > right && !buttons.empty() && buttons.back().paths == icons::kMore) {
        all -= size;
        if (x + all <= right)
            buttons.pop_back();
    }
    bool names = x + all <= right;
    for (size_t i = 0; i < buttons.size(); i++) {
        float w = widthOf(buttons[i], names);
        if (x + w > right) {
            buttons.resize(i);
            return;
        }
        buttons[i].box = Rect(x, top + (h - size) / 2, w, size);
        if (!names)
            buttons[i].text.clear();
        x += w;
    }
}

/// The button under `pos`, or -1.
template <typename Buttons>
int buttonAt(const Buttons& buttons, Vec pos) {
    for (size_t i = 0; i < buttons.size(); i++)
        if (buttons[i].box.contains(pos))
            return int(i);
    return -1;
}

} // namespace

std::vector<TrackHeaders::AddButton> TrackHeaders::laneButtons(int index, float top, float h) {
    std::vector<AddButton> out;
    TesseraModule* m = ctx.module();
    if (!m || index < 0 || index >= int(owner.rows.size()))
        return out;
    const TrackRow& row = owner.rows[size_t(index)];
    const Track* t = m->song().findTrack(row.track);
    if (!t)
        return out;
    EditorContext* c = &ctx;
    TrackId id = t->id;
    if (m->soundIndex(id) >= 0) {
        for (bool pan : {false, true}) {
            AddButton b;
            b.ring = true;
            b.value = pan ? (t->channel.pan + 1) / 2 : faderPosOfDb(t->channel.volumeDb);
            b.text = pan ? "Pan" : "Volume";
            b.tooltip = pan ? "Automate the pan" : "Automate the volume";
            b.action = [c, id, pan] { trackActions::automateMix(*c, id, pan); };
            out.push_back(std::move(b));
        }
    }
    auto icon = [&](const char* paths, std::string tooltip, std::function<void()> action) {
        AddButton b;
        b.paths = paths;
        b.tooltip = std::move(tooltip);
        b.action = std::move(action);
        out.push_back(std::move(b));
    };
    icon(icons::kTurnKnob, "Map a knob: touch it in the rack", [c, id] { trackActions::automateKnob(*c, id); });
    icon(icons::kMidi, "Add MIDI control",
         [c, id] { trackActions::appendMidiLaneItems(menus::open(), *c, id, LaneOwner::ofTrack(id)); });
    icon(icons::kJack, "Add AUTO output", [c, id] { trackActions::addAutomationLane(*c, id); });
    icon(icons::kMore, "More lanes (right-click)",
         [c, id] { trackActions::appendAddLaneItems(menus::open(), *c, id, LaneOwner::ofTrack(id)); });
    placeAddButtons(out, indentOf(row) + kIndent + 2, top, h, box.size.x - kWidthEdge);
    return out;
}

std::vector<TrackHeaders::AddButton> TrackHeaders::trackButtons() {
    std::vector<AddButton> out;
    TesseraModule* m = ctx.module();
    if (!m || int(m->song().tracks.size()) >= kMaxTracks)
        return out;
    EditorContext* c = &ctx;
    auto add = [&](const char* paths, std::string text, std::string tooltip, std::function<void()> action) {
        AddButton b;
        b.paths = paths;
        b.text = std::move(text);
        b.tooltip = std::move(tooltip);
        b.action = std::move(action);
        out.push_back(std::move(b));
    };
    add(icons::kNotes, "", withShortcut("Add an instrument track", Action::AddInstrumentTrack),
        [c] { trackActions::add(*c, TrackType::Instrument); });
    add(icons::kDrum, "", withShortcut("Add a drum track", Action::AddDrumTrack),
        [c] { trackActions::add(*c, TrackType::Drum); });
    add(icons::kAudio, "", "Add an audio track, or drop audio files here",
        [c] { trackActions::add(*c, TrackType::Audio); });
    Rect r = addRowRect();
    placeAddButtons(out, r.pos.x + 22, r.pos.y, r.size.y, r.getRight());
    return out;
}

TrackHeaders::Hit TrackHeaders::hitTest(Vec pos) {
    Hit hit;
    if (pos.x >= box.size.x - kWidthEdge) {
        hit.part = Part::WidthEdge;
        return hit;
    }
    hit.row = owner.tracks.trackAt(pos.y);
    if (hit.row < 0 || hit.row >= int(owner.rows.size())) {
        // Below the tracks: the add row, then empty space (both offer to add a track).
        Hit empty;
        empty.part = addRowRect().contains(pos) ? Part::AddRow : Part::Empty;
        if (empty.part == Part::AddRow)
            empty.button = buttonAt(trackButtons(), pos);
        return empty;
    }
    const TrackRow& row = owner.rows[size_t(hit.row)];
    if (row.kind == TrackRow::Kind::Master) {
        hit.part = masterLevelRect().contains(pos)                   ? Part::MasterLevel
                   : masterLanesRect().grow(Vec(2, 2)).contains(pos) ? Part::Automation
                                                                     : Part::Master;
        return hit;
    }
    float top = float(owner.tracks.trackTop(hit.row));
    float h = float(owner.tracks.trackHeight(hit.row));
    if (row.kind == TrackRow::Kind::Group) {
        hit.part = pos.x < kFoldZone ? Part::Fold : nameRect(hit.row).contains(pos) ? Part::Name : Part::Body;
        return hit;
    }
    if (row.kind == TrackRow::Kind::AddLane) {
        hit.part = Part::AddLane;
        hit.button = buttonAt(laneButtons(hit.row, top, h), pos);
        return hit;
    }
    if (row.kind == TrackRow::Kind::Mix) {
        MixGeometry g = mixGeometry(hit.row, top, h);
        hit.part = g.fold.contains(pos)                    ? Part::MixFold
                   : g.level.grow(Vec(2, 2)).contains(pos) ? Part::MixLevel
                   : g.pan.grow(Vec(2, 2)).contains(pos)   ? Part::MixPan
                   : g.mute.contains(pos)                  ? Part::MixMute
                   : g.solo.contains(pos)                  ? Part::MixSolo
                   : g.name.contains(pos)                  ? Part::Name
                                                           : Part::Body;
        return hit;
    }
    if (row.kind == TrackRow::Kind::Lane) {
        for (const LaneChip& chip : laneChips)
            if (chip.row == hit.row && chip.rect.contains(pos)) {
                hit.part = Part::LaneModulator;
                hit.modulator = chip.modulator;
                return hit;
            }
        hit.part = pos.y >= top + h - kEdgeZone     ? Part::Edge
                   : soloRect(top, h).contains(pos) ? Part::LaneMute
                   : muteRect(top, h).contains(pos) ? Part::LaneState
                                                    : Part::Body;
        return hit;
    }
    const Track* level = ctx.module() ? ctx.module()->song().findTrack(row.track) : nullptr;
    if (pos.y >= top + h - kEdgeZone)
        hit.part = Part::Edge;
    else if (trackMixFold(hit.row, top, h).contains(pos))
        hit.part = Part::MixFold;
    else if (level && levelRect(*level, hit.row, top, h).contains(pos))
        hit.part = Part::Level;
    else if (level && panRect(*level, hit.row, top, h).grow(Vec(2, 2)).contains(pos))
        hit.part = Part::Pan;
    else if (armRect(top, h).contains(pos))
        hit.part = Part::Arm;
    else if (const Track* t = ctx.module() ? ctx.module()->song().findTrack(row.track) : nullptr;
             outputRect(top, h).contains(pos) && t && missingOutput(*t))
        hit.part = Part::Output;
    else if (muteRect(top, h).contains(pos))
        hit.part = Part::Mute;
    else if (soloRect(top, h).contains(pos))
        hit.part = Part::Solo;
    else if (fromRect(hit.row, top, h).contains(pos))
        hit.part = Part::From;
    else if (nameRect(hit.row).contains(pos))
        hit.part = Part::Name;
    else
        hit.part = Part::Body;
    return hit;
}

namespace {

/// Drags an audio track's level bar sideways: relative, Shift or Ctrl/Cmd for fine, a soft detent at 0 dB (Alt
/// skips it). Plays at once through the player's hold; one undo step on release.
class LevelGesture : public DragGesture {
  public:
    LevelGesture(EditorContext& ctx, TrackId track, float width, rack::math::Vec press)
        : ctx(ctx), track(track), width(std::max(20.f, width)), press(press) {
        const Song& song = ctx.module()->song();
        master = track == song.master.id;
        if (master)
            start.volumeDb = song.master.volumeDb;
        else if (const Track* t = song.findTrack(track))
            start = t->channel;
        now = start.volumeDb;
    }
    void update(rack::math::Vec pos, Modifiers mods) override {
        float scale = mods.shift || mods.ctrl ? 0.1f : 1.f;
        float p = MixerPane::faderPos(start.volumeDb) + (pos.x - press.x) / width * scale;
        now = MixerPane::faderDb(std::clamp(p, 0.f, 1.f));
        if (!mods.alt && std::abs(MixerPane::faderPos(now) - 0.75f) * width < 6)
            now = 0;
        ctx.module()->holdChannel(track, now, start.pan, false);
    }
    void commit() override {
        TesseraModule* m = ctx.module();
        if (now != start.volumeDb && master)
            m->perform(setMasterVolume(m->song(), now));
        else if (now != start.volumeDb)
            m->perform(setChannel(m->song(), track, {now, start.pan}, "Volume " + audioDraw::dbText(now)));
        m->releaseChannelHolds();
    }
    void cancel() override { ctx.module()->audioPlayer().releaseHolds(); }
    std::string readout() const override { return (master ? "Master " : "Volume ") + audioDraw::dbText(now); }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    EditorContext& ctx;
    TrackId track;
    bool master = false;
    float width;
    rack::math::Vec press;
    Channel start;
    float now = 0;
};

/// Draws a level bar: the groove, the live level (bright only in its top 6 dB, red past 0 dB) and the fader as a
/// thin bright line. Shared by the audio track rows and the Master row.
void drawLevelBar(NVGcontext* vg, Rect bar, float volts, float volumeDb, NVGcolor dim, NVGcolor bright) {
    const theme::Palette& c = theme::colors();
    draw::roundedRect(vg, bar, 2, theme::recessed(c, c.bg0, 0.5f));
    float db = gainToDb(volts / kFullScaleVolts);
    float pos = std::clamp((db + 60) / 66, 0.f, 1.f);
    if (pos > 0) {
        Rect lit(bar.pos.x, bar.pos.y, bar.size.x * pos, bar.size.y);
        draw::roundedRect(vg, lit, 2, db > -6 ? bright : dim);
        if (db > 0) {
            float zeroX = bar.pos.x + bar.size.x * 60 / 66;
            nvgBeginPath(vg);
            nvgRect(vg, zeroX, bar.pos.y, lit.getRight() - zeroX, bar.size.y);
            nvgFillColor(vg, c.record);
            nvgFill(vg);
        }
    }
    float fx = bar.pos.x + bar.size.x * MixerPane::faderPos(volumeDb);
    nvgBeginPath(vg);
    nvgRect(vg, fx - 1, bar.pos.y - 2, 2, bar.size.y + 4);
    nvgFillColor(vg, c.text0);
    nvgFill(vg);
}

/// "Pan centre", "Pan 30% left".
std::string panText(float pan) {
    if (pan == 0)
        return "Pan centre";
    char text[32];
    snprintf(text, sizeof text, "Pan %.0f%% %s", double(std::abs(pan) * 100), pan < 0 ? "left" : "right");
    return text;
}

/// Drags the header's pan knob up/down: relative, Shift or Ctrl/Cmd for fine.
class HeaderPanGesture : public DragGesture {
  public:
    HeaderPanGesture(EditorContext& ctx, TrackId track, rack::math::Vec press) : ctx(ctx), track(track), press(press) {
        if (const Track* t = ctx.module()->song().findTrack(track))
            start = t->channel;
        now = start.pan;
    }
    void update(rack::math::Vec pos, Modifiers mods) override {
        float scale = mods.shift || mods.ctrl ? 0.1f : 1.f;
        now = std::clamp(start.pan + ((pos.x - press.x) - (pos.y - press.y)) / 100 * scale, -1.f, 1.f);
        if (!mods.alt && std::abs(now) < 0.03f)
            now = 0;
        ctx.module()->holdChannel(track, start.volumeDb, now, true);
    }
    void commit() override {
        TesseraModule* m = ctx.module();
        if (now != start.pan)
            m->perform(setChannel(m->song(), track, {start.volumeDb, now}, "Pan"));
        m->releaseChannelHolds();
    }
    void cancel() override { ctx.module()->audioPlayer().releaseHolds(); }
    std::string readout() const override { return panText(now); }
    CursorShape cursor() const override { return CursorShape::ResizeV; }

  private:
    EditorContext& ctx;
    TrackId track;
    rack::math::Vec press;
    Channel start;
    float now = 0;
};

/// A pan knob: an arc from the centre to where it points, and a ring in a lane's colour when one moves it.
void drawPanKnob(NVGcontext* vg, Rect box, float pan, std::optional<NVGcolor> ring) {
    const theme::Palette& c = theme::colors();
    Vec cc = box.getCenter();
    float r = box.size.x / 2 - 2;
    nvgBeginPath(vg);
    nvgArc(vg, cc.x, cc.y, r, float(M_PI) * 0.75f, float(M_PI) * 2.25f, NVG_CW);
    nvgStrokeColor(vg, theme::recessed(c, c.bg0, 0.6f));
    nvgStrokeWidth(vg, 2);
    nvgStroke(vg);
    float at = float(M_PI) * 1.5f + pan * float(M_PI) * 0.75f;
    nvgBeginPath(vg);
    nvgMoveTo(vg, cc.x, cc.y);
    nvgLineTo(vg, cc.x + std::cos(at) * r, cc.y + std::sin(at) * r);
    nvgStrokeColor(vg, c.text0);
    nvgStrokeWidth(vg, 1.5f);
    nvgStroke(vg);
    if (ring) {
        nvgBeginPath(vg);
        nvgCircle(vg, cc.x, cc.y, r + 2.5f);
        nvgStrokeColor(vg, *ring);
        nvgStrokeWidth(vg, 1.f);
        nvgStroke(vg);
    }
}

/// Drags the column's right edge: the headers get wider or narrower, saved with the editor's view.
class HeaderWidthGesture : public DragGesture {
  public:
    HeaderWidthGesture(EditorContext& ctx, Vec press) : ctx(ctx), press(press), start(ctx.view().headerWidth) {}
    void update(Vec pos, Modifiers mods) override {
        ctx.view().headerWidth = std::clamp(start + (pos.x - press.x), kMinHeaderWidth, kMaxHeaderWidth);
    }
    void cancel() override { ctx.view().headerWidth = start; }
    std::string readout() const override { return std::to_string(int(ctx.view().headerWidth)) + " px"; }
    CursorShape cursor() const override { return CursorShape::ResizeH; }

  private:
    EditorContext& ctx;
    Vec press;
    float start;
};

/// Whether two mix rows are the same row.
bool sameMixRow(const TrackRow& a, const TrackRow& b) {
    return a.track == b.track && a.mix == b.mix && a.from == b.from && a.other == b.other;
}

/// Drags a mix row's level sideways or a part's pan (as the track's own): relative, Shift or Ctrl/Cmd for fine, a
/// soft detent at 0 dB or centre that Alt skips. It plays at once and is one undo step on release.
class MixGesture : public DragGesture {
  public:
    MixGesture(EditorContext& ctx, TrackHeaders& headers, const TrackRow& row, bool pan, float width, Vec press)
        : ctx(ctx), headers(headers), row(row), pan(pan), width(std::max(20.f, width)), press(press) {
        start = now = headers.mixValue(row);
    }
    void update(Vec pos, Modifiers mods) override {
        float scale = mods.shift || mods.ctrl ? 0.1f : 1.f;
        if (pan) {
            now.pan = std::clamp(start.pan + ((pos.x - press.x) - (pos.y - press.y)) / 100 * scale, -1.f, 1.f);
            if (!mods.alt && std::abs(now.pan) < 0.03f)
                now.pan = 0;
        } else {
            float p = MixerPane::faderPos(start.volumeDb) + (pos.x - press.x) / width * scale;
            now.volumeDb = MixerPane::faderDb(std::clamp(p, 0.f, 1.f));
            if (!mods.alt && std::abs(MixerPane::faderPos(now.volumeDb) - 0.75f) * width < 6)
                now.volumeDb = 0;
        }
        headers.mixHold = TrackHeaders::MixHold{row, now};
        TesseraModule* m = ctx.module();
        if (row.mix != TrackRow::Mix::Part) {
            TrackId from, to;
            TrackHeaders::sendOf(row, from, to);
            m->audioPlayer().holdSend(from.value, to.value, dbToGain(now.volumeDb), row.from.key());
        } else if (row.from.kind == SendFrom::Kind::Lane) {
            m->holdDrumInput(row.track, row.from.lane, now);
        } else {
            sources::previewInput(ctx, row.track, module(), now.volumeDb, now.pan);
        }
    }
    void commit() override {
        if (now != start)
            headers.commitMix(row, now, readout());
        release();
    }
    void cancel() override {
        ctx.module()->audioPlayer().releaseHolds();
        release();
    }
    std::string readout() const override {
        if (pan)
            return panText(now.pan);
        return (row.mix == TrackRow::Mix::Part ? "Volume " : "Send ") + audioDraw::dbText(now.volumeDb);
    }
    CursorShape cursor() const override { return pan ? CursorShape::ResizeV : CursorShape::ResizeH; }

  private:
    /// The input's output module, or -1 for the clips.
    int64_t module() const { return row.from.kind == SendFrom::Kind::Input ? row.from.module : -1; }
    void release() {
        headers.mixHold.reset();
        TesseraModule* m = ctx.module();
        if (row.mix != TrackRow::Mix::Part)
            m->releaseChannelHolds();
        else if (row.from.kind == SendFrom::Kind::Lane)
            m->releaseDrumInputHolds();
        else
            sources::endInputPreview(ctx, row.track, module());
    }
    EditorContext& ctx;
    TrackHeaders& headers;
    TrackRow row;
    bool pan;
    float width;
    Vec press;
    Channel start, now;
};

} // namespace

Rect TrackHeaders::levelRect(const Track& t, int row, float top, float h) {
    // Every track that makes sound has the second line (§7.9): audio tracks, and tracks whose IN brings audio back.
    if (h < theme::metrics::kLevelLineMinHeight || !ctx.module() || ctx.module()->soundIndex(t.id) < 0)
        return Rect();
    float x = indentOf(owner.rows[size_t(row)]) + (compact() ? kTileWidthCompact : kTileWidth) + kNameGap;
    float right = box.size.x - kPad - kPanSize - 4 - kDbTextWidth;
    float y = top + kRowTopPad + kButtonH + 8;
    return Rect(x, y - kLevelHitH / 2, std::max(40.f, right - x), kLevelHitH);
}

Rect TrackHeaders::panRect(const Track& t, int row, float top, float h) {
    Rect level = levelRect(t, row, top, h);
    if (level.size.x <= 0)
        return Rect();
    return Rect(box.size.x - kPad - kPanSize, level.getCenter().y - kPanSize / 2, kPanSize, kPanSize);
}

void TrackHeaders::drawLevelLine(NVGcontext* vg, const Track& t, int row, float top, float h) {
    Rect hit = levelRect(t, row, top, h);
    if (hit.size.x <= 0)
        return;
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    int index = m->soundIndex(t.id);
    float volume = t.channel.volumeDb, pan = t.channel.pan, automated, held;
    if (m->audioPlayer().automated(index, false, automated))
        volume = automated;
    if (m->audioPlayer().automated(index, true, automated))
        pan = automated;
    if (m->audioPlayer().held(t.id.value, false, held))
        volume = gainToDb(held);
    if (m->audioPlayer().held(t.id.value, true, held))
        pan = held;
    Rect bar(hit.pos.x, hit.getCenter().y - kLevelBarH / 2, hit.size.x, kLevelBarH);
    // The live level in the track colour, faint, and bright only in its top 6 dB, so a busy song doesn't flicker
    // in every row.
    float level = std::max(m->audioPlayer().level(index, 0), m->audioPlayer().level(index, 1));
    drawLevelBar(vg, bar, level, volume, theme::track(t.color, 0.4f), theme::track(t.color, 0.95f));
    // A lane on the fader or pan: a ring in its colour (§7.3).
    auto laneColor = [&](LaneDrive drive) -> std::optional<NVGcolor> {
        for (const AutomationEnvelope& l : t.automation)
            if (l.drive == drive && l.part == 0 && !l.mute)
                return theme::track(l.color ? l.color : t.color);
        return std::nullopt;
    };
    if (std::optional<NVGcolor> ring = laneColor(LaneDrive::Volume))
        draw::roundedRectStroke(vg, bar.grow(Vec(2, 3)), 3, *ring, 1.f);
    draw::TextStyle mono{theme::fonts::mono(), theme::metrics::kTextRuler, c.text1, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    Rect panBox = panRect(t, row, top, h);
    draw::text(vg, mono, panBox.pos.x - 4, hit.getCenter().y, audioDraw::dbText(volume));
    drawPanKnob(vg, panBox, pan, laneColor(LaneDrive::Pan));
}

TrackHeaders::DropTarget TrackHeaders::dropTargetAt(float y) {
    const Song& song = ctx.module()->song();
    DropTarget t;
    int row = owner.tracks.trackAt(y);
    if (row < 0 || row >= int(owner.rows.size())) {
        t.before = int(song.tracks.size());
        t.lineY = float(owner.tracks.contentHeight() - owner.tracks.scroll());
        return t;
    }
    const TrackRow& r = owner.rows[size_t(row)];
    float top = float(owner.tracks.trackTop(row));
    float h = float(owner.tracks.trackHeight(row));
    bool upper = y < top + h / 2;
    if (r.kind == TrackRow::Kind::Group) {
        const TrackGroup* g = song.findGroup(r.group);
        int first = g && !g->tracks.empty() ? song.trackIndex(g->tracks.front()) : int(song.tracks.size());
        t.before = first;
        if (upper) {
            t.lineY = top;
        } else {
            // Onto the header's lower half: into the group, at its top.
            t.group = r.group;
            t.lineY = top + h;
            t.indented = true;
        }
        return t;
    }
    int index = song.trackIndex(r.track);
    t.before = upper ? index : index + 1;
    t.lineY = upper ? top : top + h;
    if (r.inGroup) {
        t.group = r.group;
        t.indented = true;
    }
    return t;
}

// ---- Mouse --------------------------------------------------------------------------------------------------

std::unique_ptr<DragGesture> TrackHeaders::startGesture(Vec pos, int button, Modifiers mods) {
    ctx.state().songTarget = SongTarget::Tracks;
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return nullptr;
    Hit hit = hitTest(pos);
    if (hit.part == Part::WidthEdge)
        return std::make_unique<HeaderWidthGesture>(ctx, pos);
    if (hit.part == Part::MasterLevel) {
        // Like a track's level bar: a click in place does nothing, so the bar never jumps.
        auto inner = std::make_unique<LevelGesture>(ctx, ctx.module()->song().master.id, masterLevelRect().size.x, pos);
        return std::make_unique<ClickOrDrag>(std::move(inner), pos, [] {});
    }
    if (hit.row >= 0 && hit.row < int(owner.rows.size()) && owner.rows[size_t(hit.row)].kind == TrackRow::Kind::Master)
        return nullptr;
    if (hit.row < 0 || hit.part == Part::Fold || hit.part == Part::Arm || hit.part == Part::Mute ||
        hit.part == Part::Solo || hit.part == Part::Automation || hit.part == Part::Output ||
        hit.part == Part::MixFold || hit.part == Part::MixMute || hit.part == Part::MixSolo || hit.part == Part::From)
        return nullptr;
    const TrackRow& row = owner.rows[size_t(hit.row)];
    if (row.kind == TrackRow::Kind::Mix) {
        if (hit.part != Part::MixLevel && hit.part != Part::MixPan)
            return nullptr;
        // A click in place does nothing, so the bar never jumps.
        float top = float(owner.tracks.trackTop(hit.row)), h = float(owner.tracks.trackHeight(hit.row));
        MixGeometry g = mixGeometry(hit.row, top, h);
        auto inner = std::make_unique<MixGesture>(ctx, *this, row, hit.part == Part::MixPan, g.level.size.x, pos);
        return std::make_unique<ClickOrDrag>(std::move(inner), pos, [] {});
    }
    if (row.isLane()) {
        if (hit.part == Part::Edge && row.kind == TrackRow::Kind::Lane)
            return std::make_unique<ResizeLaneGesture>(ctx, row.lane, pos.y);
        // A click on a lane's name picks it for editing (click below): the corner's tools become the curve toolbox.
        return nullptr;
    }
    if (row.kind == TrackRow::Kind::Group) {
        const TrackGroup* g = ctx.module()->song().findGroup(row.group);
        if (!g || g->tracks.empty())
            return nullptr;
        GroupId gid = row.group;
        auto onClick = [this, gid] {
            const TrackGroup* group = ctx.module()->song().findGroup(gid);
            if (group && !group->tracks.empty()) {
                ctx.state().selectedTracks = group->tracks;
                ctx.state().selectedTrack = group->tracks.front();
            }
        };
        return std::make_unique<ClickOrDrag>(std::make_unique<ReorderGesture>(ctx, *this, g->tracks, gid), pos,
                                             onClick);
    }
    if (hit.part == Part::Edge)
        return std::make_unique<ResizeTrackGesture>(ctx, row.track, pos.y);
    if (hit.part == Part::Level || hit.part == Part::Pan) {
        // A click without moving selects the track, so the bar never jumps (§7.5).
        TrackId id = row.track;
        const Track* t = ctx.module()->song().findTrack(id);
        float top = float(owner.tracks.trackTop(hit.row)), h = float(owner.tracks.trackHeight(hit.row));
        std::unique_ptr<DragGesture> inner;
        if (hit.part == Part::Level)
            inner = std::make_unique<LevelGesture>(ctx, id, t ? levelRect(*t, hit.row, top, h).size.x : 100, pos);
        else
            inner = std::make_unique<HeaderPanGesture>(ctx, id, pos);
        return std::make_unique<ClickOrDrag>(std::move(inner), pos,
                                             [this, id, mods] { trackActions::click(ctx, id, mods.shift, mods.ctrl); });
    }

    // A press selects at once (so a drag moves what you grabbed); a click in place adjusts the selection.
    TrackId id = row.track;
    const std::vector<TrackId>& sel = ctx.state().selectedTracks;
    bool wasSelected = std::find(sel.begin(), sel.end(), id) != sel.end();
    if (!wasSelected)
        trackActions::click(ctx, id, mods.shift, mods.ctrl);
    auto onClick = [this, id, wasSelected, mods] {
        if (wasSelected)
            trackActions::click(ctx, id, mods.shift, mods.ctrl);
    };
    return std::make_unique<ClickOrDrag>(
        std::make_unique<ReorderGesture>(ctx, *this, trackActions::targets(ctx, id), std::nullopt), pos, onClick);
}

void TrackHeaders::click(Vec pos, int button, Modifiers mods) {
    ctx.state().songTarget = SongTarget::Tracks;
    Hit hit = hitTest(pos);
    if (hit.part == Part::Master) {
        if (button == GLFW_MOUSE_BUTTON_LEFT)
            ctx.state().mixerOpen = true;
        return;
    }
    if (hit.row >= 0 && hit.row < int(owner.rows.size()) &&
        owner.rows[size_t(hit.row)].kind == TrackRow::Kind::Master) {
        TrackId id = owner.rows[size_t(hit.row)].track;
        if (button == GLFW_MOUSE_BUTTON_RIGHT && hit.part == Part::MasterLevel) {
            EditorContext* c = &ctx;
            rack::ui::Menu* menu = menus::open();
            menu->addChild(menus::item(icons::kAutomation, "Automate in the timeline", "",
                                       [c, id] { trackActions::automateMix(*c, id, false); }));
            menu->addChild(menus::item(icons::kTempo, "Tempo lane: draw tempo changes", "",
                                       [c] { trackActions::automateTempo(*c); }));
            menu->addChild(menus::item(icons::kReset, "Reset to 0 dB", "double-click", [c] {
                TesseraModule* m = c->module();
                if (m->song().master.volumeDb != 0)
                    m->perform(setMasterVolume(m->song(), 0));
            }));
        } else if (button == GLFW_MOUSE_BUTTON_LEFT && hit.part == Part::Automation) {
            std::set<uint64_t>& open = ctx.state().openAutomation;
            if (!open.erase(id.value))
                open.insert(id.value);
        }
        return;
    }
    if (hit.row < 0) {
        // Empty space and the add row: a click on the add row or a right-click anywhere below the tracks.
        std::vector<AddButton> adds = trackButtons();
        if (hit.part == Part::AddRow && button == GLFW_MOUSE_BUTTON_LEFT && hit.button >= 0)
            adds[size_t(hit.button)].action();
        else if (hit.part == Part::AddRow || button == GLFW_MOUSE_BUTTON_RIGHT)
            openAddMenu();
        return;
    }
    const TrackRow& row = owner.rows[size_t(hit.row)];
    if (hit.part == Part::MixFold && button == GLFW_MOUSE_BUTTON_LEFT) {
        toggleMix(row.track, row.kind == TrackRow::Kind::Mix ? row.from : SendFrom());
        return;
    }
    if (row.kind == TrackRow::Kind::Mix) {
        clickMix(row, hit, button, mods);
        return;
    }
    if (row.kind == TrackRow::Kind::AddLane) {
        // Beside the icons, or a right-click: everything a lane can be made for.
        std::vector<AddButton> adds = laneButtons(hit.row, 0, float(owner.tracks.trackHeight(hit.row)));
        if (button == GLFW_MOUSE_BUTTON_LEFT && hit.button >= 0 && hit.button < int(adds.size()))
            adds[size_t(hit.button)].action();
        else
            trackActions::appendAddLaneItems(menus::open(), ctx, row.track, LaneOwner::ofTrack(row.track));
        return;
    }
    if (row.kind == TrackRow::Kind::Lane) {
        LaneOwner laneOwner = LaneOwner::ofTrack(row.track);
        ctx.state().songTarget = SongTarget::Automation;
        AutomationEditor::editLane(ctx, laneOwner, row.lane);
        if (button == GLFW_MOUSE_BUTTON_RIGHT) {
            AutomationEditor::appendLaneMenu(menus::open(), ctx, laneOwner, row.lane, owner.lanesView()->snapStep());
        } else if (button == GLFW_MOUSE_BUTTON_LEFT && hit.part == Part::LaneModulator) {
            deviceActions::showModulator(ctx, ModulatorId(hit.modulator));
        } else if (button == GLFW_MOUSE_BUTTON_LEFT && hit.part == Part::LaneMute) {
            TesseraModule* m = ctx.module();
            if (const AutomationEnvelope* l = findLane(m->song(), laneOwner, row.lane)) {
                AutomationEnvelope next = *l;
                next.mute = !next.mute;
                m->perform(replaceLane(m->song(), laneOwner, next, next.mute ? "Mute lane" : "Unmute lane"));
            }
        }
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT && (hit.part == Part::Level || hit.part == Part::Pan)) {
        // The level bar's and pan knob's own menu (§7.3).
        rack::ui::Menu* menu = menus::open();
        EditorContext* c = &ctx;
        TrackId id = row.track;
        bool pan = hit.part == Part::Pan;
        menu->addChild(menus::item(icons::kAutomation, "Automate in the timeline", "",
                                   [c, id, pan] { trackActions::automateMix(*c, id, pan); }));
        menu->addChild(menus::item(pan ? "Centre" : "Reset to 0 dB", "double-click", [c, id, pan] {
            TesseraModule* m = c->module();
            if (const Track* t = m->song().findTrack(id)) {
                Channel ch = t->channel;
                (pan ? ch.pan : ch.volumeDb) = 0;
                m->perform(setChannel(m->song(), id, ch, pan ? "Pan centre" : "Volume 0 dB"));
            }
        }));
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        rack::ui::Menu* menu = menus::open();
        int index = hit.row;
        if (row.kind == TrackRow::Kind::Group) {
            trackActions::appendGroupMenu(menu, ctx, row.group, [this, index] { startRename(index); });
        } else {
            const std::vector<TrackId>& sel = ctx.state().selectedTracks;
            if (std::find(sel.begin(), sel.end(), row.track) == sel.end())
                trackActions::click(ctx, row.track, false, false);
            trackActions::appendTrackMenu(menu, ctx, row.track, [this, index] { startRename(index); });
        }
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    switch (hit.part) {
    case Part::From: {
        // The menu that sets it: the track's Input, then who sends to it.
        TesseraModule* m = ctx.module();
        const Track* t = m->song().findTrack(row.track);
        if (!t)
            break;
        rack::ui::Menu* menu = menus::open();
        bool listens = t->listen == ListenSource::TrackAfter || t->listen == ListenSource::TrackBefore;
        if (listens || sendersTo(m->song(), t->id).empty())
            trackActions::appendInputItems(menu, ctx, t->id);
        if (!sendersTo(m->song(), t->id).empty()) {
            if (listens)
                menu->addChild(menus::separator());
            sendActions::appendReceivedItems(menu, ctx, t->id);
        }
        break;
    }
    case Part::Fold: {
        std::set<uint64_t>& folded = ctx.state().foldedGroups;
        if (!folded.erase(row.group.value))
            folded.insert(row.group.value);
        break;
    }
    case Part::Arm:
        trackActions::toggleArm(ctx, row.track, mods.ctrl);
        break;
    case Part::Mute:
        trackActions::toggleMute(ctx, row.track);
        break;
    case Part::Solo:
        trackActions::toggleSolo(ctx, row.track, !mods.shift);
        break;
    case Part::Output:
        ctx.toast(audioActions::addOutputFor(ctx.module(), row.track));
        break;
    default:
        break;
    }
}

void TrackHeaders::doubleClick(Vec pos, Modifiers mods) {
    Hit hit = hitTest(pos);
    if (hit.part == Part::WidthEdge) {
        ctx.view().headerWidth =
            ctx.surface == Surface::Panel ? ViewState::compact().headerWidth : ViewState().headerWidth;
        return;
    }
    if (hit.part == Part::MasterLevel) {
        TesseraModule* m = ctx.module();
        if (m->song().master.volumeDb != 0)
            m->perform(setMasterVolume(m->song(), 0));
        return;
    }
    if (hit.part == Part::Empty) {
        // Double-click in the empty space below the tracks adds an instrument track.
        trackActions::add(ctx, TrackType::Instrument);
        return;
    }
    if (hit.row < 0)
        return;
    const TrackRow& row = owner.rows[size_t(hit.row)];
    if (row.kind == TrackRow::Kind::Mix && (hit.part == Part::Name || hit.part == Part::Body)) {
        startMixRename(hit.row);
        return;
    }
    if (row.kind == TrackRow::Kind::Mix && (hit.part == Part::MixLevel || hit.part == Part::MixPan)) {
        Channel value = mixValue(row);
        bool pan = hit.part == Part::MixPan;
        (pan ? value.pan : value.volumeDb) = 0;
        if (value != mixValue(row))
            commitMix(row, value, pan ? "Pan centre" : row.mix == TrackRow::Mix::Part ? "Volume 0 dB" : "Send 0 dB");
        return;
    }
    if (row.isLane())
        return;
    if (hit.part == Part::Edge) {
        // Double-clicking the bottom edge toggles between compact and expanded.
        ctx.state().trackHeights[row.track.value] =
            ctx.state().trackHeight(row.track) > kCompactHeight ? kCompactHeight : kExpandedHeight;
        return;
    }
    if (hit.part == Part::Level || hit.part == Part::Pan) {
        TesseraModule* m = ctx.module();
        if (const Track* t = m->song().findTrack(row.track)) {
            Channel ch = t->channel;
            if (hit.part == Part::Level)
                ch.volumeDb = 0;
            else
                ch.pan = 0;
            m->perform(setChannel(m->song(), t->id, ch, hit.part == Part::Level ? "Volume 0 dB" : "Pan centre"));
        }
        return;
    }
    if (hit.part == Part::Name || hit.part == Part::Body)
        startRename(hit.row);
}

void TrackHeaders::startRename(int row) {
    if (row < 0 || row >= int(owner.rows.size()))
        return;
    const TrackRow r = owner.rows[size_t(row)];
    const Song& song = ctx.module()->song();
    std::string current;
    if (r.kind == TrackRow::Kind::Group) {
        const TrackGroup* g = song.findGroup(r.group);
        current = g ? g->name : "";
    } else {
        const Track* t = song.findTrack(r.track);
        current = t ? t->name : "";
    }
    EditorContext* c = &ctx;
    auto* field = new InlineTextField(current, [c, r](const std::string& name) {
        if (r.kind == TrackRow::Kind::Group)
            trackActions::renameGroup(*c, r.group, name);
        else
            trackActions::rename(*c, r.track, name);
    });
    field->box = nameRect(row);
    addChild(field);
    field->focus();
}

CursorShape TrackHeaders::hoverCursor(Vec pos, Modifiers mods) {
    hover = hitTest(pos);
    if (hover.row != tipHit.row || hover.part != tipHit.part || hover.button != tipHit.button) {
        tipHit = hover;
        tip.leave();
        std::string text = tipFor(hover);
        if (!text.empty()) {
            tip.setText(text);
            tip.enter();
        }
    }
    if (hover.part == Part::AddRow || hover.part == Part::AddLane || hover.part == Part::Output ||
        hover.part == Part::MixFold || hover.part == Part::MixMute || hover.part == Part::MixSolo ||
        hover.part == Part::From)
        return CursorShape::Hand;
    if (hover.part == Part::Level || hover.part == Part::MasterLevel || hover.part == Part::MixLevel ||
        hover.part == Part::WidthEdge)
        return CursorShape::ResizeH;
    if (hover.part == Part::Pan || hover.part == Part::MixPan)
        return CursorShape::ResizeV;
    return hover.part == Part::Edge ? CursorShape::ResizeV : CursorShape::Arrow;
}

std::string TrackHeaders::tipFor(const Hit& hit) {
    if (hit.part == Part::AddRow || hit.part == Part::AddLane) {
        std::vector<AddButton> adds = hit.part == Part::AddRow ? trackButtons() : laneButtons(hit.row, 0, 20);
        return hit.button >= 0 && hit.button < int(adds.size()) ? adds[size_t(hit.button)].tooltip
               : hit.part == Part::AddLane                      ? "Add an automation lane"
                                                                : "";
    }
    if (hit.part == Part::WidthEdge)
        return "Drag to make the track headers wider or narrower; double-click for the usual width";
    if (hit.part == Part::MasterLevel && ctx.module())
        return "Master " + audioDraw::dbText(ctx.module()->song().master.volumeDb) +
               ". Drag sideways; double-click: 0 dB; right-click to automate";
    if (hit.part == Part::Master)
        return "Master: every track that makes sound, on its way to MAIN. Click to open the mixer";
    if (hit.row >= 0 && hit.row < int(owner.rows.size()) &&
        owner.rows[size_t(hit.row)].kind == TrackRow::Kind::Master && hit.part == Part::Automation)
        return "The Master's lanes: Volume and Tempo. Right-click its level bar to add one";
    if (hit.row >= 0 && hit.row < int(owner.rows.size()) &&
        (hit.part == Part::MixFold || owner.rows[size_t(hit.row)].kind == TrackRow::Kind::Mix))
        return mixTip(owner.rows[size_t(hit.row)], hit.part);
    if (hit.row < 0 || hit.row >= int(owner.rows.size()) || owner.rows[size_t(hit.row)].kind != TrackRow::Kind::Track)
        return "";
    const Track* t = ctx.module() ? ctx.module()->song().findTrack(owner.rows[size_t(hit.row)].track) : nullptr;
    if (!t)
        return "";
    switch (hit.part) {
    case Part::From: {
        std::optional<NVGcolor> color;
        bool listens = t->listen == ListenSource::TrackAfter || t->listen == ListenSource::TrackBefore;
        return std::string(listens ? "Plays another track's notes besides its clips"
                                   : "Gets sound sent from other tracks") +
               ": " + fromWords(*t, color) + ". Click to change";
    }
    case Part::Arm:
        return t->armed ? "Armed: records when the transport records. Click to disarm" : "Arm for recording";
    case Part::Automation:
        return t->automation.empty() ? "Automation lanes: add one to draw CV or turn a knob"
                                     : "Automation lanes (" + std::to_string(t->automation.size()) + ")";
    case Part::Output:
        return t->type == TrackType::Drum ? "Nothing plays this track. Click to add a Drum Out for it beside Roll"
                                          : "Nothing plays this track. Click to add a Track Out for it beside Roll";
    case Part::Level:
        return "Volume " + audioDraw::dbText(t->channel.volumeDb) + ". Drag sideways; double-click: 0 dB";
    case Part::Pan:
        return "Pan. Drag; double-click: centre";
    case Part::Mute:
        return withShortcut("Mute", Action::MuteTracks);
    case Part::Solo:
        return withShortcut("Solo (Shift+click: only this track)", Action::SoloTracks);
    default:
        return "";
    }
}

void TrackHeaders::step() {
    InteractiveView::step();
    tip.step();
}

void TrackHeaders::onLeave(const LeaveEvent& e) {
    hover = Hit();
    tipHit = Hit();
    tip.leave();
    InteractiveView::onLeave(e);
}

void TrackHeaders::wheel(Vec pos, Vec delta, Modifiers mods) {
    Hit hit = hitTest(pos);
    if (hit.part == Part::MasterLevel && delta.y != 0) {
        TesseraModule* m = ctx.module();
        float v = m->song().master.volumeDb;
        float step = (mods.shift ? 0.1f : 0.5f) * (delta.y > 0 ? 1.f : -1.f);
        v = v <= kSilentDb ? (delta.y > 0 ? -60.f : kSilentDb) : std::clamp(v + step, kSilentDb, kMaxFaderDb);
        if (v != m->song().master.volumeDb)
            m->perform(setMasterVolume(m->song(), v));
        return;
    }
    if (hit.part == Part::Level && delta.y != 0) {
        TesseraModule* m = ctx.module();
        if (const Track* t = m->song().findTrack(owner.rows[size_t(hit.row)].track)) {
            Channel ch = t->channel;
            float step = (mods.shift ? 0.1f : 0.5f) * (delta.y > 0 ? 1.f : -1.f);
            ch.volumeDb = ch.volumeDb <= kSilentDb ? (delta.y > 0 ? -60.f : kSilentDb)
                                                   : std::clamp(ch.volumeDb + step, kSilentDb, kMaxFaderDb);
            m->perform(setChannel(m->song(), t->id, ch, "Volume " + audioDraw::dbText(ch.volumeDb)));
        }
        return;
    }
    ctx.touchNavigation();
    if (mods.alt) {
        owner.zoomTracksAt(pos.y, wheelZoomFactor(delta.y));
        return;
    }
    owner.tracks.scrollByPx(-delta.y);
    ctx.state().trackScroll = owner.tracks.scroll();
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void TrackHeaders::drawView(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);

    if (!ctx.module())
        return;
    nvgSave(vg);
    nvgScissor(vg, 0, 0, box.size.x, box.size.y);
    for (size_t i = 0; i < owner.rows.size() && i < owner.tracks.heights().size(); i++) {
        float top = float(owner.tracks.trackTop(int(i)));
        float h = float(owner.tracks.trackHeight(int(i)));
        if (top > box.size.y || top + h < 0)
            continue;
        switch (owner.rows[i].kind) {
        case TrackRow::Kind::Group:
            drawGroupRow(vg, int(i), top, h);
            break;
        case TrackRow::Kind::Lane:
            drawLaneRow(vg, int(i), top, h);
            break;
        case TrackRow::Kind::AddLane:
            drawAddLaneRow(vg, int(i), top, h);
            break;
        case TrackRow::Kind::Mix:
            drawMixRow(vg, int(i), top, h);
            break;
        case TrackRow::Kind::Master:
            drawMasterRow(vg);
            break;
        default:
            drawTrackRow(vg, int(i), top, h);
            break;
        }
    }
    drawAddRow(vg);
    nvgRestore(vg);

    nvgBeginPath(vg);
    nvgRect(vg, box.size.x - 1, 0, 1, box.size.y);
    nvgFillColor(vg, c.line1);
    nvgFill(vg);
}

void TrackHeaders::drawAddRow(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    Rect r = addRowRect();
    if (r.pos.y > box.size.y || int(ctx.module()->song().tracks.size()) >= kMaxTracks)
        return;
    bool hovered = hover.part == Part::AddRow && !hasGesture();
    if (hovered && hover.button < 0)
        draw::roundedRect(vg, r, theme::metrics::kRadiusControl, c.bg2);
    std::vector<AddButton> buttons = trackButtons();
    draw::linePaths(vg, icons::kAdd, Rect(r.pos.x + 6, r.getCenter().y - 6, 12, 12), hovered ? c.text1 : c.text2);
    drawAddButtons(vg, buttons, hovered ? hover.button : -1);
    float x = (buttons.empty() ? r.pos.x + 22 : buttons.back().box.getRight()) + 6;
    draw::TextStyle text = addText(hovered && hover.button < 0 ? c.text0 : c.text2);
    if (r.getRight() - x > 20)
        draw::text(vg, text, x, r.getCenter().y, draw::ellipsize(vg, text, "Add a track", r.getRight() - x - 4));
}

void TrackHeaders::drawAddButtons(NVGcontext* vg, const std::vector<AddButton>& buttons, int hot) {
    const theme::Palette& c = theme::colors();
    for (size_t i = 0; i < buttons.size(); i++) {
        const AddButton& b = buttons[i];
        bool on = int(i) == hot;
        if (on)
            draw::roundedRect(vg, b.box, theme::metrics::kRadiusItem, c.bg2);
        float cy = b.box.getCenter().y;
        if (!b.ring) {
            draw::linePaths(vg, b.paths, Rect(b.box.getCenter().x - 7, cy - 7, 14, 14), on ? c.text0 : c.text1);
            continue;
        }
        float cx = b.text.empty() ? b.box.getCenter().x : b.box.pos.x + 5 + kAddRing / 2;
        draw::valueRing(vg, Vec(cx, cy), kAddRing, b.value, c.line2, on ? c.text0 : c.text1);
        draw::text(vg, addText(on ? c.text0 : c.text1), cx + kAddRing / 2 + 4, cy, b.text);
    }
}

void TrackHeaders::drawMasterRow(NVGcontext* vg) {
    Rect r = masterRowRect();
    if (r.size.x <= 0 || r.pos.y > box.size.y || r.getBottom() < 0)
        return;
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    const MasterChannel& master = m->song().master;
    bool onRow = hover.row >= 0 && hover.row < int(owner.rows.size()) &&
                 owner.rows[size_t(hover.row)].kind == TrackRow::Kind::Master;
    bool hovered = onRow && !hasGesture();
    draw::roundedRect(vg, r, theme::metrics::kRadiusControl, hovered ? c.bg2 : theme::recessed(c, c.bg1, 0.4f));
    draw::TextStyle name{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text1, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, name, r.pos.x + 6, r.getCenter().y, "Master");
    Rect lanes = masterLanesRect();
    bool lanesOpen = ctx.state().openAutomation.count(master.id.value) > 0;
    bool lanesHover = hovered && hover.part == Part::Automation;
    if (lanesHover)
        draw::roundedRect(vg, lanes, 3, c.line0);
    NVGcolor arrow = lanesHover ? c.text0 : !master.automation.empty() ? c.text1 : nvgTransRGBAf(c.text2, 0.55f);
    drawFoldArrow(vg, lanes.getCenter().x - (lanesOpen ? 3 : 2), lanes.getCenter().y, !lanesOpen, arrow);
    Rect hit = masterLevelRect();
    float volume = master.volumeDb, automated, held;
    if (m->audioPlayer().masterAutomated(automated))
        volume = automated;
    if (m->audioPlayer().held(master.id.value, false, held))
        volume = gainToDb(held);
    Rect bar(hit.pos.x, hit.getCenter().y - kLevelBarH / 2, hit.size.x, kLevelBarH);
    float level = std::max(m->audioPlayer().masterLevel(0), m->audioPlayer().masterLevel(1));
    drawLevelBar(vg, bar, level, volume, nvgTransRGBAf(c.text1, 0.35f), c.text1);
    for (const AutomationEnvelope& l : master.automation)
        if (l.drive == LaneDrive::Volume && !l.mute)
            draw::roundedRectStroke(vg, bar.grow(Vec(2, 3)), 3, theme::track(l.color ? l.color : theme::kMasterColor),
                                    1.f);
    draw::TextStyle mono{theme::fonts::mono(), theme::metrics::kTextRuler, c.text1, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    draw::text(vg, mono, r.getRight() - 6, r.getCenter().y, audioDraw::dbText(volume));
}

void TrackHeaders::drawGroupRow(NVGcontext* vg, int index, float top, float h) {
    const theme::Palette& c = theme::colors();
    const TrackRow& row = owner.rows[size_t(index)];
    const TrackGroup* g = ctx.module()->song().findGroup(row.group);
    if (!g)
        return;
    bool folded = ctx.state().foldedGroups.count(g->id.value) > 0;
    bool hovered = hover.row == index && !hasGesture();
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, hovered ? c.bg2 : nvgLerpRGBA(c.bg1, c.bg0, 0.5f));
    nvgFill(vg);

    float y = top + h / 2;
    drawFoldArrow(vg, 8, y, folded, hovered && hover.part == Part::Fold ? c.text0 : c.text1);
    draw::roundedRect(vg, Rect(kFoldZone, y - 5, 8, 10), 2, theme::track(g->color));
    draw::TextStyle name{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.text0, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::TextStyle count{theme::fonts::ui(), theme::metrics::kTextRuler, c.text2, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
    std::string tracks = std::to_string(g->tracks.size()) + (g->tracks.size() == 1 ? " track" : " tracks");
    float countWidth = draw::textWidth(vg, count, tracks);
    draw::text(vg, count, box.size.x - kPad, y, tracks);
    float x = kFoldZone + 14;
    draw::text(vg, name, x, y, draw::ellipsize(vg, name, g->name, box.size.x - kPad - countWidth - 8 - x));

    nvgBeginPath(vg);
    nvgRect(vg, 0, top + h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

void drawLaneRecordMark(NVGcontext* vg, rack::math::Vec at, LaneRecordState state) {
    const theme::Palette& c = theme::colors();
    switch (state) {
    case LaneRecordState::Records:
        nvgBeginPath(vg);
        nvgCircle(vg, at.x, at.y, 3.5f);
        nvgFillColor(vg, c.record);
        nvgFill(vg);
        return;
    case LaneRecordState::Missing: {
        draw::TextStyle bang{theme::fonts::uiStrong(), theme::metrics::kTextUi, c.queue,
                             NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
        draw::text(vg, bang, at.x, at.y, "!");
        return;
    }
    case LaneRecordState::Kept:
        nvgBeginPath(vg);
        nvgCircle(vg, at.x, at.y, 3.5f);
        nvgMoveTo(vg, at.x - 2.5f, at.y + 2.5f);
        nvgLineTo(vg, at.x + 2.5f, at.y - 2.5f);
        nvgStrokeColor(vg, c.text2);
        nvgStrokeWidth(vg, 1);
        nvgStroke(vg);
        return;
    case LaneRecordState::Off:
        return;
    }
}

void TrackHeaders::drawLaneRow(NVGcontext* vg, int index, float top, float h) {
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    const TrackRow& row = owner.rows[size_t(index)];
    const Track* track = m->song().findTrack(row.track);
    const AutomationEnvelope* lane = findLane(m->song(), LaneOwner::ofTrack(row.track), row.lane);
    if (!lane || (!track && row.track != m->song().master.id))
        return;
    laneChips.erase(
        std::remove_if(laneChips.begin(), laneChips.end(), [index](const LaneChip& chip) { return chip.row == index; }),
        laneChips.end());
    bool hovered = hover.row == index && !hasGesture();
    // Lanes of a part or a send sit one step in, under the row they move.
    float indent = indentOf(row) + kIndent + float(std::max(0, row.depth - 1)) * kMixIndent;
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, nvgLerpRGBA(c.bg1, c.bg0, hovered ? 0.3f : 0.5f));
    nvgFill(vg);
    NVGcolor color = theme::track(lane->color ? lane->color : track ? track->color : theme::kMasterColor);
    nvgBeginPath(vg);
    nvgRect(vg, indent, top + 2, 2, h - 4);
    nvgFillColor(vg, lane->mute ? c.text2 : color);
    nvgFill(vg);

    float y = lineY(top, h);
    Rect mute = soloRect(top, h);
    drawSmallButton(vg, mute, "M", lane->mute, hovered && hover.part == Part::LaneMute, c.queue);
    // Whether the lane records: the track arm is the switch, this only says what will happen.
    Rect arm = muteRect(top, h);
    std::string missing;
    LaneRecordState state = laneRecordState(
        m->song(), LaneOwner::ofTrack(row.track), *lane, m->autoRecInputs(),
        [](const ParamTarget& t) { return APP->engine->getModule(t.moduleId) != nullptr; }, &missing);
    drawLaneRecordMark(vg, arm.getCenter(), state);
    draw::TextStyle name{theme::fonts::uiStrong(), theme::metrics::kTextUi, lane->mute ? c.text2 : c.text1,
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    float x = indent + 8;
    draw::text(vg, name, x, y, draw::ellipsize(vg, name, lane->name, arm.pos.x - x - 6));
    std::vector<ModulatorId> modulators;
    if (h >= 34) {
        // The output it drives and the value now, in volts; for a knob lane, the knob's value.
        double now = m->playheadTicks();
        draw::TextStyle detail{theme::fonts::mono(), theme::metrics::kTextRuler, c.text2,
                               NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        std::string text;
        if (lane->paramTarget.valid()) {
            const devices::ParamInfo* info = deviceActions::infoOf(m->song(), lane->paramTarget);
            if (info) {
                text = "knob  ·  " + devices::format(*info, evaluate(*lane, now));
            } else {
                text = "Target missing";
                detail.color = c.record;
            }
        } else if (lane->drive == LaneDrive::Tempo) {
            double knob = double(m->params[TesseraModule::BPM_PARAM].getValue());
            char bpm[48];
            snprintf(bpm, sizeof(bpm), "tempo  ·  %.1f BPM",
                     std::clamp(knob + tempoShift(*lane, evaluate(*lane, now)), kMinTempo, kMaxTempo));
            text = bpm;
        } else if (std::string mix = audioDraw::mixLaneText(*lane, evaluate(*lane, now)); !mix.empty()) {
            text = laneOutputLabel(*lane) + "  ·  " + mix;
        } else {
            // With modulators on its channel, the value is the channel's: the lane's points and what they add.
            modulators = laneModulators(m->song(), row.track, lane->outputIndex);
            float value = evaluate(*lane, now);
            if (!modulators.empty()) {
                float base = lane->points.empty() ? 0.f : value;
                value = std::clamp(base + render::modulationAt(m->song(), row.track, lane->outputIndex,
                                                               {Tick(std::isfinite(now) ? now : 0)})[0],
                                   0.f, 1.f);
            }
            char volts[48];
            snprintf(volts, sizeof(volts), "  ·  %.2f V", double(toVolts(*lane, value)));
            text = laneOutputLabel(*lane) + volts;
            std::string source = laneSourceLabel(*lane);
            if (!source.empty())
                text += "  ·  " + source;
        }
        if (state == LaneRecordState::Kept)
            text += "  ·  kept";
        if (state == LaneRecordState::Missing) {
            text = missing;
            detail.color = c.queue;
        }
        float detailY = top + kRowTopPad + kButtonH + 12;
        if (modulators.empty()) {
            draw::text(vg, detail, x, detailY, draw::ellipsize(vg, detail, text, box.size.x - x - 6));
        } else {
            // The modulators first, as chips that open their settings, then the output and value.
            float cx = x;
            draw::TextStyle chipText{theme::fonts::ui(), theme::metrics::kTextRuler, c.text0,
                                     NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
            for (ModulatorId id : modulators) {
                const Modulator* mod = findModulator(m->song(), id);
                if (!mod)
                    continue;
                std::string label = "~ " + mod->name;
                float w = draw::textWidth(vg, chipText, label) + 10;
                if (cx + w > box.size.x - 6)
                    break;
                Rect chip(cx, detailY - 7, w, 14);
                bool hot = hovered && hover.part == Part::LaneModulator && hover.modulator == id.value;
                draw::roundedRect(vg, chip, 3, nvgTransRGBAf(color, hot ? 0.38f : 0.2f));
                draw::text(vg, chipText, cx + 5, detailY, label);
                laneChips.push_back({index, chip, id.value});
                cx += w + 4;
            }
            draw::text(vg, detail, cx + 2, detailY, draw::ellipsize(vg, detail, text, box.size.x - cx - 8));
        }
    }
    if (h >= 50 && !lane->paramTarget.valid()) {
        // What it is mapped to, or that it is waiting for a knob.
        std::string mapped;
        if (m->learningLane() == lane->id)
            mapped = "Move a MIDI control or touch a knob…";
        else if (!lane->targets.empty())
            mapped = "→ " + TesseraModule::targetName(lane->targets.front()) +
                     (lane->targets.size() > 1 ? "  +" + std::to_string(lane->targets.size() - 1) : "");
        draw::TextStyle map{theme::fonts::ui(), theme::metrics::kTextRuler,
                            m->learningLane() == lane->id ? c.accent : color, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        draw::text(vg, map, x, top + kRowTopPad + kButtonH + 26, draw::ellipsize(vg, map, mapped, box.size.x - x - 6));
    }
    nvgBeginPath(vg);
    nvgRect(vg, 0, top + h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

void TrackHeaders::drawAddLaneRow(NVGcontext* vg, int index, float top, float h) {
    const theme::Palette& c = theme::colors();
    bool hovered = hover.row == index && !hasGesture();
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, nvgLerpRGBA(c.bg1, c.bg0, 0.5f));
    nvgFill(vg);
    drawAddButtons(vg, laneButtons(index, top, h), hovered ? hover.button : -1);
    nvgBeginPath(vg);
    nvgRect(vg, 0, top + h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

void TrackHeaders::drawTrackRow(NVGcontext* vg, int index, float top, float h) {
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    const TrackRow& row = owner.rows[size_t(index)];
    const Track* track = song.findTrack(row.track);
    if (!track)
        return;
    const Track& t = *track;
    const std::vector<TrackId>& sel = ctx.state().selectedTracks;
    bool selected = std::find(sel.begin(), sel.end(), t.id) != sel.end() || ctx.state().selectedTrack == t.id;
    bool focus = ctx.state().selectedTrack == t.id;
    bool hovered = hover.row == index && !hasGesture();
    NVGcolor color = theme::track(t.color);
    float indent = indentOf(row);

    NVGcolor bg = selected ? c.bg2 : hovered ? nvgLerpRGBA(c.bg1, c.bg2, 0.5f) : c.bg1;
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, bg);
    nvgFill(vg);

    // The colour tile carries the track number, so the name gets the rest of the row.
    float tileW = compact() ? kTileWidthCompact : kTileWidth;
    bool audible = song.isAudible(t);
    nvgBeginPath(vg);
    nvgRect(vg, indent, top, tileW, h - 1);
    nvgFillColor(vg, audible ? color : nvgTransRGBAf(color, 0.35f));
    nvgFill(vg);
    float y = lineY(top, h);
    draw::TextStyle number{theme::fonts::uiStrong(), theme::metrics::kTextRuler,
                           audible ? c.onTile : nvgTransRGBAf(c.text1, 0.8f), NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE};
    draw::text(vg, number, indent + tileW / 2, y + 0.5f, std::to_string(song.trackIndex(t.id) + 1));
    Rect mixFold = trackMixFold(index, top, h);
    if (mixFold.size.x > 0)
        drawMixFold(vg, mixFold, ctx.state().openMix.count({t.id.value, 0}) > 0, mixDots(row),
                    hovered && hover.part == Part::MixFold);
    if (t.type == TrackType::Drum)
        drawDrumMark(vg, nameRect(index).pos.x - kDrumMarkWidth, y, c.text2);

    if (missingOutput(t))
        drawMissingOutput(vg, outputRect(top, h), hovered && hover.part == Part::Output, c.queue);

    // Arm is always there but small and dim until it is on.
    Rect arm = armRect(top, h);
    bool armHover = hovered && hover.part == Part::Arm;
    if (armHover)
        draw::roundedRect(vg, arm, 3, c.line0);
    nvgBeginPath(vg);
    nvgCircle(vg, arm.getCenter().x, arm.getCenter().y, compact() ? 3 : 3.5f);
    if (t.armed) {
        nvgFillColor(vg, c.record);
        nvgFill(vg);
    } else {
        nvgStrokeColor(vg, armHover ? c.record : nvgTransRGBAf(c.text2, 0.7f));
        nvgStrokeWidth(vg, 1.2f);
        nvgStroke(vg);
    }

    drawLevelLine(vg, t, index, top, h);
    drawSmallButton(vg, muteRect(top, h), "M", t.mute, hovered && hover.part == Part::Mute, c.queue);
    drawSmallButton(vg, soloRect(top, h), "S", t.solo, hovered && hover.part == Part::Solo, c.select);

    draw::TextStyle name{theme::fonts::uiStrong(), theme::metrics::kTextUi, focus ? c.text0 : c.text1,
                         NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    Rect nameBox = nameRect(index);
    float nameW = nameBox.size.x;
    Rect from = fromRect(index, top, h, &nameW);
    draw::text(vg, name, nameBox.pos.x, y, draw::ellipsize(vg, name, t.name, nameW));
    if (from.size.x > 0) {
        std::optional<NVGcolor> source;
        std::string words = fromWords(t, source);
        bool hot = hovered && hover.part == Part::From;
        draw::TextStyle arrowStyle{theme::fonts::uiStrong(), theme::metrics::kTextRuler, source ? *source : c.text2,
                                   NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        draw::TextStyle wordStyle{theme::fonts::ui(), theme::metrics::kTextRuler, hot ? c.text0 : c.text2,
                                  NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
        const char* arrow = "\xE2\x86\x90";
        float aw = draw::textWidth(vg, arrowStyle, arrow) + 3;
        float cy = from.getCenter().y;
        draw::text(vg, arrowStyle, from.pos.x, cy, arrow);
        draw::text(vg, wordStyle, from.pos.x + aw, cy, draw::ellipsize(vg, wordStyle, words, from.size.x - aw));
    }

    nvgBeginPath(vg);
    nvgRect(vg, 0, top + h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

// ---- Mix rows -----------------------------------------------------------------------------------------------

void TrackHeaders::sendOf(const TrackRow& row, TrackId& from, TrackId& to) {
    bool receive = row.mix == TrackRow::Mix::Receive;
    from = receive ? row.other : row.track;
    to = receive ? row.track : row.other;
}

std::vector<TrackId> TrackHeaders::mixDots(const TrackRow& row) {
    if (!ctx.module())
        return {};
    if (row.kind == TrackRow::Kind::Track)
        return mixChildren(ctx.module()->song(), owner.mix, row.track);
    if (row.kind == TrackRow::Kind::Mix && row.mix == TrackRow::Mix::Part)
        return mixChildren(ctx.module()->song(), owner.mix, row.track, row.from);
    return {};
}

/// How wide a mix fold is for `count` hidden rows: the arrow, then its dots three to a line, so even a big kit's
/// fold leaves the name its room.
static float mixFoldWidth(size_t count) { return kMixArrow + float(std::min<size_t>(count, 3)) * kMixDot + 2; }

Rect TrackHeaders::trackMixFold(int row, float top, float h) {
    const TrackRow& r = owner.rows[size_t(row)];
    if (r.kind != TrackRow::Kind::Track)
        return Rect();
    // Always there, as "+ Add automation lane" is under it even when nothing else is (§201).
    std::vector<TrackId> dots = mixDots(r);
    float x = indentOf(r) + (compact() ? kTileWidthCompact : kTileWidth) + 4;
    return Rect(x, lineY(top, h) - 8, mixFoldWidth(dots.size()), 16);
}

TrackHeaders::MixGeometry TrackHeaders::mixGeometry(int index, float top, float h) {
    const TrackRow& r = owner.rows[size_t(index)];
    MixGeometry g;
    float cy = top + h / 2;
    float x = indentOf(r) + (compact() ? kTileWidthCompact : kTileWidth) + 4 + float(r.depth - 1) * kMixIndent;
    bool part = r.mix == TrackRow::Mix::Part;
    std::vector<TrackId> dots = part ? mixDots(r) : std::vector<TrackId>();
    if (!dots.empty())
        g.fold = Rect(x, cy - 8, mixFoldWidth(dots.size()), 16);
    // The rows right under a track keep their names in line: room for the widest fold among its parts.
    float reserve = kMixArrow;
    if (r.depth == 1) {
        auto parts = owner.mix.parts.find(r.track.value);
        if (parts != owner.mix.parts.end())
            for (SendFrom p : parts->second) {
                size_t n = mixChildren(ctx.module()->song(), owner.mix, r.track, p).size();
                if (n > 0)
                    reserve = std::max(reserve, mixFoldWidth(n) + 2);
            }
    }
    float nameX = x + reserve;
    float right = box.size.x - (compact() ? kPad / 2 : kPad);
    if (part && r.from.kind != SendFrom::Kind::Lane) {
        g.solo = soloRect(top, h);
        g.mute = muteRect(top, h);
        right = g.mute.pos.x - 6;
    }
    // The level comes first: in a narrow column (the in-panel editor) the pan goes, then the name shortens, before
    // the level gets too short to drag. The pan stays in the mixer.
    if (part && right - kPanSize - 4 - nameX >= kMixMinName + 6 + kMixMinLevel) {
        g.pan = Rect(right - kPanSize, cy - kPanSize / 2, kPanSize, kPanSize);
        right = g.pan.pos.x - 4;
    }
    float room = right - nameX;
    float nameW = std::clamp(room * (part ? 0.42f : 0.58f), kMixMinName, part ? 110.f : 150.f);
    nameW = std::max(std::min(nameW, room - 6 - kMixMinLevel), std::min(kMixMinName, room));
    g.name = Rect(nameX, cy - 8, std::max(0.f, nameW), 16);
    float levelX = nameX + nameW + 6;
    bool dbRoom = right - levelX >= kDbTextWidth + 40;
    float levelRight = dbRoom ? right - kDbTextWidth : right;
    if (levelRight - levelX >= 24)
        g.level = Rect(levelX, cy - kLevelHitH / 2, levelRight - levelX, kLevelHitH);
    if (dbRoom)
        g.dbRight = right;
    return g;
}

Channel TrackHeaders::mixValue(const TrackRow& row) {
    if (mixHold && sameMixRow(mixHold->row, row))
        return mixHold->value;
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    if (row.mix != TrackRow::Mix::Part) {
        TrackId from, to;
        sendOf(row, from, to);
        const Track* sender = song.findTrack(from);
        if (!sender)
            return {kSilentDb, 0};
        for (size_t k = 0; k < sender->sends.size(); k++)
            if (sender->sends[k].to == to && sender->sends[k].from == row.from) {
                // A Send lane playing moves the send with it, as in the mixer.
                float db;
                if (m->audioPlayer().sendAutomated(m->soundIndex(from), int(k), db))
                    return {db, 0};
                return {sender->sends[k].db, 0};
            }
        return {kSilentDb, 0};
    }
    // A lane on the part's level or pan, while it plays.
    float autoDb = NAN, autoPan = NAN;
    if (m->outputBus())
        m->outputBus()->partLevels().get(m->busSlotOf(row.track), row.from.key(), autoDb, autoPan);
    auto automated = [&](Channel c) {
        if (!std::isnan(autoDb))
            c.volumeDb = autoDb;
        if (!std::isnan(autoPan))
            c.pan = autoPan;
        return c;
    };
    if (row.from.kind == SendFrom::Kind::Lane) {
        const Track* t = song.findTrack(row.track);
        return automated(t && row.from.lane >= 0 && row.from.lane < kDrumInputs ? t->drumInputs[size_t(row.from.lane)]
                                                                                : Channel());
    }
    SourceLevel level =
        sources::inputLevel(ctx, row.track, row.from.kind == SendFrom::Kind::Input ? row.from.module : -1);
    return automated({level.db, level.pan});
}

std::string TrackHeaders::mixName(const TrackRow& row) {
    const Song& song = ctx.module()->song();
    if (row.mix == TrackRow::Mix::Part) {
        const Track* t = song.findTrack(row.track);
        return t ? sendActions::partName(*ctx.module(), *t, row.from) : std::string();
    }
    const Track* other = song.findTrack(row.other);
    if (!other)
        return "";
    if (row.mix == TrackRow::Mix::Send)
        return "\xE2\x86\x92 " + other->name;
    return "\xE2\x86\x90 " + sendActions::senderName(*ctx.module(), *other, row.from);
}

TrackId TrackHeaders::mixColorTrack(const TrackRow& row) {
    return row.mix == TrackRow::Mix::Part ? row.track : row.other;
}

void TrackHeaders::toggleMix(TrackId track, SendFrom part) {
    std::set<std::pair<uint64_t, uint64_t>>& open = ctx.state().openMix;
    std::pair<uint64_t, uint64_t> key{track.value, part.key()};
    if (!open.erase(key))
        open.insert(key);
}

void TrackHeaders::commitMix(const TrackRow& row, Channel value, const std::string& name) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    if (row.mix != TrackRow::Mix::Part) {
        TrackId from, to;
        sendOf(row, from, to);
        if (const Send* send = findSend(song, from, to, row.from)) {
            Send next = *send;
            next.db = value.volumeDb;
            m->perform(setSend(song, from, next, name));
        }
        return;
    }
    if (row.from.kind == SendFrom::Kind::Lane) {
        m->perform(setDrumInput(song, row.track, row.from.lane, value, name));
        return;
    }
    int64_t module = row.from.kind == SendFrom::Kind::Input ? row.from.module : -1;
    SourceLevel next = sources::inputLevel(ctx, row.track, module);
    next.db = value.volumeDb;
    next.pan = value.pan;
    sources::commitInput(ctx, row.track, module, next, name);
}

void TrackHeaders::drawMixFold(NVGcontext* vg, Rect r, bool open, const std::vector<TrackId>& dots, bool hot) {
    const theme::Palette& c = theme::colors();
    if (hot)
        draw::roundedRect(vg, r, 3, c.line0);
    float cy = r.getCenter().y;
    // Dim while nothing is under it but the add-lane row.
    NVGcolor arrow = hot ? c.text0 : dots.empty() ? nvgTransRGBAf(c.text2, 0.55f) : c.text1;
    drawFoldArrow(vg, r.pos.x + (open ? 2 : 3), cy, !open, arrow);
    const Song& song = ctx.module()->song();
    bool more = dots.size() > size_t(kMixDotsShown);
    size_t shown = std::min(dots.size(), size_t(kMixDotsShown));
    bool twoLines = shown > 3;
    for (size_t k = 0; k < shown; k++) {
        float x = r.pos.x + kMixArrow + float(k % 3) * kMixDot + 1.5f;
        float y = twoLines ? cy + (k < 3 ? -2.f : 2.f) : cy;
        if (more && k == shown - 1) {
            // A tiny "+": more rows than dots.
            nvgBeginPath(vg);
            nvgRect(vg, x - 1.5f, y - 0.4f, 3, 0.8f);
            nvgRect(vg, x - 0.4f, y - 1.5f, 0.8f, 3);
            nvgFillColor(vg, c.text1);
            nvgFill(vg);
            continue;
        }
        const Track* t = song.findTrack(dots[k]);
        nvgBeginPath(vg);
        nvgCircle(vg, x, y, 1.4f);
        nvgFillColor(vg, t ? theme::track(t->color) : c.text2);
        nvgFill(vg);
    }
}

void TrackHeaders::drawMixRow(NVGcontext* vg, int index, float top, float h) {
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    const TrackRow& row = owner.rows[size_t(index)];
    const Track* colorOf = m->song().findTrack(mixColorTrack(row));
    NVGcolor color = colorOf ? theme::track(colorOf->color) : c.text2;
    bool hovered = hover.row == index && !hasGesture();
    nvgBeginPath(vg);
    nvgRect(vg, 0, top, box.size.x, h);
    nvgFillColor(vg, hovered ? nvgLerpRGBA(c.bg1, c.bg2, 0.4f) : theme::recessed(c, c.bg1, 0.25f));
    nvgFill(vg);
    MixGeometry g = mixGeometry(index, top, h);
    float cy = top + h / 2;
    // A thin bar in the colour it belongs to: the track's for a part, the other track's for a send.
    float stripeX = indentOf(row) + (compact() ? kTileWidthCompact : kTileWidth) + float(row.depth - 1) * kMixIndent;
    draw::roundedRect(vg, Rect(stripeX, top + 5, 2, h - 10), 1, color);
    if (g.fold.size.x > 0)
        drawMixFold(vg, g.fold, ctx.state().openMix.count({row.track.value, row.from.key()}) > 0, mixDots(row),
                    hovered && hover.part == Part::MixFold);
    bool part = row.mix == TrackRow::Mix::Part;
    draw::TextStyle name{part ? theme::fonts::uiStrong() : theme::fonts::ui(), theme::metrics::kTextRuler + 0.5f,
                         part ? c.text1 : c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    draw::text(vg, name, g.name.pos.x, cy, draw::ellipsize(vg, name, mixName(row), g.name.size.x));
    Channel value = mixValue(row);
    // A lane on the level or pan: a ring in its colour, as on the track's own (§7.3).
    auto laneRing = [&](LaneDrive drive) -> std::optional<NVGcolor> {
        TrackId from, to;
        sendOf(row, from, to);
        const Track* owner = m->song().findTrack(part ? row.track : from);
        if (!owner)
            return std::nullopt;
        for (const AutomationEnvelope& l : owner->automation)
            if (l.drive == drive && l.part == row.from.key() && !l.mute && (drive != LaneDrive::Send || l.sendTo == to))
                return theme::track(l.color ? l.color : owner->color);
        return std::nullopt;
    };
    if (g.level.size.x > 0) {
        Rect bar(g.level.pos.x, cy - kLevelBarH / 2, g.level.size.x, kLevelBarH);
        drawLevelBar(vg, bar, mixLevel(row), value.volumeDb, nvgTransRGBAf(color, 0.4f), nvgTransRGBAf(color, 0.95f));
        if (std::optional<NVGcolor> ring = laneRing(part ? LaneDrive::Volume : LaneDrive::Send))
            draw::roundedRectStroke(vg, bar.grow(Vec(2, 3)), 3, *ring, 1.f);
    }
    if (g.dbRight > 0) {
        draw::TextStyle mono{theme::fonts::mono(), theme::metrics::kTextRuler, c.text1,
                             NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE};
        draw::text(vg, mono, g.dbRight, cy, audioDraw::dbText(value.volumeDb));
    }
    if (g.pan.size.x > 0)
        drawPanKnob(vg, g.pan, value.pan, laneRing(LaneDrive::Pan));
    if (g.mute.size.x > 0) {
        SourceLevel level =
            sources::inputLevel(ctx, row.track, row.from.kind == SendFrom::Kind::Input ? row.from.module : -1);
        drawSmallButton(vg, g.mute, "M", !level.use, hovered && hover.part == Part::MixMute, c.queue);
        drawSmallButton(vg, g.solo, "S", level.solo, hovered && hover.part == Part::MixSolo, c.select);
    }
    nvgBeginPath(vg);
    nvgRect(vg, 0, top + h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

void TrackHeaders::clickMix(const TrackRow& row, const Hit& hit, int button, Modifiers mods) {
    TesseraModule* m = ctx.module();
    const Track* t = m->song().findTrack(row.track);
    if (!t)
        return;
    int64_t module = row.from.kind == SendFrom::Kind::Input ? row.from.module : -1;
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        rack::ui::Menu* menu = menus::open();
        if (row.mix != TrackRow::Mix::Part) {
            TrackId from, to;
            sendOf(row, from, to);
            const Track* sender = m->song().findTrack(from);
            const Track* receiver = m->song().findTrack(to);
            if (sender && receiver)
                menu->addChild(
                    menus::label(sendActions::senderName(*m, *sender, row.from) + " \xE2\x86\x92 " + receiver->name));
            sendActions::appendSendItems(menu, ctx, from, to, row.from);
            return;
        }
        menu->addChild(menus::label(sendActions::senderName(*m, *t, row.from)));
        TrackRow r = row;
        TrackHeaders* self = this;
        if (row.from.kind == SendFrom::Kind::Lane || row.from.kind == SendFrom::Kind::Input) {
            int index = hit.row;
            menu->addChild(
                menus::item(icons::kRename, "Rename…", "double-click", [self, index] { self->startMixRename(index); }));
        }
        EditorContext* c = &ctx;
        TrackId track = row.track;
        SendFrom part = row.from;
        menu->addChild(menus::item(icons::kAutomation, "Automate its level in the timeline", "",
                                   [c, track, part] { trackActions::automateMix(*c, track, false, part); }));
        menu->addChild(menus::item(icons::kAutomation, "Automate its pan in the timeline", "",
                                   [c, track, part] { trackActions::automateMix(*c, track, true, part); }));
        menu->addChild(menus::item(icons::kReset, "Reset to 0 dB", "double-click the level", [self, r] {
            Channel value = self->mixValue(r);
            value.volumeDb = 0;
            self->commitMix(r, value, "Volume 0 dB");
        }));
        menu->addChild(menus::item(icons::kReset, "Centre", "double-click the pan", [self, r] {
            Channel value = self->mixValue(r);
            value.pan = 0;
            self->commitMix(r, value, "Pan centre");
        }));
        menu->addChild(menus::separator());
        sendActions::appendAddSendItems(menu, ctx, row.track, row.from);
        return;
    }
    if (button != GLFW_MOUSE_BUTTON_LEFT)
        return;
    if (hit.part == Part::MixMute) {
        SourceLevel next = sources::inputLevel(ctx, row.track, module);
        next.use = !next.use;
        sources::commitInput(ctx, row.track, module, next, next.use ? "Unmute input" : "Mute input");
    } else if (hit.part == Part::MixSolo) {
        sources::toggleInputSolo(ctx, row.track, module, mods.shift);
    }
}

std::string TrackHeaders::mixTip(const TrackRow& row, Part part) {
    if (!ctx.module())
        return "";
    if (part == Part::MixFold) {
        bool open = ctx.state().openMix.count({row.track.value, row.kind == TrackRow::Kind::Mix ? row.from.key() : 0});
        std::string what = row.kind == TrackRow::Kind::Mix ? "its lanes and sends" : "its lanes, parts and sends";
        return (open ? "Fold " : "Show ") + what + " (a dot per row)" +
               (row.kind == TrackRow::Kind::Mix ? "" : ". The mixer folds with it");
    }
    Channel value = mixValue(row);
    switch (part) {
    case Part::MixLevel:
        return (row.mix == TrackRow::Mix::Part ? "Volume " : "Send ") + audioDraw::dbText(value.volumeDb) +
               ". Drag sideways; double-click: 0 dB; right-click for more";
    case Part::MixPan:
        return panText(value.pan) + ". Drag; double-click: centre";
    case Part::MixMute:
        return "Mute this input";
    case Part::MixSolo:
        return "Solo this input (Shift+click: only this one)";
    default:
        return row.mix == TrackRow::Mix::Part
                   ? (row.from.kind == SendFrom::Kind::Clips ? "Right-click: reset, or send this part to another track"
                                                             : "Double-click to rename. Right-click: reset, or send "
                                                               "this part to another track")
                   : "Right-click for the send's menu";
    }
}

std::string TrackHeaders::fromWords(const Track& t, std::optional<NVGcolor>& color) {
    TesseraModule* m = ctx.module();
    const Song& song = m->song();
    std::vector<std::string> parts;
    if (t.listen == ListenSource::TrackAfter || t.listen == ListenSource::TrackBefore) {
        const Track* from = song.findTrack(t.listenTrack);
        parts.push_back(from ? from->name : "Missing track");
        if (from)
            color = theme::track(from->color);
    }
    std::vector<TrackId> senders = sendersTo(song, t.id);
    if (senders.size() == 1) {
        const Track* from = song.findTrack(senders[0]);
        parts.push_back(from ? from->name : "a track");
        if (from && parts.size() == 1)
            color = theme::track(from->color);
    } else if (senders.size() > 1) {
        std::string names;
        for (TrackId id : senders)
            if (const Track* from = song.findTrack(id))
                names += (names.empty() ? "" : ", ") + from->name;
        parts.push_back(std::to_string(senders.size()) + " sends (" + names + ")");
    }
    std::string out;
    for (const std::string& p : parts)
        out += (out.empty() ? "" : " \xC2\xB7 ") + p;
    return out;
}

Rect TrackHeaders::fromRect(int index, float top, float h, float* nameWidth) {
    const TrackRow& r = owner.rows[size_t(index)];
    Rect name = nameRect(index);
    if (nameWidth)
        *nameWidth = name.size.x;
    if (r.kind != TrackRow::Kind::Track || !ctx.module())
        return Rect();
    const Track* t = ctx.module()->song().findTrack(r.track);
    std::optional<NVGcolor> color;
    std::string words = t ? fromWords(*t, color) : std::string();
    NVGcontext* vg = APP->window->vg;
    if (words.empty() || !vg)
        return Rect();
    draw::TextStyle wordStyle{theme::fonts::ui(), theme::metrics::kTextRuler, theme::colors().text2};
    float wordsW = draw::textWidth(vg, wordStyle, words) + 12;
    // On a line of its own when the row is tall enough: under the name, or under the level line.
    bool level = levelRect(*t, index, top, h).size.x > 0;
    if (h >= theme::metrics::kRowFromMinHeight(level)) {
        float y = level ? top + theme::metrics::kLevelLineMinHeight - 3 : name.getBottom();
        return Rect(name.pos.x, y, std::min(wordsW, box.size.x - kPad - name.pos.x), theme::metrics::kFromLineHeight);
    }
    // After the name: the words shorten first, then go, before the name does.
    draw::TextStyle nameStyle{theme::fonts::uiStrong(), theme::metrics::kTextUi, theme::colors().text0};
    float nameW = std::min(name.size.x, draw::textWidth(vg, nameStyle, t->name));
    float room = name.size.x - nameW - 8;
    if (room < kMinFromWidth)
        return Rect();
    if (nameWidth)
        *nameWidth = nameW + 2;
    float w = std::min(wordsW, room);
    return Rect(name.getRight() - room, name.pos.y, w, name.size.y);
}

void TrackHeaders::startMixRename(int index) {
    if (index < 0 || index >= int(owner.rows.size()))
        return;
    const TrackRow row = owner.rows[size_t(index)];
    if (row.kind != TrackRow::Kind::Mix || row.mix != TrackRow::Mix::Part ||
        (row.from.kind != SendFrom::Kind::Lane && row.from.kind != SendFrom::Kind::Input))
        return;
    float top = float(owner.tracks.trackTop(index)), h = float(owner.tracks.trackHeight(index));
    MixGeometry g = mixGeometry(index, top, h);
    EditorContext* c = &ctx;
    auto* field = new InlineTextField(mixName(row), [c, row](const std::string& name) {
        TesseraModule* m = c->module();
        const Track* t = m ? m->song().findTrack(row.track) : nullptr;
        if (!t)
            return;
        if (row.from.kind == SendFrom::Kind::Input) {
            sources::renameInput(sources::moduleById(row.from.module), name);
            return;
        }
        for (size_t k = 0; k < t->drumLanes.size(); k++)
            if (t->drumLanes[k].outputIndex == row.from.lane) {
                drumActions::editLane(*c, row.track, int(k), [name](DrumLane& d) { d.name = name; }, "Rename lane");
                return;
            }
    });
    // Room to type: the name and the level after it.
    field->box = Rect(g.name.pos.x - 2, g.name.pos.y - 1,
                      std::max(g.name.size.x, g.level.getRight() - g.name.pos.x) + 4, g.name.size.y + 2);
    addChild(field);
    field->focus();
}

float TrackHeaders::partLevel(TrackId track, SendFrom part) {
    TesseraModule* m = ctx.module();
    const AudioPlayer& player = m->audioPlayer();
    int index = m->soundIndex(track);
    float level = 0;
    switch (part.kind) {
    case SendFrom::Kind::Track:
        if (index >= 0)
            level = std::max(player.level(index, 0), player.level(index, 1));
        break;
    case SendFrom::Kind::Clips:
        // The sound before the chain, which the clips' Level already scaled, as on the mixer's Clips strip.
        if (index >= 0)
            level = player.outLevel(index);
        break;
    case SendFrom::Kind::Input:
        for (OutputModuleBase* o : audioActions::outputsFor(m, track))
            if (o->id == part.module)
                level = o->inputLevel();
        break;
    case SendFrom::Kind::Lane:
        for (OutputModuleBase* o : Registry::get().outputsOf(m->id))
            if (o->boundTrack() == track)
                level = std::max(level, o->sourceLevel(part.lane));
        break;
    }
    return level;
}

float TrackHeaders::mixLevel(const TrackRow& row) {
    if (row.mix == TrackRow::Mix::Part)
        return partLevel(row.track, row.from);
    // A send: what its sender (or part) plays, scaled by the send, worked out here so the audio pays nothing.
    TrackId from, to;
    sendOf(row, from, to);
    const Send* send = findSend(ctx.module()->song(), from, to, row.from);
    if (!send)
        return 0;
    TesseraModule* m = ctx.module();
    int index = m->soundIndex(from);
    float source =
        send->preFader && row.from.whole() && index >= 0 ? m->audioPlayer().outLevel(index) : partLevel(from, row.from);
    return source * dbToGain(mixValue(row).volumeDb);
}

} // namespace tessera
