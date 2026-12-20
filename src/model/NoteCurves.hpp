#pragma once

#include "Commands.hpp"
#include "ExpressionEdits.hpp"
#include "NoteFields.hpp"
#include "Song.hpp"

#include <string>

/// A track's note curves (docs/DECISIONS.md §212): curves drawn inside each note, like Timbre, each sent on one AUTO
/// channel with one channel per voice. The track holds their names and channels; the notes hold their points.
namespace tessera {

/// The note curve of `track` in `slot`, or null.
const NoteCurveDef* findNoteCurve(const Track& track, int slot);
/// The note curve of `track` on AUTO channel `channel`, or null.
const NoteCurveDef* noteCurveOn(const Track& track, int channel);
/// Whether AUTO channel `channel` of `track` is taken: a track lane plays on it, or a note curve does.
bool autoChannelTaken(const Track& track, int channel);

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
/// Deletes a note curve and the points the track's notes hold for it, as one undo step. A clip another track also
/// plays keeps them when that track has a note curve in the same slot.
CommandPtr deleteNoteCurve(const Song& song, TrackId track, int slot);

} // namespace tessera
