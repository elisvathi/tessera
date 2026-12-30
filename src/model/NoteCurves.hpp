#pragma once

#include "Commands.hpp"
#include "ExpressionEdits.hpp"
#include "NoteFields.hpp"
#include "Song.hpp"

#include <string>
#include <vector>

/// A track's note curves (docs/DECISIONS.md §212): curves drawn inside each note, like Timbre, each sent on one AUTO
/// channel with one channel per voice. The track holds their names and channels; the notes hold their points.
namespace tessera {

/// The note curve of `track` in `slot`, or null.
const NoteCurveDef* findNoteCurve(const Track& track, int slot);
/// The note curve of `track` on AUTO channel `channel`, or null.
const NoteCurveDef* noteCurveOn(const Track& track, int channel);
/// Whether AUTO channel `channel` of `track` is taken: a track lane plays on it, or a note curve does.
bool autoChannelTaken(const Track& track, int channel);

/// The names of `track`'s note curves by slot ("" for a free slot), so copied notes find their curves elsewhere.
std::vector<std::string> noteCurveNames(const Track* track);
/// Moves `note`'s note curve points from the slots `from` names (noteCurveNames of the track they came from) to the
/// slots of `to`'s note curves with the same names. Points with no curve of that name on `to` are dropped, so pasting
/// "Cutoff" into a track whose same slot is "Pan" doesn't move Pan. Used when notes are pasted.
void matchNoteCurves(Note& note, const std::vector<std::string>& from, const Track* to);

/// The value (0..1, or semitones for Pitch) a note sends on curve `c` where nothing is drawn: a note curve's 0 V, kept
/// inside its range; Timbre and Pressure rest at 0, Pitch at no bend.
float curveRest(const Track* track, expr::Curve c);

/// "Cutoff 2.5 V", "Timbre 40%": a curve's name and value (0..1) as a drag shows it. A note curve shows the volts it
/// sends, in its range. Not for Pitch, which shows semitones.
std::string curveValueText(const Track* track, expr::Curve c, float value);

/// The name of expression curve `c` on `track`'s notes: a note curve's own ("Cutoff"), else "Pitch", "Timbre"...
/// `inSentence` puts the built-in names in lower case ("change timbre"); a note curve's stays as the user wrote it.
std::string curveName(const Track* track, expr::Curve c, bool inSentence = false);
/// The same for a note field: a note curve's own name for its field, else the field's name.
std::string fieldName(const Track* track, fields::Field f, bool inSentence = false);

/// A new note curve on the first free AUTO channel (none a modulator moves, when there is one), named "Curve N", as
/// one undo step. Points an earlier curve in the same slot left in the track's clips are cleared, so it starts
/// flat. Null when the track has kMaxNoteCurves or every channel is taken. `added` gets its slot.
CommandPtr addNoteCurve(const Song& song, TrackId track, int* added = nullptr);
/// Renames a note curve. Null when the name is empty or unchanged.
CommandPtr renameNoteCurve(const Song& song, TrackId track, int slot, const std::string& name);
/// Moves a note curve to AUTO channel `channel`. Null when the channel is taken or unchanged.
CommandPtr setNoteCurveOutput(const Song& song, TrackId track, int slot, int channel);
/// Sets the volts a note curve sends at its bottom and top. Drawn points keep their volts, held inside the
/// new range. Null when unchanged, or when the bottom is not below the top.
CommandPtr setNoteCurveRange(const Song& song, TrackId track, int slot, float bottom, float top);
/// Deletes a note curve and the points the track's notes hold for it, as one undo step. A clip another track also
/// plays keeps them when that track has a note curve in the same slot.
CommandPtr deleteNoteCurve(const Song& song, TrackId track, int slot);

} // namespace tessera
