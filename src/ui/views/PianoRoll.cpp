#include "PianoRoll.hpp"

#include "AudioEditor.hpp"
#include "AudioHeader.hpp"

#include "../../model/DeviceLookup.hpp"
#include "../../model/DeviceTypes.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../model/Ties.hpp"
#include "../../module/TesseraModule.hpp"
#include "../Theme.hpp"
#include "../editing/ClipActions.hpp"
#include "../editing/ClipAutomationActions.hpp"
#include "../editing/DeviceActions.hpp"
#include "../editing/DrumActions.hpp"
#include "../editing/ExportMidi.hpp"
#include "../editing/KeyActions.hpp"
#include "../editing/NoteClipboard.hpp"
#include "../editing/NoteCurveActions.hpp"
#include "../editing/PasteActions.hpp"
#include "../editing/TrackActions.hpp"
#include "../editing/TransformMenu.hpp"
#include "../widgets/CurveToolbox.hpp"
#include "../widgets/Draw.hpp"
#include "../widgets/EditTools.hpp"
#include "../widgets/IconButton.hpp"
#include "../widgets/Icons.hpp"
#include "../widgets/LaneStrip.hpp"
#include "../widgets/Menus.hpp"
#include "../widgets/Splitter.hpp"
#include "../widgets/ToolButton.hpp"
#include "AutomationEditor.hpp"
#include "ClipLaneView.hpp"
#include "CurveView.hpp"
#include "DrumLaneHeaders.hpp"
#include "ExpressionLane.hpp"
#include "LaneBar.hpp"
#include "NoteGrid.hpp"
#include "NoteValueLane.hpp"
#include "PianoKeyboard.hpp"
#include "TimeMapView.hpp"
#include "TimelineDraw.hpp"
#include "TrackHeaders.hpp"

#include <cmath>

