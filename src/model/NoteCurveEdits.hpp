#pragma once

#include "CurveEdits.hpp"
#include "ExpressionEdits.hpp"
#include "NoteEdits.hpp"

#include <functional>
#include <optional>

/// The curve toolbox on notes (docs/design/CURVES.md step 4): every edit of `curveEdits` run on each note's curve, in
/// the clip's time, so a part picked across a phrase changes every note under it at once. Picked notes limit an
/// edit to them: with notes picked, only those change, so one note of a chord can be shaped alone. Values are 0..1
/// of the curve's span (expr::info: Pitch's −48..48 semitones, else 0..1).
namespace tessera::noteCurves {

using curveEdits::Part;
using curveEdits::Points;
using edits::IdSet;
using edits::NoteList;

/// A note's curve as clip-time points, values 0..1 of the curve's span.
Points toCurve(const Note& note, expr::Curve curve);
/// Puts clip-time points back into the note, across its length. A curve left resting all along is dropped, so the
/// note plays straight again.
void fromCurve(Note& note, expr::Curve curve, const Points& points, float rest);
/// Where the curve rests, 0..1 of its span: `restValue` (curveRest, in the curve's units) scaled.
float restOf(expr::Curve curve, float restValue);
/// A value in the curve's units (semitones for Pitch) as 0..1 of its span, and back.
float toUnit(expr::Curve curve, float value);
float fromUnit(expr::Curve curve, float unit);

/// Whether an edit reaches `note`: every note when none is picked, else only the picked ones.
bool reaches(const IdSet& picked, NoteId note);
/// Whether some of the `picked` notes sound under `part`.
bool anyUnder(const NoteList& notes, const IdSet& picked, const Part& part);
/// The part of `part` that crosses the note, or the whole note when `part` is empty. Empty when they don't meet.
Part slice(const Note& note, Part part);

/// An edit on one note's curve over a slice of it.
using Edit = std::function<Points(const Points& points, Part slice)>;
/// Runs `edit` on each reached note's curve over its slice of `part` (the whole note with no part).
NoteList editNotes(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part,
                   const Edit& edit);

/// A drawn stroke, as clip-time points: each reached note under it gets the stroke between its edges, in place of
/// what was there. A stroke over a chord writes every note of it.
NoteList strokeNotes(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, const Points& stroke);
/// Adds a point to one note's curve at clip tick `t`: at `unit`, or on the curve as it runs, keeping its shape. On a
/// note with no curve yet its start stays at rest, and its lines are of the kind `first`.
NoteList addPoint(const NoteList& notes, NoteId id, expr::Curve curve, float rest, Tick t, std::optional<float> unit,
                  CurveType first = CurveType::Linear);
/// Removes the points of reached notes between `from` and `to`, keeping a note's first point (its start).
NoteList erasePoints(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Tick from, Tick to);

/// `stroke` for one note, taken on to the note's edge where it stops at most `slack` short of it: else the curve would
/// drop back to rest just before the note ends, which clicks.
Points reachEdges(Points stroke, const Note& note, Tick slack);

/// What a box around a picked part changes: every reached note under it, each around its own rest. Around a single note
/// it can also stretch and move that note's points in time.
struct Boxed {
    int count = 0; // the reached notes under the part, counted up to 2
    Part part;     // the part, kept inside the note when there is just one
    Part bounds;   // that note's time
};
Boxed boxed(const NoteList& notes, const IdSet& picked, Part part);
/// The lowest and highest value of the note's curve between two times, 0..1 of its span. `restValue`: where the curve
/// rests, in its own units.
curveEdits::Extent extentOn(const Note& note, expr::Curve curve, float restValue, Part slice);

/// The kind all the picked lines have, for the lit button: those of the picked points, else those in `part` of the
/// picked notes (none picked: of every note). Nothing when they differ.
std::optional<CurveType> kindOf(const NoteList& notes, const IdSet& reach, expr::Curve curve, Part part,
                                const std::vector<expr::PointRef>& picked);
/// The picked points of one note, by index into its curve.
autoEdits::Selection pickedOn(const Note& note, expr::Curve curve, const std::vector<expr::PointRef>& picked);
/// Runs a toolbox change on exactly the picked points, each note's own (curveEdits::applyTo). `after`: where those
/// points are then, to keep them picked.
NoteList changePicked(const NoteList& notes, expr::Curve curve, float rest, const std::vector<expr::PointRef>& picked,
                      curveEdits::Change change, Tick grid, std::vector<expr::PointRef>* after);

/// Copies the shape of the first reached note under `part` (the first reached note with no part).
curveEdits::CurveShape copyShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part);
/// Fits the shape into each reached note's slice of `part`, or across each reached note's length with no part.
NoteList pasteShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest, Part part,
                    const curveEdits::CurveShape& shape);
/// How closely curveEdits must keep this curve's shape: Pitch's range is 96 semitones, where 1% is a whole semitone.
float detailOf(expr::Curve curve);
/// Keeps a live shape on each reached note under its part, each note taking the slice that crosses it.
NoteList bakeShape(const NoteList& notes, const IdSet& picked, expr::Curve curve, float rest,
                   const curveEdits::LiveShape& shape);

} // namespace tessera::noteCurves
