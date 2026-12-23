#pragma once

#include "../../model/NoteCurveEdits.hpp"
#include "../EditorContext.hpp"

#include <functional>
#include <string>

/// The curve toolbox's actions on the piano roll's notes (docs/design/CURVES.md step 4). They work on the curve in
/// EditorState::noteCurve, over its picked part (or the whole of each note), on the selected notes (or every note
/// when none is selected). Each is one undo step.
namespace tessera::noteCurveActions {

/// Goes to the curves on the notes, showing `curve`, with the Select tool; and back to the notes, with the note tool
/// that was on before.
void enter(EditorContext& ctx, expr::Curve curve);
void leave(EditorContext& ctx);
/// Shows a note value or a curve in the lower pane, and the same on the notes: a curve is edited on them, a note value
/// brings the notes back.
void showLane(EditorContext& ctx, NoteLane lane);
/// Another clip opened: back to notes or curves, as that clip was left. One not opened before shows its notes.
void openClip(EditorContext& ctx, ClipId clip);

/// The clip and track being edited, or nullptr.
const Clip* clip(EditorContext& ctx);
/// The clip's notes as curve edits work on them: for Pitch, with every tie's glide written as curve points.
edits::NoteList notes(EditorContext& ctx);
const Track* track(EditorContext& ctx);
/// Where the edited curve rests, 0..1 of its span.
float rest(EditorContext& ctx);
/// The notes an edit reaches: the selected notes of the clip, or none (meaning every note).
edits::IdSet reached(EditorContext& ctx);
/// "timbre", "Cutoff", "bend": the curve's name inside a sentence, for undo names.
std::string what(EditorContext& ctx);
/// A change of `unit` (0..1 of the curve's span) as the curve counts it: "+2.0 st", "+1.50 V", "+20%". Every
/// editor of note curves reads changes this way.
std::string unitText(const Track* track, expr::Curve curve, float unit);

/// Records `before` -> `after` on the clip's notes as one undo step, keeping the note selection.
void commit(EditorContext& ctx, const std::string& name, const edits::NoteList& before, const edits::NoteList& after);
/// Runs `edit` on each reached note over its slice of the part (with no part, over each whole note).
void edit(EditorContext& ctx, const std::string& name, const noteCurves::Edit& edit);

/// Smooth, Simplify, Quantize, Reverse, Invert, the point kinds and Clear.
void change(EditorContext& ctx, curveEdits::Change change, double grid);
/// Copies the shape of `ids` (none: every note) under `part`, or what is picked.
void copyShape(EditorContext& ctx, const edits::IdSet& ids, curveEdits::Part part);
void copyShape(EditorContext& ctx);
void pasteShape(EditorContext& ctx);
/// A Shape button: on the picked part, or across the selected notes, else armed for a drag.
void placeShape(EditorContext& ctx, curveEdits::ShapeKind kind);
/// Places a live shape on `part`; its handles show until Keep.
void startShape(EditorContext& ctx, curveEdits::ShapeKind kind, curveEdits::Part part);
/// Turns the live shape on notes into points, one undo step (AutomationEditor::keepShape calls this for a shape on
/// notes).
void keepShape(EditorContext& ctx);
/// Whether there is something for Change to work on: a part, or a reached note with a curve.
bool hasCurve(EditorContext& ctx);
/// The span of the selected notes, for a shape placed with no part picked; empty with no selection.
curveEdits::Part selectedSpan(EditorContext& ctx);

} // namespace tessera::noteCurveActions