namespace tessera {

using edits::IdSet;
using edits::NoteList;

namespace {

constexpr double kMinPxPerBeat = 2;
constexpr float kMinViewSize = 40; // below this the pane isn't really on screen yet
constexpr float kAuditionSeconds = 0.25f;
constexpr float kVelocityStep = 0.05f;
constexpr float kVelocityFineStep = 0.01f;
constexpr float kToolButton = 22;
constexpr float kNoteSwitchWidth = 62;
constexpr float kSnapMost = 120; // a longer value is cut
constexpr float kKeyMost = 150;
constexpr float kLaneHeightOverlay = 72;
constexpr float kLaneHeightPanel = 44;
constexpr float kMinGrid = 48, kMinLane = 28; // the least the notes keep, and what the lower lane needs to show
constexpr float kMinDraggedLane = 40;
// A curve shows its setting's steps as rows, so it gets more room.
constexpr float kCurveLaneHeightOverlay = 220; // header, ruler and about fifteen rows
constexpr float kCurveLaneHeightPanel = 120;
constexpr double kHitCurveGlide = 0.14; // seconds the lower lane takes to grow for a drum hit's curve, and back

} // namespace

bool isBlackKey(int pitch) {
    switch (((pitch % 12) + 12) % 12) {
    case 1:
    case 3:
    case 6:
    case 8:
    case 10:
        return true;
    default:
        return false;
    }
}

std::string pitchName(int pitch) { return std::string(pitchClassName(pitch)) + std::to_string(pitch / 12 - 1); }

std::optional<expr::Curve> curveOf(NoteLane lane) {
    if (int slot = curveSlotOf(lane); slot >= 0)
        return expr::noteCurve(slot);
    switch (lane) {
    case NoteLane::Pitch:
        return expr::Curve::Pitch;
    case NoteLane::Timbre:
        return expr::Curve::Timbre;
    case NoteLane::Pressure:
        return expr::Curve::Pressure;
    default:
        return std::nullopt;
    }
}

namespace {

fields::Field fieldOf(NoteLane lane) {
    switch (lane) {
    case NoteLane::Release:
        return fields::Field::Release;
    case NoteLane::Chance:
        return fields::Field::Chance;
    case NoteLane::VelocitySpread:
        return fields::Field::VelocitySpread;
    case NoteLane::Repeats:
        return fields::Field::Repeats;
    case NoteLane::Micro:
        return fields::Field::Micro;
    default:
        return fields::Field::Velocity;
    }
}

/// The one-value field that stands for an expression curve on drum hits.
fields::Field valueFieldOf(expr::Curve curve) {
    if (int slot = expr::slotOf(curve); slot >= 0)
        return fields::curveField(slot);
    switch (curve) {
    case expr::Curve::Timbre:
        return fields::Field::Timbre;
    case expr::Curve::Pressure:
        return fields::Field::Pressure;
    case expr::Curve::Pitch:
    default:
        return fields::Field::Bend;
    }
}

/// The lower pane's lane for a curve.
NoteLane laneOfCurve(expr::Curve curve) {
    if (int slot = expr::slotOf(curve); slot >= 0)
        return curveLane(slot);
    switch (curve) {
    case expr::Curve::Timbre:
        return NoteLane::Timbre;
    case expr::Curve::Pressure:
        return NoteLane::Pressure;
    default:
        return NoteLane::Pitch;
    }
}

/// A wave on a note line: the note tools' button into the curves on the notes.

std::string noteLaneName(const Track* track, NoteLane lane) {
    if (std::optional<expr::Curve> curve = curveOf(lane))
        return curveName(track, *curve);
    return fields::info(fieldOf(lane)).name;
}

} // namespace

bool PianoRollView::bendMode() { return editingNoteCurve() && notesCurve() == expr::Curve::Pitch; }

std::optional<expr::Curve> PianoRollView::notesCurve() {
    if (!clip() || audioMode())
        return std::nullopt;
    return ctx.state().noteCurve.curve;
}

bool PianoRollView::editingNoteCurve() { return ctx.state().noteCurve.editing && notesCurve() && !drumMode(); }

void PianoRollView::editNoteCurve(expr::Curve curve) {
    if (ctx.state().noteCurve.curve != curve)
        curvePoints.clear();
    noteCurveActions::enter(ctx, curve);
    // The lower pane, when it shows a curve, follows; it stays on a note value (Velocity, Chance...) otherwise.
    if (ctx.state().lowerLane == 0 && curveOf(ctx.state().noteLane)) {
        ctx.state().noteLane = laneOfCurve(curve);
        lastNoteLane = ctx.state().noteLane;
    }
}

void PianoRollView::toggleNoteCurves() {
    curveLaneFocus = false;
    if (editingNoteCurve())
        noteCurveActions::leave(ctx);
    else if (clip() && !audioMode() && !drumMode())
        editNoteCurve(notesCurve().value_or(curveOf(ctx.state().noteLane).value_or(expr::Curve::Pitch)));
}

void PianoRollView::openNoteCurveMenu() {
    EditorContext* c = &ctx;
    PianoRollView* view = this;
    rack::ui::Menu* menu = menus::open();
    const Track* t = track();
    menu->addChild(menus::label("Edit on every note"));
    auto item = [&](expr::Curve curve) {
        menu->addChild(menus::check(
            curveName(t, curve), "", [view, curve] { return view->editingNoteCurve() && view->notesCurve() == curve; },
            [view, curve] { view->editNoteCurve(curve); }));
    };
    for (expr::Curve curve : {expr::Curve::Pitch, expr::Curve::Timbre, expr::Curve::Pressure})
        item(curve);
    if (!t)
        return;
    for (const NoteCurveDef& d : t->noteCurves)
        item(expr::noteCurve(d.slot));
    TrackId trackId = t->id;
    auto* add = menus::item(icons::kAdd, "Add note curve", "", [c, view, trackId] {
        NoteLane was = c->state().noteLane;
        trackActions::addNoteCurve(*c, trackId);
        if (c->state().noteLane != was)
            if (std::optional<expr::Curve> added = curveOf(c->state().noteLane))
                view->editNoteCurve(*added);
    });
    add->disabled = int(t->noteCurves.size()) >= kMaxNoteCurves;
    menu->addChild(add);
    std::optional<expr::Curve> shown = notesCurve();
    int slot = shown ? expr::slotOf(*shown) : -1;
    if (const NoteCurveDef* d = slot >= 0 ? findNoteCurve(*t, slot) : nullptr) {
        menu->addChild(menus::separator());
        menu->addChild(menus::label(d->name));
        trackActions::appendNoteCurveItems(menu, ctx, trackId, slot);
    }
}

bool PianoRollView::pointPicked(NoteId note, expr::Curve curve, const ExprPoint& p) const {
    if (curve != pointsCurve)
        return false;
    for (const expr::PointRef& r : curvePoints)
        if (r.note == note && std::fabs(r.pos - p.pos) < 1e-5f && std::fabs(r.value - p.value) < 1e-5f)
            return true;
    return false;
}

bool PianoRollView::pointLit(const Note& note, expr::Curve curve, const ExprPoint& p) {
    if (pointPicked(note.id, curve, p))
        return true;
    const curveEdits::Part& part = ctx.state().noteCurve.part;
    return !part.empty() && notesCurve() == curve && noteCurves::reaches(noteCurveActions::reached(ctx), note.id) &&
           part.contains(note.start + Tick(std::llround(double(p.pos) * double(note.length))));
}

void PianoRollView::pickCurvePoint(const expr::PointRef& point, expr::Curve curve, bool toggle) {
    std::vector<expr::PointRef> next;
    if (toggle) {
        if (!ctx.state().noteCurve.part.empty()) {
            for (const Note& n : noteCurveActions::notes(ctx))
                for (const ExprPoint& p : expr::points(n, curve))
                    if (pointLit(n, curve, p))
                        next.push_back({n.id, p.pos, p.value});
        } else if (pointsCurve == curve) {
            next = curvePoints;
        }
    }
    auto it = std::find(next.begin(), next.end(), point);
    if (it != next.end())
        next.erase(it);
    else
        next.push_back(point);
    ctx.state().noteCurve.part = curveEdits::Part();
    curvePoints = next;
    pointsCurve = curve;
}

void PianoRollView::pickAddedPoint(const NoteList& before, const NoteList& after, expr::Curve curve) {
    if (!ctx.state().noteCurve.part.empty())
        return;
    curvePoints.clear();
    pointsCurve = curve;
    for (const Note& n : after)
        for (const Note& old : before) {
            if (old.id != n.id)
                continue;
            const std::vector<ExprPoint>& points = expr::points(n, curve);
            const std::vector<ExprPoint>& had = expr::points(old, curve);
            for (const ExprPoint& p : points) {
                // A note's first point comes along with the first one added; it is not what was clicked.
                bool start = had.empty() && p.pos == 0 && points.size() > 1;
                if (!start && expr::findPoint(had, p.pos, p.value) < 0)
                    curvePoints.push_back({n.id, p.pos, p.value});
            }
        }
}

void PianoRollView::pickCurvePoints(const Note& note, expr::Curve curve, const autoEdits::Selection& picked) {
    curvePoints.clear();
    pointsCurve = curve;
    const std::vector<ExprPoint>& points = expr::points(note, curve);
    for (size_t i : picked)
        if (i < points.size())
            curvePoints.push_back({note.id, points[i].pos, points[i].value});
}

std::vector<expr::PointRef> PianoRollView::pickedCurvePoints() {
    std::vector<expr::PointRef> out;
    std::optional<expr::Curve> curve = notesCurve();
    if (curvePoints.empty() || !curve || pointsCurve != *curve || !ctx.state().noteCurve.part.empty())
        return out;
    for (const Note& n : noteCurveActions::notes(ctx))
        for (const expr::PointRef& r : curvePoints)
            if (r.note == n.id && expr::findPoint(expr::points(n, *curve), r.pos, r.value) >= 0)
                out.push_back(r);
    return out;
}

bool PianoRollView::letGoOfPoints() {
    bool any = !curvePoints.empty() && (editingNoteCurve() || curveFocus().valid());
    curvePoints.clear();
    if (curveView->visible && !curveView->picked.empty()) {
        curveView->picked.clear();
        any = true;
    }
    return any;
}

void PianoRollView::changeNoteCurve(curveEdits::Change change) {
    AutomationEditor::keepShape(ctx);
    std::vector<expr::PointRef> picked = pickedCurvePoints(), after;
    if (picked.empty()) {
        noteCurveActions::change(ctx, change, snapStep());
        return;
    }
    double grid = snapStep();
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    NoteList before = noteCurveActions::notes(ctx);
    NoteList changed =
        noteCurves::changePicked(before, pointsCurve, noteCurveActions::rest(ctx), picked, change, step, &after);
    if (changed == before)
        return;
    noteCurveActions::commit(ctx, std::string(curveEdits::changeName(change)) + " " + noteCurveActions::what(ctx),
                             before, changed);
    curvePoints = after;
}

void PianoRollView::copyNoteCurve() {
    std::vector<expr::PointRef> picked = pickedCurvePoints();
    if (picked.empty()) {
        noteCurveActions::copyShape(ctx);
        return;
    }
    // One shape comes from one note: the first with a picked point.
    for (const Note& n : noteCurveActions::notes(ctx))
        if (autoEdits::Selection on = noteCurves::pickedOn(n, pointsCurve, picked); !on.empty()) {
            noteCurveActions::copyShape(ctx, IdSet{n.id},
                                        curveEdits::stretchOf(noteCurves::toCurve(n, pointsCurve), on));
            return;
        }
}

bool PianoRollView::partFromPoints() {
    std::vector<expr::PointRef> picked = pickedCurvePoints();
    curveEdits::Part part{std::numeric_limits<Tick>::max(), 0};
    IdSet ids;
    for (const Note& n : noteCurveActions::notes(ctx)) {
        curveEdits::Points points = noteCurves::toCurve(n, pointsCurve);
        for (size_t i : noteCurves::pickedOn(n, pointsCurve, picked)) {
            part.from = std::min(part.from, points[i].t);
            part.to = std::max(part.to, points[i].t);
            ids.insert(n.id);
        }
    }
    if (picked.size() < 2 || part.empty())
        return false;
    // Only the points' own notes, never the rest of their chord.
    select(ids);
    ctx.state().noteCurve.part = part;
    ctx.state().noteCurve.partNotes.clear();
    curvePoints.clear();
    return true;
}

void PianoRollView::pasteNoteCurve() {
    partFromPoints();
    noteCurveActions::pasteShape(ctx);
}

void PianoRollView::placeNoteShape(curveEdits::ShapeKind kind) {
    if (!ctx.state().liveShape)
        partFromPoints();
    noteCurveActions::placeShape(ctx, kind);
}

std::vector<curveEdits::Part> PianoRollView::hoveredReach(const Note& note, expr::Curve curve) {
    std::optional<curveEdits::Change> over = hoveredChange(ctx, CurveTarget::Notes);
    if (!over || notesCurve() != curve || !editingNoteCurve() || expr::points(note, curve).empty())
        return {};
    std::vector<expr::PointRef> picked = pickedCurvePoints();
    curveEdits::Points points = noteCurves::toCurve(note, curve);
    if (!picked.empty()) {
        autoEdits::Selection on = noteCurves::pickedOn(note, curve, picked);
        return on.empty() ? std::vector<curveEdits::Part>() : curveEdits::reachOf(points, {{}, on}, *over);
    }
    if (!noteCurves::reaches(noteCurveActions::reached(ctx), note.id))
        return {};
    curveEdits::Part part = noteCurves::slice(note, ctx.state().noteCurve.part);
    return part.empty() ? std::vector<curveEdits::Part>() : curveEdits::reachOf(points, {part, {}}, *over);
}

std::optional<expr::Curve> PianoRollView::shownCurve() {
    // Zoomed onto one hit, the curve is edited in the lower pane only; the grid stays a step grid.
    if (!expression->visible || curveFocus().valid())
        return std::nullopt;
    return expression->curve;
}

std::optional<fields::Field> PianoRollView::drumValueField() {
    std::optional<expr::Curve> curve = curveOf(ctx.state().noteLane);
    if (!curve || ctx.state().lowerLane != 0 || !drumMode())
        return std::nullopt;
    return valueFieldOf(*curve);
}

NoteId PianoRollView::curveFocus() {
    const EditorState& state = ctx.state();
    if (!state.curveFocusNote.valid() || state.curveFocusClip != source.clip || !drumValueField())
        return NoteId();
    for (const Note& n : committedNotes())
        if (n.id == state.curveFocusNote)
            return n.id;
    return NoteId();
}

void PianoRollView::openPitchWindowMenu() {
    rack::ui::Menu* menu = menus::open();
    menu->addChild(menus::label("Pitch shown"));
    for (float w : {2.f, 7.f, 12.f, 24.f, 48.f}) {
        char text[24];
        snprintf(text, sizeof(text), "±%.0f semitones", double(w));
        menu->addChild(menus::check(text, "", [this, w] { return pitchWindow == w; }, [this, w] { pitchWindow = w; }));
    }
}

void PianoRollView::focusCurve(NoteId note) {
    ctx.state().curveFocusNote = note;
    ctx.state().curveFocusClip = note.valid() ? source.clip : ClipId();
}

// ---- Construction and layout --------------------------------------------------------------------------------

PianoRollView::PianoRollView(EditorContext& ctx) : EditorPane(ctx, Pane::Detail), source(ctx) {
    grid = new NoteGrid(ctx, *this);
    keys = new PianoKeyboard(ctx, *this, *grid);
    lanes = new DrumLaneHeaders(ctx, *this);
    lanes->visible = false;
    ruler = new Ruler(ctx, viewport, source);
    values = new NoteValueLane(ctx, *this);
    expression = new ExpressionLane(ctx, *this);
    expression->visible = false;
    clipLane = new ClipLaneView(ctx, *this);
    clipLane->visible = false;
    timeMap = new TimeMapView(ctx, *this);
    timeMap->visible = false;
    curveView = new CurveView(ctx, *this);
    curveView->visible = false;
    audioEditor = new AudioEditor(ctx);
    audioEditor->visible = false;
    addChild(grid);
    addChild(keys);
    addChild(lanes);
    addChild(ruler);
    addChild(values);
    addChild(expression);
    addChild(clipLane);
    addChild(timeMap);
    addChild(curveView);
    addChild(audioEditor);
    audioHeader = std::make_shared<AudioHeader>(ctx, this, audioEditor);

    EditorContext* c = &ctx;
    ToolButton::Options lower;
    lower.text = "Velocity";
    lower.caret = true;
    lower.caretBelow = true;
    lower.tooltip = "What the lower lane shows: a note value (velocity, chance...), a curve inside each note, or one "
                    "of the clip's automation lanes";
    lower.action = [this] { openLowerMenu(); };
    lowerButton = new ToolButton(lower);
    addChild(lowerButton);

    laneBar = new LaneBar(ctx, *this, [this] { openLowerMenu(); });
    addChild(laneBar);
    laneDivider = new Splitter(
        Splitter::Orientation::Horizontal, [this](float y) { dragLowerLane(y); }, [this] { lowerLaneSetting() = 0; });
    addChild(laneDivider);

    clipChip = makeClipChip(ctx, [this] { return source.track; }, [this] { return source.clip; });
    addChild(clipChip);

    tools = makeToolSwitch(
        ctx, {Tool::Paint, Tool::Erase, Tool::Slice, Tool::Mute, Tool::Velocity},
        [this, c](rack::ui::Menu* menu) {
            if (drumMode())
                return; // hits are lanes: there are no chords to draw
            menu->addChild(menus::separator());
            menu->addChild(menus::submenu(icons::kNotes, "Draw chords", keyActions::chordLabel(*c),
                                          [c](rack::ui::Menu* sub) { keyActions::appendChordItems(sub, *c); }));
        },
        [c] {
            if (!c->module())
                return Icon::None;
            return c->state().chord.on() ? Icon::Chord : Icon::None;
        },
        nullptr,
        [this] {
            if (selectedIds().empty())
                return false;
            handleAction(Action::Delete);
            return true;
        });
    for (ToolButton* b : {tools.select, tools.draw, tools.more})
        addChild(b);

    ToolButton::Options hear;
    hear.icon = Icon::Speaker;
    hear.tooltip = withShortcut("Hear notes while editing", Action::ToggleAudition);
    hear.action = [c] { c->state().audition = !c->state().audition; };
    hear.active = [c] { return c->module() && c->state().audition; };
    hearButton = new ToolButton(hear);
    addChild(hearButton);

    ToolButton::Options snap;
    snap.text = "Adaptive";
    snap.paths = icons::kSnap;
    snap.tooltip = "Snap: grid for placing and moving notes. Alt bypasses it while dragging";
    snap.action = [c] { openSnapMenu(c); };
    snapButton = new ToolButton(snap);
    addChild(snapButton);

    ToolButton::Options key;
    key.text = "No key";
    key.paths = icons::kKey;
    key.tooltip = "Key: the song's, or this clip's own, and how notes follow it (highlight, snap, fold). Lit while "
                  "snap or fold is on";
    key.active = [c] { return c->module() && (c->state().scaleSnap || c->state().scaleFold); };
    key.action = [this, c] {
        if (clip())
            keyActions::openKeyPicker(*c, source.clip, true);
        else
            keyActions::openKeyPicker(*c, std::nullopt, true);
    };
    keyButton = new ToolButton(key);
    addChild(keyButton);

    ToolButton::Options notes;
    notes.paths = icons::kChange;
    notes.tooltip = "Change notes: quantize, humanize, strum, arpeggiate and other transforms";
    notes.action = [this] { transformMenu::open(*this); };
    notesButton = new ToolButton(notes);
    addChild(notesButton);

    ToolButton::Options view;
    view.paths = icons::kView;
    view.tooltip =
        "View: ghost notes, chance and repeats on notes, hearing notes while editing, following the playhead";
    view.action = [this] { appendViewItems(menus::open()); };
    viewButton = new ToolButton(view);
    addChild(viewButton);

    ToolButton::Options overflow;
    overflow.icon = Icon::More;
    overflow.tooltip = "Change notes, and View";
    overflow.action = [this] {
        rack::ui::Menu* menu = menus::open();
        menu->addChild(menus::item(icons::kChange, "Change notes…", "", [this] { transformMenu::open(*this); }));
        if (!snapButton->visible)
            menu->addChild(menus::submenu(icons::kSnap, "Snap", snapLabel(this->ctx.state().snap),
                                          [this](rack::ui::Menu* sub) { appendSnapItems(sub, &this->ctx); }));
        if (!keyButton->visible) {
            const Track* t = track();
            if (t && t->type != TrackType::Drum)
                menu->addChild(menus::item(icons::kKey, "Key: " + keyButton->getText() + "…", "", [this] {
                    if (clip())
                        keyActions::openKeyPicker(this->ctx, source.clip, true);
                    else
                        keyActions::openKeyPicker(this->ctx, std::nullopt, true);
                }));
        }
        menu->addChild(menus::separator());
        menu->addChild(menus::label("View"));
        appendViewItems(menu);
    };
    overflowButton = new ToolButton(overflow);
    addChild(overflowButton);

    ToolButton::Options kit;
    kit.paths = icons::kDrum;
    kit.tooltip = "Drum kit: presets and lanes";
    kit.action = [this] {
        if (const Track* t = track())
            drumActions::appendKitMenu(menus::open(), this->ctx, t->id);
    };
    kitButton = new ToolButton(kit);
    addChild(kitButton);

    drumSwitch = makeDrumViewSwitch(ctx);
    addChild(drumSwitch.first);
    addChild(drumSwitch.second);

    maximizeButton = makeMaximizeButton(ctx, Pane::Detail);
    addChild(maximizeButton);

    CurveToolboxHost curve;
    curve.hints = true;
    curve.backLabel = "Notes";
    curve.backPaths = icons::kNoteBlocks;
    curve.backTooltip = withShortcut("Back to the note tools: the lane stays as it is", Action::Close);
    curve.back = [this, c] {
        AutomationEditor::keepShape(*c);
        c->state().autoSelection = AutoSelection{};
        c->state().clipLaneFocus = false;
    };
    curve.change = [this, c](curveEdits::Change change) { AutomationEditor::change(*c, change, snapStep()); };
    curve.copy = [c] { AutomationEditor::copyShape(*c); };
    curve.paste = [c] { AutomationEditor::pasteShape(*c); };
    curve.shape = [c](curveEdits::ShapeKind kind) { AutomationEditor::placeShape(*c, kind); };
    curve.settle = [c] { AutomationEditor::keepShape(*c); };
    curve.picked = [c] { return AutomationEditor::picked(*c); };
    curve.kind = [c] { return AutomationEditor::pickedKind(*c); };
    curve.hasPoints = [c] { return AutomationEditor::hasCurve(*c); };
    curveTools = new CurveToolbox(ctx, curve); // in the header only where the pane is too short for the strip
    curveTools->visible = false;
    addChild(curveTools);
    curve.backLabel = "Done";
    curve.backPaths = nullptr;
    curve.backTooltip = withShortcut("Done with this lane: closes its tools, the curve stays", Action::Close);
    clipLaneStrip = new LaneStrip(ctx, curve);
    addChildBelow(clipLaneStrip, laneDivider); // the divider stays easy to grab along the strip's top edge

    // The same toolbox for the curve on the notes (docs/design/CURVES.md step 4).
    CurveToolboxHost onNotes;
    onNotes.hints = true;
    onNotes.dragOver = "Drag a box over the notes";
    onNotes.idleHint = "Click a line to add a point. Drag a box over the notes to pick a part";
    onNotes.whole = [c] { return noteCurveActions::reached(*c).empty() ? "All notes" : "Selected notes"; };
    onNotes.target = CurveTarget::Notes;
    onNotes.change = [this](curveEdits::Change change) { changeNoteCurve(change); };
    onNotes.copy = [this] { copyNoteCurve(); };
    onNotes.paste = [this] { pasteNoteCurve(); };
    onNotes.shape = [this](curveEdits::ShapeKind kind) { placeNoteShape(kind); };
    onNotes.settle = [c] { AutomationEditor::keepShape(*c); };
    onNotes.picked = [this, c]() -> CurvePicked {
        std::optional<expr::Curve> curve = notesCurve();
        if (!curve || c->state().noteCurve.part.empty())
            return {false, int(pickedCurvePoints().size())};
        CurvePicked in{true, 0};
        for (const Note& n : this->notes())
            for (const ExprPoint& p : expr::points(n, *curve))
                in.points += pointLit(n, *curve, p);
        return in;
    };
    onNotes.kind = [this, c]() -> std::optional<CurveType> {
        std::optional<expr::Curve> curve = notesCurve();
        return curve ? noteCurves::kindOf(noteCurveActions::notes(*c), noteCurveActions::reached(*c), *curve,
                                          c->state().noteCurve.part, pickedCurvePoints())
                     : std::nullopt;
    };
    onNotes.hasPoints = [c] { return noteCurveActions::hasCurve(*c); };
    onNotes.title = [this] {
        std::optional<expr::Curve> shown = notesCurve();
        return shown ? curveName(track(), *shown) : std::string();
    };
    onNotes.pickTitle = [this] { openNoteCurveMenu(); };
    noteCurveTools = new CurveToolbox(ctx, onNotes);
    noteCurveTools->visible = false;
    addChild(noteCurveTools);
    // In the lower lane there is no row to aim at, and the bar above already names the curve.
    onNotes.dragOver = CurveToolboxHost().dragOver;
    onNotes.idleHint.clear();
    onNotes.title = nullptr;
    onNotes.pickTitle = nullptr;
    onNotes.backLabel = "Done";
    onNotes.backTooltip = withShortcut("Back to the note tools: the curve stays as it is", Action::ToggleNoteCurves);
    onNotes.back = [c] { noteCurveActions::leave(*c); };
    noteCurveStrip = new LaneStrip(ctx, onNotes);
    addChildBelow(noteCurveStrip, laneDivider);
    clipLaneStrip->visible = noteCurveStrip->visible = false;

    ToolButton::Options notesMode;
    notesMode.paths = icons::kNoteBlocks;
    notesMode.tooltip = withShortcut("Notes: draw, move and select them", Action::ToggleNoteCurves);
    notesMode.action = [c] { noteCurveActions::leave(*c); };
    notesMode.active = [this] { return !editingNoteCurve(); };
    notesMode.filled = true;
    ToolButton::Options curvesMode;
    curvesMode.paths = icons::kNoteCurve;
    curvesMode.tooltip = withShortcut("Note curves: pitch, timbre, pressure or a curve of your own on every note",
                                      Action::ToggleNoteCurves);
    curvesMode.action = [this] {
        if (!editingNoteCurve())
            toggleNoteCurves();
    };
    curvesMode.active = [this] { return editingNoteCurve(); };
    curvesMode.filled = true;
    noteSwitch = {new ToolButton(notesMode), new ToolButton(curvesMode)};
    addChild(noteSwitch.first);
    addChild(noteSwitch.second);
}

bool PianoRollView::editingLaneCurve() {
    const Clip* shown = clip();
    return ctx.state().clipLaneFocus && clipLane->visible && shown && !audioMode() &&
           ctx.state().autoSelection.on(LaneOwner::ofClip(shown->id), clipLane->lane);
}

bool PianoRollView::curveToolsInLane() {
    return curveLaneFocus && editingNoteCurve() && ctx.state().lowerLane == 0 && shownCurve() == notesCurve();
}

bool PianoRollView::editingCurve() { return editingLaneCurve() || editingNoteCurve(); }

void PianoRollView::layoutToolbar(float header) {
    float y = (header - kToolButton) / 2;
    float right = box.size.x - 6;
    maximizeButton->box.pos = rack::math::Vec(right - kMaximizeButton, (header - kMaximizeButton) / 2);
    right -= kMaximizeButton + 6;
    // The audio editor has no notes to draw, hear, transform or key: its header is the clip chip and the pane's own
    // buttons, the same as for notes.
    if (audioMode()) {
        for (rack::widget::Widget* w :
             {(rack::widget::Widget*)hearButton, (rack::widget::Widget*)overflowButton,
              (rack::widget::Widget*)viewButton, (rack::widget::Widget*)notesButton, (rack::widget::Widget*)kitButton,
              (rack::widget::Widget*)keyButton, (rack::widget::Widget*)snapButton, (rack::widget::Widget*)tools.more,
              (rack::widget::Widget*)tools.draw, (rack::widget::Widget*)tools.select,
              (rack::widget::Widget*)drumSwitch.first, (rack::widget::Widget*)drumSwitch.second,
              (rack::widget::Widget*)noteSwitch.first, (rack::widget::Widget*)noteSwitch.second,
              (rack::widget::Widget*)curveTools, (rack::widget::Widget*)noteCurveTools})
            w->visible = false;
        toolbarLeft = audioHeader->layout(clipChip->box.getRight() + 8, right, y, kToolButton);
        return;
    }
    audioHeader->hide();
    // Notes or the curves on them: right after the clip, and it stays put when it is clicked.
    float start = clipChip->box.getRight() + 8;
    bool laneCurve = editingLaneCurve() && stripHeight <= 0;
    bool switchShown = !drumMode() && !laneCurve && clip();
    noteSwitch.first->visible = noteSwitch.second->visible = switchShown;
    if (switchShown) {
        placeDrumViewSwitch(noteSwitch, rack::math::Rect(start, y, kNoteSwitchWidth, kToolButton));
        start += kNoteSwitchWidth + 8;
    }
    statusLeft = start;
    // While the curve on the notes is edited, the curve toolbox takes the note tools' place, or leaves it empty when it
    // is down by the lower lane; the snap stays, for its grid. A clip lane's toolbox is only here in a short pane.
    curveTools->visible = laneCurve;
    noteCurveTools->visible = !laneCurve && editingNoteCurve() && stripHeight <= 0;
    if (laneCurve || editingNoteCurve()) {
        CurveToolbox* active = laneCurve ? curveTools : noteCurveTools;
        for (rack::widget::Widget* w :
             {(rack::widget::Widget*)hearButton, (rack::widget::Widget*)overflowButton,
              (rack::widget::Widget*)viewButton, (rack::widget::Widget*)notesButton, (rack::widget::Widget*)kitButton,
              (rack::widget::Widget*)keyButton, (rack::widget::Widget*)tools.more, (rack::widget::Widget*)tools.draw,
              (rack::widget::Widget*)tools.select, (rack::widget::Widget*)drumSwitch.first,
              (rack::widget::Widget*)drumSwitch.second})
            w->visible = false;
        snapButton->visible = true;
        snapButton->setText(snapLabel(ctx.state().snap));
        float snapWidth = snapButton->wantedWidth(kSnapMost);
        snapButton->box = rack::math::Rect(right - snapWidth, y, snapWidth, kToolButton);
        float left = start;
        active->box.pos = rack::math::Vec(left, y);
        active->layout(std::max(kToolButton, snapButton->box.pos.x - 8 - left), kToolButton);
        toolbarLeft = left;
        return;
    }
    // Back from the audio editor, everything it hid comes back.
    for (rack::widget::Widget* w :
         {(rack::widget::Widget*)hearButton, (rack::widget::Widget*)snapButton, (rack::widget::Widget*)tools.more,
          (rack::widget::Widget*)tools.draw, (rack::widget::Widget*)tools.select})
        w->visible = true;
    const Track* t = track();
    bool drum = t && t->type == TrackType::Drum;
    float limit = start - 2;
    float caret = toolSwitchCaretWidth(tools, kToolButton);

    snapButton->setText(snapLabel(ctx.state().snap));
    std::string keyText = "No key";
    if (ctx.module()) {
        const Song& song = ctx.module()->song();
        const Clip* shown = clip();
        keyText = keyActions::keyLabel(song, shown ? clipKeyRef(song, *shown) : song.scale);
    }
    // In a narrow header Change notes and View merge into "⋯", and the key takes its short form.
    auto build = [&](bool narrow) {
        std::vector<ToolbarItem> items;
        items.push_back({hearButton, kToolButton, 2, 9});
        if (narrow) {
            items.push_back({overflowButton, kToolButton, 4, 8}); // it also holds what has no room
        } else {
            items.push_back({viewButton, kToolButton, 2, 6});
            items.push_back({notesButton, kToolButton, 2, 6});
        }
        if (drum)
            items.push_back({kitButton, kToolButton, 2, 5});
        else {
            keyButton->setText(narrow ? keyActions::shortKeyLabel(keyText) : keyText);
            items.push_back({keyButton, keyButton->wantedWidth(kKeyMost), 2, 5});
        }
        items.push_back({snapButton, snapButton->wantedWidth(kSnapMost), 8, 7});
        items.push_back({tools.more, caret, drum ? 1.f : 6.f, 9});
        items.push_back({tools.draw, kToolButton, 1, 10});
        items.push_back({tools.select, kToolButton, drum ? 6.f : 0.f, 10});
        if (drum)
            items.push_back({drumSwitch.first, kDrumSwitchWidth, 0, 4});
        return items;
    };
    float wide = 0;
    for (const ToolbarItem& it : build(false))
        wide += it.width + it.gap;
    bool narrow = right - wide < limit;
    overflowButton->visible = narrow;
    viewButton->visible = notesButton->visible = !narrow;
    keyButton->visible = !drum;
    kitButton->visible = drum;
    drumSwitch.first->visible = drumSwitch.second->visible = false;
    toolbarLeft =
        fitToolbar(build(narrow), right, limit, y, kToolButton, [this](rack::widget::Widget* w, rack::math::Rect r) {
            if (w == drumSwitch.first) {
                drumSwitch.second->visible = true;
                placeDrumViewSwitch(drumSwitch, r);
            } else {
                w->box = r;
            }
        });
}

float PianoRollView::hitCurveGlide(float lane) {
    bool open = curveFocus().valid();
    double now = EditorContext::now();
    if (open != hitCurveOpen) {
        hitCurveOpen = open;
        glideFrom = laneHeight;
        glideStart = now;
    }
    double t = (now - glideStart) / kHitCurveGlide;
    if (laneHeight > 0 && t < 1) {
        float eased = 1 - float((1 - t) * (1 - t) * (1 - t));
        lane = glideFrom + (lane - glideFrom) * eased;
    }
    return laneHeight = lane;
}

void PianoRollView::keepHitRowInView() {
    NoteId hit = curveFocus();
    if (hit == rowsFor)
        return;
    if (!rowsFor.valid()) {
        rowsBefore = pitch.state();
        rowsClip = source.clip;
    }
    rowsFor = hit;
    if (!hit.valid()) {
        // Back: the rows as they were, unless another clip is shown by now.
        if (rowsClip == source.clip && !(pitch.state() == rowsBefore))
            pitch.glideTo(rowsBefore, kHitCurveGlide);
        return;
    }
    for (const Note& n : committedNotes())
        if (n.id == hit) {
            double rows = gridHeightSettled / std::max(1.0, pitch.rowHeight()), row = pitch.rowOf(n.pitch);
            double top = std::min(std::max(pitch.top(), row + 1 - rows), row);
            if (top != pitch.top())
                pitch.glideTo({top, pitch.rowHeight()}, kHitCurveGlide * 1.5);
        }
}

double& PianoRollView::lowerLaneSetting() {
    ViewState& view = ctx.view();
    if (ctx.state().lowerLane == kCurveLane && curveView->hasCurve())
        return view.curveHeight;
    return curveFocus().valid() ? view.hitCurveHeight : view.lowerLaneHeight;
}

float PianoRollView::lowerLaneHeight() {
    ViewState& view = ctx.view();
    bool panel = ctx.surface == Surface::Panel;
    double& set = lowerLaneSetting();
    if (set > 0)
        return float(set);
    float usual = panel ? kLaneHeightPanel : kLaneHeightOverlay;
    if (&set == &view.lowerLaneHeight)
        return usual;
    // A curve drawn in detail never opens lower than the lane already is.
    return std::max(panel ? kCurveLaneHeightPanel : kCurveLaneHeightOverlay, float(view.lowerLaneHeight));
}

bool PianoRollView::laneDividerActive() const { return visible && laneDivider->visible && laneDivider->active(); }

void PianoRollView::dragLowerLane(float y) {
    using theme::metrics::kLaneBar;
    using theme::metrics::kMinGridUnderBar;
    // Everything under the divider is the lane and, where it fits, its bar. The same rules as layout(), so the divider
    // stays under the mouse where the bar comes and goes.
    float all = grid->box.size.y + (box.size.y - grid->box.getBottom());
    float notes = std::clamp(y - grid->box.pos.y, kMinGrid, std::max(kMinGrid, all - kMinDraggedLane));
    float bar = notes >= kMinGridUnderBar ? kLaneBar : 0;
    lowerLaneSetting() = std::max(kMinDraggedLane, all - notes - bar - stripHeight);
}

void PianoRollView::layout() {
    using namespace theme::metrics;
    float header = kPaneHeader + topInset; // the device strip sits between the header and the ruler
    // A short pane gives way so the notes keep their room: the lower lane shrinks, then it and its tabs hide, and the
    // ruler drops every row but the bar numbers.
    float rest = std::max(0.f, box.size.y - header);
    float rulerHeight = std::min(ruler->fitHeight(rest - kMinGrid), rest);
    rest -= rulerHeight;
    float lane = lowerLaneHeight();
    // The bar that picks what the lane shows, where there is room for it above a full lane; else the lane's own label
    // is the picker.
    float tabs = rest - lane - kLaneBar >= kMinGridUnderBar ? kLaneBar : 0;
    if (rest - lane - tabs < kMinGrid)
        lane = std::max(0.f, rest - tabs - kMinGrid);
    // The curve toolbox sits above the lower lane and its bar, where the notes keep enough room. Above the bar, not
    // under it: the name just clicked there must not move away and leave a tool under the mouse.
    bool clipTools = editingLaneCurve(), noteTools = !clipTools && curveToolsInLane();
    stripHeight =
        (clipTools || noteTools) && lane >= kMinLane && rest - lane - tabs - kLaneStrip >= kMinGrid ? kLaneStrip : 0;
    rest -= stripHeight;
    gridHeightSettled = std::max(0.f, rest - lane - tabs);
    lane = hitCurveGlide(lane);
    bool lowerRoom = lane >= kMinLane;
    if (!lowerRoom)
        lane = tabs = 0;
    laneBar->visible = tabs > 0;
    laneBar->box =
        rack::math::Rect(0, header + rulerHeight + std::max(0.f, rest - lane - tabs) + stripHeight, box.size.x, tabs);
    lowerButton->visible = lowerRoom && tabs == 0;
    if (!lowerRoom)
        values->visible = expression->visible = clipLane->visible = timeMap->visible = curveView->visible = false;
    float body = header + rulerHeight;
    float gridHeight = std::max(0.f, rest - lane - tabs);
    bool drum = drumMode();
    float side = !drum ? kKeyboardWidth : ctx.surface == Surface::Panel ? kDrumHeaderWidthPanel : kDrumHeaderWidth;
    // A narrow pane keeps most of its width for the hits.
    side = std::min(side, std::max(kKeyboardWidth, box.size.x * 0.3f));
    keys->visible = !drum;
    lanes->visible = drum;
    keys->box = rack::math::Rect(0, body, side, gridHeight);
    lanes->box = keys->box;
    ruler->box = rack::math::Rect(side, header, box.size.x - side, rulerHeight);
    grid->box = rack::math::Rect(side, body, box.size.x - side, gridHeight);
    values->box = rack::math::Rect(side, body + gridHeight + tabs + stripHeight, box.size.x - side, lane);
    clipLane->box = values->box;
    timeMap->box = values->box;
    // The curve's row labels sit under the lower pane's button, where the keys are above.
    curveView->box = rack::math::Rect(0, values->box.pos.y, box.size.x, lane);
    curveView->left = side;
    expression->box = values->box;
    clipLaneStrip->visible = stripHeight > 0 && clipTools;
    noteCurveStrip->visible = stripHeight > 0 && noteTools;
    for (LaneStrip* strip : {clipLaneStrip, noteCurveStrip}) {
        strip->box = rack::math::Rect(0, body + gridHeight, box.size.x, stripHeight);
        if (strip->visible)
            strip->layout();
    }
    laneDivider->visible = lowerRoom;
    // Its line runs just above the strip's accent edge, not over it.
    laneDivider->box =
        rack::math::Rect(0, body + gridHeight - kSplitter / 2 - (stripHeight > 0 ? 1 : 0), box.size.x, kSplitter);
    // The label stays inside the lane, however short the lane gets (the in-panel editor).
    lowerButton->box = rack::math::Rect(2, body + gridHeight + tabs + stripHeight + 2,
                                        std::min(kKeyboardWidth, side) - 4, std::min(30.f, lane - 4));
    bool audio = audioMode();
    audioEditor->visible = audio;
    if (audio) {
        keys->visible = lanes->visible = ruler->visible = grid->visible = false;
        values->visible = expression->visible = clipLane->visible = lowerButton->visible = laneBar->visible = false;
        laneDivider->visible = clipLaneStrip->visible = noteCurveStrip->visible = false;
        stripHeight = 0;
        timeMap->visible = curveView->visible = false; // a playhead's lower pane belongs to the notes
        audioEditor->box = rack::math::Rect(0, header, box.size.x, std::max(0.f, box.size.y - header));
        audioEditor->clip = source.clip;
    } else {
        // Hidden, it still steps: a real (empty) size, never Rack's infinite default (DECISIONS §181).
        audioEditor->box = rack::math::Rect(0, header, 0, 0);
        ruler->visible = grid->visible = true;
        if (TesseraModule* m = ctx.module(); m && m->heardTakeClip().valid())
            m->setHeardTake(ClipId(), -1);
    }
    // The clip chip first, sized to its words, after the pane's switch; the toolbar fills from the right.
    placeClipChip(ctx, clipChip, source.clip, box.size.x - headerLeft);
    clipChip->box.pos.x += headerLeft;
    layoutToolbar(kPaneHeader);
}

bool PianoRollView::audioMode() {
    const Clip* c = clip();
    return c && c->audio;
}

bool PianoRollView::anyNoteInView() {
    const Clip* c = clip();
    if (!c || c->notes.empty())
        return true;
    for (const Note& n : c->notes) {
        if (double(n.end()) <= viewport.time.left() || double(n.start) >= viewport.time.right() ||
            !pitch.shown(n.pitch))
            continue;
        double y = pitch.pitchToY(n.pitch);
        if (y + pitch.rowHeight() > 0 && y < pitch.viewHeight())
            return true;
    }
    return false;
}

void PianoRollView::rememberClipView() {
    if (!shownClip.valid() || audioMode())
        return;
    EditorState& state = ctx.state();
    ClipView view;
    view.time = viewport.time.destination();
    view.pitch = pitch.state();
    view.pitchHeight = pitch.viewHeight();
    view.automation = state.lowerLane == kClipAutomationLane;
    view.lane = state.noteLane;
    if (state.noteCurve.clip == shownClip) {
        view.curve = state.noteCurve.curve;
        view.curves = state.noteCurve.editing;
        view.curvesInLane = curveLaneFocus;
    }
    state.rememberClipView(shownClip, view);
}

bool PianoRollView::recallClipView() {
    EditorState& state = ctx.state();
    auto it = state.clipViews.find(shownClip.value);
    if (it == state.clipViews.end())
        return false;
    const ClipView& view = it->second;
    // Only the two lanes every clip has: a curve or a time map belongs to its track and stays where it was opened.
    bool lanePicked = laneAsked || state.lowerLane != lowerLaneSeen || state.noteLane != noteLaneSeen;
    if (!lanePicked && (state.lowerLane == 0 || state.lowerLane == kClipAutomationLane)) {
        state.lowerLane = view.automation ? kClipAutomationLane : 0;
        state.noteLane = view.lane;
        lastNoteLane = view.lane; // the lane came back by itself: only a curve picked by hand opens on the notes
        curveLaneFocus = view.curvesInLane;
    }
    viewport.time.restore(view.time);
    double shift = view.pitchHeight > 0 ? (view.pitchHeight - pitch.viewHeight()) / 2 / view.pitch.rowHeight : 0;
    pitch.restore({view.pitch.top + shift, view.pitch.rowHeight});
    return anyNoteInView();
}

void PianoRollView::applyZoomLimits() {
    double width = std::max(1.f, grid->box.size.x);
    Tick beat = ticksPerBeat(source.timeSig());
    viewport.time.setViewWidth(width);
    // Zoom out until the whole clip fits (or 2 px per beat); zoom in until a 1/16 fills the view.
    double minPpt = std::min(kMinPxPerBeat / double(beat), width / source.contentEnd());
    viewport.time.setZoomLimits(minPpt, width / double(kPpq / 4));
    viewport.time.setContentEnd(source.contentEnd());
}

void PianoRollView::step() {
    TesseraModule* m = ctx.module();
    if (m) {
        EditorState& state = ctx.state();
        const Song& song = m->song();
        if (!song.findTrack(state.selectedTrack) && !song.tracks.empty())
            state.selectedTrack = song.tracks.front().id;
        // Leaving a clip lane or the notes' curve any way at all keeps its live shape (a zoomed hit keeps its own
        // when it is left).
        // Only the editor in use decides: the in-panel one runs behind the full editor.
        bool drives = ctx.drivesView();
        if (drives && state.liveShape && state.liveShape->owner.clip.valid() && !editingCurve() &&
            !curveFocus().valid())
            AutomationEditor::keepShape(ctx);
        const Track* t = track();
        source.clip = t ? clipActions::shownClip(ctx, *t) : ClipId();
        source.track = t ? t->id : TrackId();
        const Clip* shown = clip();
        // A clip lane asked for by its ID (a new one, a device knob's) is shown as what it moves, so the view stays
        // on that when another clip opens.
        laneAsked = false;
        if (shown)
            if (const AutomationEnvelope* asked =
                    findLane(song, LaneOwner::ofClip(shown->id), AutomationId(state.lowerLane))) {
                state.showClipControl(*asked);
                laneAsked = true;
            }
        clipLane->visible = shown && !shown->audio && state.lowerLane == kClipAutomationLane;
        AutomationId laneShown =
            clipLane->visible ? clipAutomation::prepareLane(ctx, source.track, shown->id) : AutomationId();
        if (clipLane->visible && laneShown != clipLane->lane)
            clipLane->leaveLane();
        clipLane->lane = laneShown;
        // With the lane in use, its toolbox stays up from one clip or control to the next.
        if (drives && laneShown.valid() && state.clipLaneFocus)
            AutomationEditor::editLane(ctx, LaneOwner::ofClip(shown->id), laneShown);
        bool curveShown = ctx.state().lowerLane == kCurveLane && curveView->hasCurve();
        bool mapShown = curveShown || (ctx.state().lowerLane == kTimeMapLane && timeMap->device());
        if (source.clip != pointsClip || state.tool != pointsTool) {
            curvePoints.clear();
            pointsClip = source.clip;
            pointsTool = state.tool;
        }
        // A note curve the track doesn't have (deleted, or another track shown) gives way to Velocity.
        if (int slot = curveSlotOf(ctx.state().noteLane); slot >= 0 && !(t && findNoteCurve(*t, slot)))
            ctx.state().noteLane = NoteLane::Velocity;
        NoteLane noteLane = ctx.state().noteLane;
        std::optional<expr::Curve> curve = curveOf(noteLane);
        // The curve on the notes: it belongs to this clip, a note curve the track lost goes, and the lower pane
        // picking a curve shows it on the notes too, with its toolbox (docs/design/CURVES.md step 4).
        NoteCurvePick& pick = state.noteCurve;
        if (pick.clip != source.clip)
            noteCurveActions::openClip(ctx, source.clip);
        if (!pick.partNotes.empty() && pick.partNotes != noteCurveActions::reached(ctx)) {
            pick.part = curveEdits::Part();
            pick.partNotes.clear();
        }
        pick.track = source.track;
        if (pick.curve)
            if (int slot = expr::slotOf(*pick.curve); slot >= 0 && !(t && findNoteCurve(*t, slot))) {
                if (pick.editing)
                    state.tool = pick.noteTool;
                pick.curve.reset();
                pick.editing = false;
            }
        if (noteLane != lastNoteLane) {
            bool first = !lastNoteLane;
            lastNoteLane = noteLane;
            if (drives && !first && curve && state.lowerLane == 0 && !drumMode() && pick.curve != curve)
                editNoteCurve(*curve);
        }
        // Drum hits show their curves as one value each (stems); double-clicking a stem zooms onto its curve.
        std::optional<fields::Field> drumValues = drumValueField();
        bool focused = curveFocus().valid();
        if (!focused && state.curveFocusNote.valid())
            focusCurve(NoteId()); // the hit, its clip or the lane went away
        expression->visible = !clipLane->visible && !mapShown && curve && (!drumValues || focused);
        values->visible = !clipLane->visible && !mapShown && (!curve || (drumValues && !focused));
        timeMap->visible = mapShown && !curveShown;
        curveView->visible = curveShown;
        // The lower pane's curve editors share one picked part: it goes when neither shows, and a shape still live
        // on a Curve modulator that is no longer shown is kept.
        if (drives && !curveShown && !focused) {
            state.canvasPart = curveEdits::Part();
            if (state.liveShape && state.liveShape->modulator.valid())
                AutomationEditor::keepShape(ctx);
        }
        if (curve)
            expression->curve = *curve;
        values->field = drumValues ? *drumValues : fieldOf(noteLane);
        lowerButton->setText(curveShown          ? curveView->title()
                             : mapShown          ? "Time map"
                             : clipLane->visible ? (state.pendingLane ? shortLaneName(state.pendingLane->lane.name)
                                                                      : std::string("Automation"))
                                                 : noteLaneName(t, noteLane));

        bool stepOn = state.stepInput && shown;
        if (stepOn && !stepWasOn)
            stepper.start(*this);
        if (stepOn)
            stepper.update(*this);
        stepWasOn = stepOn;

        layout();
        bool sized = grid->box.size.x > kMinViewSize && grid->box.size.y > kMinViewSize;
        if (!sized) {
            EditorPane::step();
            return;
        }
        applyZoomLimits();
        pitch.setViewHeight(grid->box.size.y);
        updateRows();

        // The other editor's notes view may be taller: stay centred on the same rows.
        auto followOtherEditor = [&] {
            viewport.time.restore(state.detail);
            double shift = state.pitchViewHeight > 0 && state.pitch.rowHeight > 0
                               ? (state.pitchViewHeight - pitch.viewHeight()) / 2 / state.pitch.rowHeight
                               : 0;
            pitch.restore({state.pitch.top + shift, state.pitch.rowHeight});
        };
        if (!restored) {
            restored = true;
            shownClip = source.clip;
            shownDrum = drumMode();
            if (state.detail.pxPerTick > 0) {
                followOtherEditor();
                // The saved view may belong to another clip or a bigger window: never open on empty rows.
                if (drives && !anyNoteInView())
                    grid->zoomToFit();
            } else if (drives) {
                grid->zoomToFit();
            }
        } else if (source.clip != shownClip || drumMode() != shownDrum) {
            // Opening another clip scrolls to its notes, not to C0 (EDITOR_UX §0); a drum track opens on its lanes.
            // One opened before comes back as it was left.
            bool other = source.clip != shownClip;
            shownClip = source.clip;
            preview.reset();
            if (drives && !(other && recallClipView()))
                grid->zoomToFit();
        }
        shownDrum = drumMode();

        if (drives)
            keepHitRowInView();
        double now = EditorContext::now();
        viewport.time.step(lastStep > 0 ? now - lastStep : 0);
        pitch.step(lastStep > 0 ? now - lastStep : 0);
        lastStep = now;

        if (drives) {
            // Playheads read the clip in their own places, so no one position is worth following: the view would
            // jump each time the clip's own position wraps or moves.
            const Track* t = track();
            bool byPlayheads = t && activePlayheads(*t, clip()) != nullptr;
            if (m->playing() && !ctx.followPaused() && !byPlayheads)
                if (auto left = followScroll(state.follow, source.playhead(), viewport.time))
                    viewport.time.scrollTo(*left);
            state.detail = viewport.time.state();
            state.pitch = pitch.state();
            state.pitchViewHeight = pitch.viewHeight();
            rememberClipView();
            lowerLaneSeen = state.lowerLane;
            noteLaneSeen = state.noteLane;
        } else if (state.detail.pxPerTick > 0) {
            followOtherEditor();
        }
    }
    EditorPane::step();
}

// ---- Drawing ------------------------------------------------------------------------------------------------

void PianoRollView::draw(const DrawArgs& args) {
    NVGcontext* vg = args.vg;
    const theme::Palette& c = theme::colors();
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, c.bg1);
    nvgFill(vg);
    drawHeader(vg);

