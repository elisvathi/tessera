#include "NoteCurveActions.hpp"

#include "../../model/Commands.hpp"
#include "../../model/NoteCurveEdits.hpp"
#include "../../model/NoteCurves.hpp"
#include "../../module/TesseraModule.hpp"
#include "../views/AutomationEditor.hpp"

#include <algorithm>
#include <limits>

namespace tessera::noteCurveActions {

using edits::IdSet;
using edits::NoteList;

namespace {

/// The edited curve, or Pitch when none is picked.
expr::Curve curveOf(EditorContext& ctx) { return ctx.state().noteCurve.curve.value_or(expr::Curve::Pitch); }

} // namespace

void enter(EditorContext& ctx, expr::Curve curve) {
    EditorState& state = ctx.state();
    NoteCurvePick& pick = state.noteCurve;
    if (pick.curve != curve) {
        AutomationEditor::keepShape(ctx);
        pick.part = curveEdits::Part();
    }
    pick.curve = curve;
    if (!pick.editing) {
        pick.editing = true;
        pick.noteTool = state.tool;
        state.tool = Tool::Pointer;
        state.lineTool = false;
    }
    state.clipLaneFocus = false;
}

void leave(EditorContext& ctx) {
    EditorState& state = ctx.state();
    if (!state.noteCurve.editing)
        return;
    AutomationEditor::keepShape(ctx);
    state.noteCurve.editing = false;
    state.noteCurve.part = curveEdits::Part();
    state.armedShape.reset();
    // The pencil picked for a curve would draw notes there.
    state.tool = state.noteCurve.noteTool;
    state.lineTool = false;
}

const Clip* clip(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    return m ? m->song().findClip(ctx.state().noteCurve.clip) : nullptr;
}

const Track* track(EditorContext& ctx) {
    TesseraModule* m = ctx.module();
    return m ? m->song().findTrack(ctx.state().noteCurve.track) : nullptr;
}

float rest(EditorContext& ctx) {
    expr::Curve c = curveOf(ctx);
    return noteCurves::restOf(c, curveRest(track(ctx), c));
}

IdSet reached(EditorContext& ctx) {
    const NoteSelection& s = ctx.state().selection;
    return s.clip == ctx.state().noteCurve.clip ? s.notes : IdSet{};
}

std::string what(EditorContext& ctx) {
    expr::Curve c = curveOf(ctx);
    return c == expr::Curve::Pitch ? "bend" : curveName(track(ctx), c, true);
}

std::string unitText(const Track* track, expr::Curve curve, float unit) {
    char text[32];
    if (curve == expr::Curve::Pitch) {
        snprintf(text, sizeof(text), "%+.1f st",
                 double(noteCurves::fromUnit(curve, unit) - noteCurves::fromUnit(curve, 0)));
    } else if (const NoteCurveDef* d =
                   track && expr::slotOf(curve) >= 0 ? findNoteCurve(*track, expr::slotOf(curve)) : nullptr) {
        snprintf(text, sizeof(text), "%+.2f V", double(unit * (d->rangeMax - d->rangeMin)));
    } else {
        snprintf(text, sizeof(text), "%+.0f%%", double(unit) * 100);
    }
    return text;
}

void commit(EditorContext& ctx, const std::string& name, const NoteList& before, const NoteList& after) {
    TesseraModule* m = ctx.module();
    const Clip* c = clip(ctx);
    if (!m || !c || before == after)
        return;
    CommandPtr command = editNotes(m->song(), name, c->id, before, after);
    if (command)
        m->perform(std::move(command), ctx.state().selection);
}

void edit(EditorContext& ctx, const std::string& name, const noteCurves::Edit& edit) {
    const Clip* c = clip(ctx);
    if (!c)
        return;
    NoteList after =
        noteCurves::editNotes(c->notes, reached(ctx), curveOf(ctx), rest(ctx), ctx.state().noteCurve.part, edit);
    commit(ctx, name, c->notes, after);
}

void change(EditorContext& ctx, curveEdits::Change change, double grid) {
    keepShape(ctx);
    Tick step = grid > 0 ? std::max<Tick>(1, Tick(std::llround(grid))) : kPpq / 4;
    float r = rest(ctx), detail = noteCurves::detailOf(curveOf(ctx));
    edit(ctx, std::string(curveEdits::changeName(change)) + " " + what(ctx),
         [change, r, step, detail](const curveEdits::Points& p, curveEdits::Part s) {
             return curveEdits::apply(p, s, change, r, step, detail);
         });
}

void copyShape(EditorContext& ctx) {
    keepShape(ctx);
    const Clip* c = clip(ctx);
    if (!c)
        return;
    curveEdits::CurveShape shape =
        noteCurves::copyShape(c->notes, reached(ctx), curveOf(ctx), rest(ctx), ctx.state().noteCurve.part);
    if (shape.empty()) {
        ctx.toast("Nothing to copy: the notes under the part have no curve");
        return;
    }
    ctx.state().copiedShape = shape;
    ctx.toast("Shape copied: pick notes or a part of any curve and paste it there");
}

void pasteShape(EditorContext& ctx) {
    keepShape(ctx);
    const Clip* c = clip(ctx);
    const curveEdits::CurveShape& shape = ctx.state().copiedShape;
    if (!c || shape.empty())
        return;
    if (ctx.state().noteCurve.part.empty() && reached(ctx).empty()) {
        ctx.toast("Pick notes or a part first: click notes, or drag across the notes with Select");
        return;
    }
    NoteList after =
        noteCurves::pasteShape(c->notes, reached(ctx), curveOf(ctx), rest(ctx), ctx.state().noteCurve.part, shape);
    commit(ctx, "Paste shape", c->notes, after);
}

curveEdits::Part selectedSpan(EditorContext& ctx) {
    const Clip* c = clip(ctx);
    IdSet ids = reached(ctx);
    if (!c || ids.empty())
        return {};
    Tick from = std::numeric_limits<Tick>::max(), to = 0;
    for (const Note& n : c->notes)
        if (ids.count(n.id)) {
            from = std::min(from, n.start);
            to = std::max(to, n.end());
        }
    return to > from ? curveEdits::Part{from, to} : curveEdits::Part{};
}

void startShape(EditorContext& ctx, curveEdits::ShapeKind kind, curveEdits::Part part) {
    const Clip* c = clip(ctx);
    if (!c || part.empty())
        return;
    uint32_t seed = uint32_t(part.from * 31 + part.to) | 1;
    LiveCurveShape live{LaneOwner::ofClip(c->id), AutomationId(), curveEdits::placeShape(kind, part, seed),
                        curveOf(ctx), reached(ctx)};
    // On Pitch a share of the range would be octaves: start at a vibrato's semitone, or a whole tone for the rest.
    if (curveOf(ctx) == expr::Curve::Pitch) {
        bool swings = kind == curveEdits::ShapeKind::Wobble || kind == curveEdits::ShapeKind::Jitter;
        live.shape.depth =
            noteCurves::toUnit(expr::Curve::Pitch, swings ? 1.f : 2.f) - noteCurves::toUnit(expr::Curve::Pitch, 0);
    }
    ctx.state().liveShape = live;
    ctx.state().armedShape.reset();
}

void placeShape(EditorContext& ctx, curveEdits::ShapeKind kind) {
    std::optional<LiveCurveShape>& live = ctx.state().liveShape;
    if (live && live->noteCurve) {
        live->shape = curveEdits::changeShape(live->shape, kind);
        return;
    }
    keepShape(ctx);
    curveEdits::Part part = ctx.state().noteCurve.part;
    if (part.empty()) {
        part = selectedSpan(ctx);
        ctx.state().noteCurve.partNotes = reached(ctx);
    }
    if (!part.empty()) {
        startShape(ctx, kind, part);
        return;
    }
    ctx.state().armedShape = kind;
    ctx.toast(std::string("Drag across the notes to place the ") + curveEdits::shapeName(kind) + " shape");
}

void keepShape(EditorContext& ctx) {
    std::optional<LiveCurveShape> live = ctx.state().liveShape;
    if (!live || !live->noteCurve)
        return;
    ctx.state().liveShape.reset();
    TesseraModule* m = ctx.module();
    const Clip* c = m ? m->song().findClip(live->owner.clip) : nullptr;
    if (!c || live->shape.depth == 0)
        return;
    expr::Curve curve = *live->noteCurve;
    const Track* t = track(ctx);
    float r = noteCurves::restOf(curve, curveRest(t, curve));
    NoteList after = noteCurves::bakeShape(c->notes, live->notes, curve, r, live->shape);
    std::string name = std::string(curveEdits::shapeName(live->shape.kind)) + " " +
                       (curve == expr::Curve::Pitch ? "bend" : curveName(t, curve, true));
    CommandPtr command = editNotes(m->song(), name, c->id, c->notes, after);
    if (command)
        m->perform(std::move(command), ctx.state().selection);
    // A shape put on picked notes leaves its box around what it made, as one put on a dragged part does.
    if (!ctx.state().noteCurve.partNotes.empty())
        ctx.state().noteCurve.part = live->shape.part;
}

bool hasCurve(EditorContext& ctx) {
    const Clip* c = clip(ctx);
    if (!c)
        return false;
    if (!ctx.state().noteCurve.part.empty())
        return true;
    IdSet ids = reached(ctx);
    expr::Curve curve = curveOf(ctx);
    for (const Note& n : c->notes)
        if (noteCurves::reaches(ids, n.id) && !expr::points(n, curve).empty())
            return true;
    return false;
}

} // namespace tessera::noteCurveActions