    EditorPane::draw(args);
    // Whether the next take records into the clip lane shown below, as the track header marks its lanes.
    TesseraModule* m = ctx.module();
    const Clip* shown = clip();
    if (m && shown && clipLane->visible && lowerButton->visible)
        if (const AutomationEnvelope* lane = findLane(m->song(), LaneOwner::ofClip(shown->id), clipLane->lane)) {
            LaneRecordState state =
                laneRecordState(m->song(), LaneOwner::ofClip(shown->id), *lane, m->autoRecInputs(), nullptr);
            const rack::math::Rect& b = lowerButton->box;
            drawLaneRecordMark(vg, rack::math::Vec(b.getRight() - 7, b.pos.y + 7), state);
        }
}

void PianoRollView::drawHeader(NVGcontext* vg) {
    const theme::Palette& c = theme::colors();
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    float h = theme::metrics::kPaneHeader;
    // What the chip doesn't say, where there is room: the clip's length and what plays it, how much of it the timeline
    // plays, and the selection.
    std::string text;
    if (const Clip* shown = clip()) {
        text = clipActions::statusText(ctx, shown->id);
        if (const ArrangerClip* a = source.instance()) {
            double bars = double(a->length) / double(ticksPerBar(m->song().timeSig));
            char on[48];
            snprintf(on, sizeof(on),
                     std::fabs(bars - std::round(bars)) < 1e-6 ? "%.0f bar%s on the timeline"
                                                               : "%.2f bar%s on the timeline",
                     bars, std::fabs(bars - 1) < 1e-6 ? "" : "s");
            text += std::string("  ·  ") + on;
        }
    }
    size_t selected = selectedIds().size();
    if (selected > 0)
        text += (text.empty() ? "" : "  ·  ") + countNotes(selected) + " selected";
    float x = statusLeft;
    draw::TextStyle status{theme::fonts::ui(), theme::metrics::kTextUi, c.text2, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE};
    if (!text.empty() && toolbarLeft - x - 8 >= 40)
        draw::text(vg, status, x, h / 2, draw::ellipsize(vg, status, text, toolbarLeft - x - 8));

    nvgBeginPath(vg);
    nvgRect(vg, 0, h - 1, box.size.x, 1);
    nvgFillColor(vg, c.line0);
    nvgFill(vg);
}

void PianoRollView::appendViewItems(rack::ui::Menu* menu) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    EditorContext* c = &ctx;
    const EditorState& state = ctx.state();
    std::string ghosts = "Off";
    if (state.ghosts == GhostSource::OtherClips)
        ghosts = "Other clips";
    else if (state.ghosts == GhostSource::AllTracks)
        ghosts = "All tracks";
    else if (state.ghosts == GhostSource::Track)
        if (const Track* g = m->song().findTrack(state.ghostTrack))
            ghosts = g->name;
    menu->addChild(menus::submenu(icons::kNotes, "Ghost notes", ghosts, [c](rack::ui::Menu* sub) {
        TesseraModule* mod = c->module();
        if (!mod)
            return;
        auto item = [&](std::string name, GhostSource source, TrackId track = TrackId()) {
            sub->addChild(menus::check(
                name, "",
                [c, source, track] {
                    return c->state().ghosts == source &&
                           (source != GhostSource::Track || c->state().ghostTrack == track);
                },
                [c, source, track] {
                    c->state().ghosts = source;
                    c->state().ghostTrack = track;
                }));
        };
        item("Off", GhostSource::None);
        item("Other clips on this track", GhostSource::OtherClips);
        item("All instrument tracks", GhostSource::AllTracks);
        sub->addChild(menus::separator());
        for (const Track& t : mod->song().tracks)
            if (t.id != c->state().selectedTrack)
                item(t.name, GhostSource::Track, t.id);
    }));
    auto flag = [c, menu](std::string text, std::string right, bool EditorState::* field) {
        menu->addChild(menus::check(
            text, right, [c, field] { return c->module() && c->state().*field; },
            [c, field] { c->state().*field = !(c->state().*field); }));
    };
    flag("Show chance and repeats on notes", "", &EditorState::noteBadges);
    // Global: every note and key name in Tessera, saved with the plugin's settings like the colour scheme.
    menu->addChild(menus::toggle(
        nullptr, "Name notes with flats (Db, not C#)", "", [] { return accidentals() == Accidentals::Flats; },
        [](bool on) { setAccidentals(on ? Accidentals::Flats : Accidentals::Sharps); }));
    menu->addChild(menus::separator());
    menu->addChild(menus::hint("Follow the playhead (never while playheads play)"));
    auto follow = [c, menu](std::string text, FollowMode mode) {
        menu->addChild(menus::check(
            text, "", [c, mode] { return c->module() && c->state().follow == mode; },
            [c, mode] { c->state().follow = mode; }));
    };
    follow("Off", FollowMode::Off);
    follow("Page by page", FollowMode::Page);
    follow("Scroll smoothly", FollowMode::Continuous);
}

// ---- What is being edited -----------------------------------------------------------------------------------

const Track* PianoRollView::track() {
    TesseraModule* m = ctx.module();
    return m ? m->song().findTrack(ctx.state().selectedTrack) : nullptr;
}

uint32_t PianoRollView::noteColor() {
    const Track* t = track();
    const Clip* shown = clip();
    uint32_t trackColor = t ? t->color : theme::kNoTrackColor;
    return shown ? shown->shownColor(trackColor) : trackColor;
}

bool PianoRollView::drumMode() {
    const Track* t = track();
    return t && t->type == TrackType::Drum && ctx.state().drumLanes;
}

const DrumLane* PianoRollView::laneOf(int pitchValue) {
    const Track* t = track();
    if (!t || !drumMode())
        return nullptr;
    int lane = laneOfPitch(t->drumLanes, pitchValue);
    return lane >= 0 ? &t->drumLanes[size_t(lane)] : nullptr;
}

const Clip* PianoRollView::clip() {
    TesseraModule* m = ctx.module();
    return m ? m->song().findClip(source.clip) : nullptr;
}

const NoteList& PianoRollView::committedNotes() {
    static const NoteList none;
    const Clip* c = clip();
    if (!c)
        return none;
    if (!editsPitchLine())
        return c->notes;
    return committedLines(*c);
}

const NoteList& PianoRollView::committedLines(const Clip& c) {
    uint64_t revision = ctx.module()->songRevision();
    if (lineClip != c.id || lineRevision != revision) {
        lineClip = c.id;
        lineRevision = revision;
        lineNotes = ties::glidesAsCurves(c.notes);
    }
    return lineNotes;
}

const NoteList& PianoRollView::pitchLines() {
    const Clip* c = clip();
    if (!c)
        return committedNotes();
    if (!preview)
        return committedLines(*c);
    previewLines = ties::glidesAsCurves(*preview);
    return previewLines;
}

const NoteList& PianoRollView::tiedNotes() {
    const Clip* c = clip();
    return preview || bendMode() || !c ? notes() : c->notes;
}

bool PianoRollView::editsPitchLine() {
    const EditorState& s = ctx.state();
    return !drumMode() && (bendMode() || (s.lowerLane == 0 && s.noteLane == NoteLane::Pitch));
}

const NoteList& PianoRollView::notes() { return preview ? *preview : committedNotes(); }

IdSet PianoRollView::selectedIds() {
    const NoteSelection& s = ctx.state().selection;
    return s.clip == source.clip ? s.notes : IdSet{};
}

bool PianoRollView::isSelected(NoteId id) {
    const NoteSelection& s = ctx.state().selection;
    return s.clip == source.clip && s.contains(id);
}

uint8_t PianoRollView::drawChannel() {
    IdSet ids = selectedIds();
    int shared = 0;
    for (const Note& n : committedNotes()) {
        if (!ids.count(n.id))
            continue;
        if (shared != 0 && shared != n.channel)
            return ctx.state().lastChannel;
        shared = n.channel;
    }
    return shared != 0 ? uint8_t(shared) : ctx.state().lastChannel;
}

void PianoRollView::select(IdSet ids) { ctx.state().selection = NoteSelection{source.clip, std::move(ids)}; }

// ---- Editing ------------------------------------------------------------------------------------------------

void PianoRollView::setPreview(NoteList notes) {
    // Ties stay on their notes during the drag, as they will once it is done.
    preview = ties::keepLines(committedNotes(), std::move(notes));
}

void PianoRollView::toggleTie() {
    IdSet ids = selectedIds();
    if (ids.empty() || drumMode())
        return;
    NoteList before = committedNotes();
    if (ties::allTied(before, ids)) {
        size_t n = 0;
        for (const Note& note : before)
            n += note.tied && ids.count(note.id) ? 1 : 0;
        commit("Untie " + countNotes(n), before, ties::untie(before, ids, true));
        return;
    }
    IdSet tied;
    NoteList after = ties::tie(before, ids, &tied);
    if (tied.empty()) {
        ctx.toast("Nothing to tie: a note ties to the one before it, at most 1/16 apart, on its channel");
        return;
    }
    commit("Tie " + countNotes(tied.size()), before, after);
}

void PianoRollView::commit(const std::string& name, const NoteList& before, const NoteList& after,
                           std::optional<IdSet> selectAfter) {
    TesseraModule* m = ctx.module();
    if (!m)
        return;
    NoteSelection selection{source.clip, {}};
    if (selectAfter) {
        selection.notes = *selectAfter;
    } else {
        // Keep the current selection, minus notes that no longer exist.
        IdSet present = edits::idsOf(after);
        for (NoteId id : selectedIds())
            if (present.count(id))
                selection.notes.insert(id);
    }
    CommandPtr command = editNotes(m->song(), name, source.clip, before, after);
    if (command)
        m->perform(std::move(command), selection);
    else
        ctx.state().selection = selection;
}

double PianoRollView::snapStep() { return tessera::snapStep(ctx.state().snap, viewport.time.pxPerTick(), timeSig()); }

double PianoRollView::drawStep(int pitchValue) {
    const SnapSetting& snap = ctx.state().snap;
    if (snap.enabled && snap.adaptive)
        if (const DrumLane* lane = laneOf(pitchValue); lane && lane->stepLength > 0)
            return double(lane->stepLength);
    return snapStep();
}

NoteId PianoRollView::newNoteId() { return ctx.module()->newId<NoteId>(); }

void PianoRollView::audition(int pitchValue, float velocityValue) {
    TesseraModule* m = ctx.module();
    const Track* t = track();
    if (m && t && ctx.state().audition)
        m->audition(t->id, pitchValue, velocityValue, true, kAuditionSeconds);
}

void PianoRollView::auditionOn(int pitchValue, float velocityValue) {
    TesseraModule* m = ctx.module();
    if (const Track* t = track(); m && t)
        m->audition(t->id, pitchValue, velocityValue, true);
}

void PianoRollView::auditionOff(int pitchValue) {
    TesseraModule* m = ctx.module();
    if (const Track* t = track(); m && t)
        m->audition(t->id, pitchValue, 0, false);
}

void PianoRollView::createClip(double at) {
    if (const Track* t = track(); ctx.module() && t)
        clipActions::createWherePlayed(ctx, t->id, at);
}

void PianoRollView::openLowerMenu(bool withNoteLanes) {
    TesseraModule* m = ctx.module();
    const Clip* shown = clip();
    if (!m)
        return;
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    const Track* t = track();
    auto noteLaneItem = [&](NoteLane lane) {
        menu->addChild(menus::check(
            noteLaneName(t, lane), "", [c, lane] { return c->state().lowerLane == 0 && c->state().noteLane == lane; },
            [c, lane] { noteCurveActions::showLane(*c, lane); }));
    };
    if (withNoteLanes) {
        menu->addChild(menus::label("Note values"));
        for (NoteLane lane :
             {NoteLane::Velocity, NoteLane::Release, NoteLane::Chance, NoteLane::Repeats, NoteLane::Micro})
            noteLaneItem(lane);
        menu->addChild(menus::separator());
        menu->addChild(menus::label(drumMode() ? "Hit values (one per hit, or a curve)"
                                               : "Note expression (curves inside each note)"));
        for (NoteLane lane : {NoteLane::Pitch, NoteLane::Timbre, NoteLane::Pressure})
            noteLaneItem(lane);
        // The track's own note curves, each on an AUTO channel (docs/DECISIONS.md §212).
        if (t) {
            for (const NoteCurveDef& curve : t->noteCurves)
                noteLaneItem(curveLane(curve.slot));
            TrackId trackId = t->id;
            auto* add = menus::item(icons::kAdd, "Add note curve", "",
                                    [c, trackId] { trackActions::addNoteCurve(*c, trackId); });
            add->disabled = int(t->noteCurves.size()) >= kMaxNoteCurves;
            menu->addChild(add);
            int slot = ctx.state().lowerLane == 0 ? curveSlotOf(ctx.state().noteLane) : -1;
            if (const NoteCurveDef* shownCurve = slot >= 0 ? findNoteCurve(*t, slot) : nullptr) {
                menu->addChild(menus::separator());
                menu->addChild(menus::label(shownCurve->name));
                trackActions::appendNoteCurveItems(menu, ctx, trackId, slot);
            }
        }
    }
    if (!shown)
        return;
    if (timeMap->device()) {
        if (withNoteLanes)
            menu->addChild(menus::separator());
        menu->addChild(menus::check(
            icons::kMotion, "Time map (playheads)", "", [c] { return c->state().lowerLane == kTimeMapLane; },
            [c] { c->state().lowerLane = kTimeMapLane; }));
    }
    // Curve modulators this track hears (its own, its devices', the song's); a new one starts from a knob's label or
    // the modulator list.
    bool curveHeading = false;
    forEachModulator(ctx.module()->song(), [&](const Modulator& mod, const ModulatorPlace& place) {
        if (mod.type != ModulatorType::Curve || (place.level != ModLevel::Song && place.track != source.track))
            return;
        if (!curveHeading) {
            menu->addChild(menus::separator());
            menu->addChild(menus::label("Curves"));
            curveHeading = true;
        }
        uint64_t id = mod.id.value;
        menu->addChild(menus::check(
            mod.name, "", [c, id] { return c->state().lowerLane == kCurveLane && c->state().curveModulator == id; },
            [c, id] { deviceActions::showCurve(*c, ModulatorId(id)); }));
    });
    ClipId clipId = shown->id;
    if (withNoteLanes)
        menu->addChild(menus::separator());
    menu->addChild(menus::label("Clip automation"));
    TrackId trackId = source.track;
    std::vector<ClipControl> controls = clipAutomation::controls(ctx, trackId, clipId);
    for (const ClipControl& control : controls) {
        AutomationEnvelope like = control.like;
        menu->addChild(menus::check(
            like.name, control.curved ? "automated" : "",
            [c, like] {
                const EditorState& now = c->state();
                return now.lowerLane == kClipAutomationLane && now.pendingLane &&
                       sameTarget(now.pendingLane->lane, like);
            },
            [c, control] { clipAutomation::showControl(*c, control); }));
    }
    if (!controls.empty())
        menu->addChild(menus::separator());
    menu->addChild(menus::item(icons::kTurnKnob, "Map a knob…", "", [c, trackId] {
        if (TesseraModule* m = c->module())
            m->startLearnForClip(trackId);
    }));
    menu->addChild(menus::submenu(icons::kMidi, "Add MIDI control", "", [c, trackId, clipId](rack::ui::Menu* sub) {
        trackActions::appendMidiLaneItems(sub, *c, trackId, LaneOwner::ofClip(clipId));
    }));
}

std::vector<NoteLane> PianoRollView::lowerNoteLanes() {
    std::vector<NoteLane> out = {NoteLane::Velocity, NoteLane::Release, NoteLane::Chance, NoteLane::Repeats,
                                 NoteLane::Micro,    NoteLane::Pitch,   NoteLane::Timbre, NoteLane::Pressure};
    if (const Track* t = track())
        for (const NoteCurveDef& curve : t->noteCurves)
            out.push_back(curveLane(curve.slot));
    return out;
}

std::string PianoRollView::lowerLaneName(NoteLane lane) { return noteLaneName(track(), lane); }

void PianoRollView::openCurveTools(NoteId under, Tick at, std::function<void()> deletePoint,
                                   std::function<void()> addPoint) {
    EditorContext* c = &ctx;
    rack::ui::Menu* menu = menus::open();
    Tick bar = ticksPerBar(timeSig());
    // A shape with nothing picked goes on the note under the pointer alone (never the rest of its chord), or on the
    // bar there.
    CurveMenu about;
    const Track* t = track();
    std::optional<expr::Curve> shown = notesCurve();
    about.name = shown ? curveName(t, *shown) : "";
    about.color = noteColor();
    ShapeSpot& spot = about.spot;
    spot.name = !noteCurveActions::reached(ctx).empty() ? "selected notes" : under.valid() ? "this note" : "this bar";
    spot.pick = [this, c, under, at, bar] {
        if (!noteCurveActions::reached(*c).empty())
            return;
        if (under.valid())
            select({under});
        else
            c->state().noteCurve.part = curveEdits::Part{at / bar * bar, at / bar * bar + bar};
    };
    appendCurveTitle(menu, noteCurveTools->actions(), about);
    appendCurveTools(menu, ctx, noteCurveTools->actions(), about);
    if (deletePoint)
        menu->addChild(menus::item(icons::kDelete, "Delete point", "double-click", deletePoint));
    if (addPoint)
        menu->addChild(menus::item(icons::kAdd, "Add point", "double-click", addPoint));
}

// ---- Key and scale tools -----------------------------------------------------------------------------------

Scale PianoRollView::scale() {
    TesseraModule* m = ctx.module();
    if (!m)
        return Scale();
    const Song& song = m->song();
    const Clip* c = clip();
    // While the key picker is open it shows its choice here first.
    const KeyPreview& preview = ctx.state().keyPreview;
    if (preview.active) {
        std::optional<ScaleRef> own = c ? c->scaleOverride : std::nullopt;
        if (c && preview.clip == c->id)
            own = preview.clipKey;
        return resolveScale(own ? *own : preview.song, song.customScales);
    }
    return c ? clipScale(song, *c) : resolveScale(song.scale, song.customScales);
}

bool PianoRollView::inputHeld(int pitch) {
    TesseraModule* m = ctx.module();
    if (!m)
        return false;
    const Track* t = track();
    bool drum = t && t->type == TrackType::Drum;
    return drum ? m->heldInput().cameIn(pitch) : m->heldInput().plays(pitch);
}

bool PianoRollView::keyActive() {
    const Track* t = track();
    return t && t->type == TrackType::Instrument && !scale().chromatic();
}

bool PianoRollView::highlightKey() { return ctx.module() && ctx.state().scaleHighlight && keyActive(); }

bool PianoRollView::snapToKey() { return ctx.module() && ctx.state().scaleSnap && keyActive(); }

int PianoRollView::stepPitch(int pitchValue, int rows, bool chromatic) {
    if (rows == 0)
        return pitchValue;
    if (snapToKey() && !chromatic)
        return scale().stepBy(pitchValue, -rows);
    return pitch.stepRows(pitchValue, rows);
}

NoteList PianoRollView::stepPitches(const NoteList& notes, const IdSet& ids, int rows, bool chromatic) {
    if (rows == 0)
        return notes;
    if (snapToKey() && !chromatic)
        return edits::stepInScale(notes, ids, scale(), -rows);
    if (pitch.folded()) {
        // Copy the axis: the preview must not depend on the live one changing under it.
        PitchAxis axis = pitch;
        return edits::mapPitches(notes, ids, [&axis, rows](int p) { return axis.stepRows(p, rows); });
    }
    return edits::move(notes, ids, 0, -rows);
}

int PianoRollView::placePitch(int pitchValue, bool chromatic) {
    return snapToKey() && !chromatic ? scale().snap(pitchValue) : pitchValue;
}

std::vector<int> PianoRollView::stampPitches(int root) {
    const Track* t = track();
    if (ctx.module() && ctx.state().chord.on() && t && t->type == TrackType::Instrument) {
        // Folded or snapped to the key, chords are stacked in the key's steps (a major triad is two rows and two).
        bool inKey = keyActive() && (ctx.state().scaleFold || ctx.state().scaleSnap);
        std::vector<int> chord = chordPitches(root, ctx.state().chord, scale(), inKey);
        if (!chord.empty())
            return chord;
    }
    return {root};
}

void PianoRollView::updateRows() {
    std::vector<int> shown;
    const Track* t = track();
    if (drumMode()) {
        // The lanes in their own order, then a row for each note on no lane, so nothing is hidden.
        for (const DrumLane& lane : t->drumLanes)
            shown.push_back(lane.pitch);
        std::vector<int> others;
        for (const Note& n : committedNotes())
            if (laneOfPitch(t->drumLanes, n.pitch) < 0)
                others.push_back(n.pitch);
        std::sort(others.rbegin(), others.rend());
        shown.insert(shown.end(), others.begin(), others.end());
        pitch.setFooterRows(int(t->drumLanes.size()) < kMaxDrumLanes ? 1 : 0);
        pitch.setRows(shown);
        return;
    }
    pitch.setFooterRows(0);
    if (ctx.state().scaleFold && t) {
        if (keyActive()) {
            Scale s = scale();
            for (int p = 0; p < PitchAxis::kRows; p++)
                if (s.inScale(p))
                    shown.push_back(p);
        }
        // Notes off the folded rows keep a row of their own, so folding never hides a note.
        if (!shown.empty())
            for (const Note& n : committedNotes())
                shown.push_back(n.pitch);
    }
    pitch.setShownPitches(shown);
}

// ---- Keyboard -----------------------------------------------------------------------------------------------

void PianoRollView::notePress(rack::math::Vec pos) {
    curvePaneFocus = curveView->visible && curveView->box.contains(pos);
}

bool PianoRollView::handleAction(Action action) {
    if (audioMode() && audioEditor->handleAction(action))
        return true;
    if (curvePaneFocus && curveView->visible && curveView->handleAction(action))
        return true;
    if (curveFocus().valid() && expression->visible && expression->handleAction(action))
        return true;
    if (ctx.state().clipLaneFocus && clipLane->visible && clipLane->handleAction(action))
        return true;
    // With no other curve open here, a Curve modulator's drawing takes the toolbox's keys without a click in it first.
    if (isCurveAction(action) && !editingNoteCurve())
        return curveView->visible && curveView->handleAction(action);
    // While the curve on the notes is edited, the editing keys act on it: they never move, cut or delete notes.
    if (editingNoteCurve()) {
        if (runCurveShortcut(ctx, noteCurveTools->actions(), action))
            return true;
        bool picked = !ctx.state().noteCurve.part.empty() || !selectedIds().empty() || !pickedCurvePoints().empty();
        switch (action) {
        case Action::Quantize:
            changeNoteCurve(curveEdits::Change::Quantize);
            return true;
        case Action::Copy:
            if (picked)
                copyNoteCurve();
            return true;
        case Action::Paste:
        case Action::PasteAtMouse:
            if (!ctx.state().copiedShape.empty())
                pasteNoteCurve();
            return true;
        case Action::Cut:
        case Action::Duplicate:
        case Action::PasteAtOriginalTime:
            return true;
        case Action::Delete:
            if (!curvePoints.empty() && pointsCurve == notesCurve())
                break; // picked points go first, below
            if (picked)
                noteCurveActions::change(ctx, curveEdits::Change::Clear, snapStep());
            return true;
        default:
            break;
        }
    }
    switch (action) {
    case Action::ToggleDrumView: {
        const Track* t = track();
        if (!t || t->type != TrackType::Drum)
            return false;
        ctx.state().drumLanes = !ctx.state().drumLanes;
        return true;
    }
    case Action::GoToStart:
        grid->glide([this] { viewport.time.scrollTo(double(source.loopStart())); });
        return true;
    case Action::GoToEnd:
        grid->glide([this] { viewport.time.scrollTo(double(source.loopEnd()) - viewport.time.visibleTicks() * 0.8); });
        return true;
    case Action::LoopToSelection: {
        // The clip's loop covers the selected notes, out to the grid, and the clip loops.
        IdSet ids = selectedIds();
        if (!clip() || ids.empty() || source.loopLocked())
            return false;
        Tick from = std::numeric_limits<Tick>::max(), to = 0;
        for (const Note& n : committedNotes())
            if (ids.count(n.id)) {
                from = std::min(from, n.start);
                to = std::max(to, n.end());
            }
        Tick step = std::max<Tick>(ruler->snapStep(), 1);
        from = std::max<Tick>(0, from / step * step);
        to = (to + step - 1) / step * step;
        if (to <= from)
            return false;
        source.setLoop(from, to);
        if (!source.loopOn())
            source.toggleLoop();
        return true;
    }
    default:
        if (clip() && editAction(action))
            return true;
        return grid->handleAction(action);
    }
}

void PianoRollView::editSelection(const std::string& name,
                                  const std::function<NoteList(const NoteList&, const IdSet&)>& change) {
    IdSet ids = selectedIds();
    if (ids.empty())
        return;
    NoteList before = committedNotes();
    NoteList after = edits::resolveOverlaps(change(before, ids), ids);
    commit(name + " " + countNotes(ids.size()), before, after);
}

bool PianoRollView::editAction(Action action) {
    if (ctx.state().stepInput) {
        switch (action) {
        case Action::NudgeRight:
            stepper.rest(*this);
            return true;
        case Action::NudgeBarRight:
            stepper.tie(*this);
            return true;
        case Action::NudgeLeft:
            stepper.back(*this);
            return true;
        case Action::Delete:
            stepper.undoStep(*this);
            return true;
        default:
            break;
        }
    }
    switch (action) {
    case Action::Tie:
        toggleTie();
        return true;
    case Action::Quantize:
        transformMenu::quantizeNow(*this);
        return true;
    case Action::QuantizeDialog:
        transformMenu::openQuantize(*this);
        return true;
    default:
        break;
    }
    double grid = snapStep() > 0 ? snapStep() : double(kPpq / 16);
    Tick gridTicks = std::max<Tick>(1, Tick(std::llround(grid)));
    Tick bar = ticksPerBar(timeSig());
    // One grid step from where the selection starts (or ends), so on a tuplet grid, whose step is a fraction of a
    // tick, the notes land on its lines; the others keep their distance from the first.
    auto gridMove = [&](bool fromEnd, int direction) -> Tick {
        auto [lo, hi] = edits::span(committedNotes(), selectedIds());
        Tick at = fromEnd ? hi : lo;
        return direction > 0 ? nextGridLine(at, grid) - at : gridLineBefore(double(at - 1), grid) - at;
    };
    auto auditionSelection = [&] {
        for (const Note& n : committedNotes())
            if (isSelected(n.id)) {
                audition(n.pitch, n.velocity);
                break;
            }
    };
    auto moveBy = [&](const char* verb, Tick dt, int dp) {
        editSelection(verb, [=](const NoteList& n, const IdSet& ids) { return edits::move(n, ids, dt, dp); });
        if (dp != 0)
            auditionSelection();
    };
    auto stepBy = [&](int rows) {
        editSelection("Transpose",
                      [=](const NoteList& n, const IdSet& ids) { return stepPitches(n, ids, rows, false); });
        auditionSelection();
    };
    auto velocityBy = [&](float dv) {
        editSelection("Change velocity of",
                      [=](const NoteList& n, const IdSet& ids) { return edits::changeVelocity(n, ids, dv); });
    };

    switch (action) {
    case Action::Delete: {
        // Picked curve points go first where curves are being edited: the Bend tool, a strip, or the lower lane.
        // With Select, Delete stays with the notes.
        bool inLane = curveLaneFocus && shownCurve() == pointsCurve;
        bool inGrid = !curveLaneFocus && editingNoteCurve() && notesCurve() == pointsCurve;
        if ((inLane || inGrid) && !curvePoints.empty()) {
            expr::Curve curve = pointsCurve;
            NoteList before = committedNotes(), after = before;
            size_t removed = expr::removePoints(after, curve, curvePoints);
            curvePoints.clear();
            if (removed > 0) {
                commit(removed == 1 ? "Delete curve point" : "Delete " + std::to_string(removed) + " curve points",
                       before, after);
                return true;
            }
        }
        IdSet ids = selectedIds();
        if (ids.empty())
            return true;
        NoteList before = committedNotes(), after;
        for (const Note& n : before)
            if (!ids.count(n.id))
                after.push_back(n);
        commit("Delete " + countNotes(ids.size()), before, after, IdSet{});
        return true;
    }
    case Action::SelectAll:
        curvePoints.clear();
        select(edits::idsOf(committedNotes()));
        return true;
    case Action::SelectNone:
        curvePoints.clear();
        select({});
        return true;
    case Action::SelectInvert: {
        IdSet current = selectedIds(), next;
        for (const Note& n : committedNotes())
            if (!current.count(n.id))
                next.insert(n.id);
        select(next);
        return true;
    }
    case Action::Copy:
        copySelection(false);
        return true;
    case Action::Cut:
        copySelection(true);
        return true;
    case Action::Paste:
        paste(false);
        return true;
    case Action::PasteAtMouse:
        paste(true);
        return true;
    case Action::PasteAtOriginalTime:
        pasteAtOriginalTime();
        return true;
    case Action::Duplicate: {
        IdSet ids = selectedIds();
        if (ids.empty())
            return true;
        NoteList before = committedNotes();
        // Stamp the copy right after the selection, on the grid, so repeated Ctrl+D keeps stamping.
        Tick lo = edits::span(before, ids).first;
        Tick offset = snapPosition(double(lo + edits::duplicateOffset(before, ids, gridTicks, timeSig())), grid) - lo;
        IdSet added;
        NoteList after = edits::duplicate(before, ids, offset, [this] { return newNoteId(); }, &added);
        // Like paste, a copy lands on top of what is there and removes nothing (DECISIONS §191).
        commit("Duplicate " + countNotes(ids.size()), before, after, added);
        return true;
    }
    case Action::TransposeUp:
        stepBy(-1);
        return true;
    case Action::TransposeDown:
        stepBy(1);
        return true;
    case Action::OctaveUp:
        moveBy("Transpose", 0, 12);
        return true;
    case Action::OctaveDown:
        moveBy("Transpose", 0, -12);
        return true;
    case Action::NudgeLeft:
        moveBy("Nudge", gridMove(false, -1), 0);
        return true;
    case Action::NudgeRight:
        moveBy("Nudge", gridMove(false, 1), 0);
        return true;
    case Action::NudgeFineLeft:
        moveBy("Nudge", -std::max<Tick>(1, gridTicks / 10), 0);
        return true;
    case Action::NudgeFineRight:
        moveBy("Nudge", std::max<Tick>(1, gridTicks / 10), 0);
        return true;
    case Action::NudgeBarLeft:
        moveBy("Nudge", -bar, 0);
        return true;
    case Action::NudgeBarRight:
        moveBy("Nudge", bar, 0);
        return true;
    case Action::LengthShorter:
        editSelection("Shorten", [dt = gridMove(true, -1), gridTicks](const NoteList& n, const IdSet& ids) {
            return edits::resizeEnd(n, ids, dt, gridTicks);
        });
        return true;
    case Action::LengthLonger:
        editSelection("Lengthen", [dt = gridMove(true, 1), gridTicks](const NoteList& n, const IdSet& ids) {
            return edits::resizeEnd(n, ids, dt, gridTicks);
        });
        return true;
    case Action::VelocityUp:
        velocityBy(kVelocityStep);
        return true;
    case Action::VelocityDown:
        velocityBy(-kVelocityStep);
        return true;
    case Action::VelocityUpFine:
        velocityBy(kVelocityFineStep);
        return true;
    case Action::VelocityDownFine:
        velocityBy(-kVelocityFineStep);
        return true;
    case Action::CycleLeft:
    case Action::CycleRight:
    case Action::CycleUp:
    case Action::CycleDown:
        cycleSelection(action);
        return true;
    default:
        return false;
    }
}

void PianoRollView::copySelection(bool cut) {
    IdSet ids = selectedIds();
    if (ids.empty())
        return;
    NoteList before = committedNotes();
    const Track* t = track();
    const Clip* shown = clip();
    if (!t || !shown)
        return;
    NoteList picked = edits::pick(before, ids);
    NoteClipboard::get().copy(picked, noteCurveNames(t), pasteNotes::originOf(*t, *shown, picked, source.instance()));
    if (!cut)
        return;
    NoteList after;
    for (const Note& n : before)
        if (!ids.count(n.id))
            after.push_back(n);
    commit("Cut " + countNotes(ids.size()), before, after, IdSet{});
}

void PianoRollView::paste(bool atMouse) {
    NoteClipboard& clipboard = NoteClipboard::get();
    if (clipboard.empty())
        return;
    if (!clip()) { // nothing to place them against: the notes keep their time, in a clip like the one they left
        pasteAtOriginalTime();
        return;
    }
    double at = NAN;
    if (atMouse) {
        rack::math::Vec m = grid->localMouse();
        if (m.x >= 0 && m.x <= grid->box.size.x)
            at = viewport.time.xToTick(m.x);
    }
    if (!std::isfinite(at))
        at = source.playhead();
    if (!std::isfinite(at))
        at = viewport.time.left();
    Tick start = snapPosition(at, snapStep());
    NoteList pasted = clipboard.pasteAt(start, [this] { return newNoteId(); }, track());
    NoteList before = committedNotes();
    NoteList after = before;
    after.insert(after.end(), pasted.begin(), pasted.end());
    std::sort(after.begin(), after.end(), noteOrder);
    IdSet ids = edits::idsOf(pasted);
    // Pasted notes sit on top and remove nothing: moving them away must leave the notes under them (§191).
    commit("Paste " + countNotes(pasted.size()), before, after, ids);
}

void PianoRollView::pasteAtOriginalTime() {
    if (const Track* t = track())
        pasteActions::atOriginalTime(ctx, t->id, source.clip);
}

void PianoRollView::cycleSelection(Action action) {
    const NoteList& notes = committedNotes();
    if (notes.empty())
        return;
    IdSet selected = selectedIds();
    const Note* anchor = nullptr;
    for (const Note& n : notes)
        if (selected.count(n.id)) {
            anchor = &n;
            break;
        }
    const Note* next = nullptr;
    if (!anchor) {
        next = &notes.front();
    } else if (action == Action::CycleRight || action == Action::CycleLeft) {
        // Notes are kept in time order, so the neighbour in the list is the next note in time.
        size_t i = size_t(anchor - notes.data());
        if (action == Action::CycleRight && i + 1 < notes.size())
            next = &notes[i + 1];
        if (action == Action::CycleLeft && i > 0)
            next = &notes[i - 1];
    } else {
        // Up / down: the nearest note above or below, preferring notes that sound at the same time.
        bool up = action == Action::CycleUp;
        double best = 1e18;
        for (const Note& n : notes) {
            int dp = n.pitch - anchor->pitch;
            if ((up && dp <= 0) || (!up && dp >= 0))
                continue;
            bool together = n.start <= anchor->start && anchor->start < n.end();
            double score = (together ? 0 : 1e9) + std::abs(double(n.start - anchor->start)) * 1e3 + std::abs(dp);
            if (score < best) {
                best = score;
                next = &n;
            }
        }
    }
    if (!next)
        return;
    select(IdSet{next->id});
    audition(next->pitch, next->velocity);
}

} // namespace tessera
