# Curves: one toolbox for every curve

Status: **design agreed 21 Dec 2026. Steps 1 to 6 built (DECISIONS §213 to §218); the outside review of step 6 is still to do.** Where this document and DECISIONS.md disagree, DECISIONS.md wins.

Mockups (the "Curve toolbox" page of the canvas): https://claude.ai/artifact/FrqNb3JXzRoSCSfyk8XE7g. The
"Explorations" page there holds the rejected rounds.

It follows issue #24 (note curves, DECISIONS §212) and the user's review of it on 21 Dec 2026.

---

## 1. What we agreed

1. **One toolbox, the same everywhere.** Every curve editor shows the same icons, keys, handles and Range control,
   and they behave the same way.
2. **Edit the whole clip at once.** You pick a part of time, and every curve under it changes. You never open a note,
   edit it, close it and move to the next one. Click notes first to limit an edit to them.
3. **Shapes land with handles, then become points.** Wobble, Ramp, Swell, Steps and Jitter appear on the picked part
   with handles you drag in place: fade in, fade out, depth, speed. "✓ Keep", or a click elsewhere, turns the shape
   into plain points in one undo step. There are no dialogs and no hidden layers.
4. **Range is Top and Bottom, and nothing more.** Where nothing is drawn, a curve sends 0 V. If the range doesn't
   include 0 V (for example 2 to 8 V), it sends the end nearest 0 V. There is no Rest setting and no rest line.
   "Rests in the middle" goes away, because a −5 to 5 V lane already rests in the middle.
5. **Nothing is predefined.** A new note curve is "Curve 1", 0 to 10 V. You name it and set its Range.
6. **On notes, the note line is 0 V, and every note shares one scale.** The same height means the same volts on every
   note. How tall the curves draw is a grip on the box around the hovered note's curve (and Alt + scroll), not a setting.
7. **Some curves have no limit.** Pitch is measured in semitones, in the roll's own rows. It has no Range control and
   no height grip.
8. **The tool strip follows what you edit.** While you edit notes it shows the note tools. Pick a curve, or click its
   line, and the same strip becomes the curve toolbox. Notes, or Esc, goes back. On the notes a switch and N do both,
   and the notes step back while their curves are edited (DECISIONS §228). The shared keys mean the same in
   both: S or V selects, D or B draws, E erases, Q quantizes.
9. **Shapes have no keys for now.** A shape is one click on its icon, and the right-click menu lists every action too.

### The toolbox

| Group | Icons |
|---|---|
| Tools | Select, Draw (Shift: a straight line), Line, Erase |
| Shapes | Wobble, Ramp, Swell, Steps, Jitter (and Fade, beside Smooth, with the same handles) |
| Change | Smooth, Simplify, Quantize, Reverse, Invert; a box around the picked part scales, stretches, tilts and moves it, with a Scale chip (DECISIONS §229) |
| Points | Hold, Straight, Curved (how each picked point goes to the next one; the bend handle stays) |
| Shape | Copy shape, Paste shape (fitted to the part, or to each picked note's length), Clear |

## 2. Where curves live today

| Editor | Code | Points | Tools today |
|---|---|---|---|
| Automation lanes (track, clip, knob, tempo) | `src/ui/views/AutomationEditor.cpp`, `src/model/Automation*.{hpp,cpp}` | `AutoPoint`: `CurveType` Hold/Linear/Exponential/SCurve + tension | Menu: Simplify, Quantize, Invert, Reverse, Randomize, Clear, Stamp a shape |
| Note expression and note curves | `src/ui/views/ExpressionLane.cpp`, `src/model/ExpressionEdits.*`, `src/model/NoteCurves.*` | `ExprPoint`: pos, value, tension (straight + bend only) | Add, move, bend and remove a point |
| Drum hit curves | `src/ui/views/NoteValueLane.cpp` (stems, the zoomed hit) | `ExprPoint` | As note curves |
| Curve modulator | `src/ui/views/CurveView.cpp`, `CurveDrawing` | `AutoPoint` shown as Step/Ramp | Length, segment, ready shapes |

The playhead's Speed curve is not drawn: you pick one of a few ready shapes. To draw one, you put a Curve modulator on
Speed. So it needs nothing here.

## 3. How it is built

- **One set of curve edits in `src/model/CurveEdits.{hpp,cpp}`.** These are pure functions over a simple curve: a
  sorted list of (time, value 0..1, point kind, bend). They cover:
  - the shapes, with their fades, depth and speed,
  - the box: scale, stretch, tilt and move in one edit (`Reshape`),
  - smooth, simplify (reusing `fitCurves`), quantize, reverse and invert,
  - erase, and draw a stroke,
  - copying and pasting a shape fitted to a part.

  They build without Rack and are unit tested.
- **A host interface per editor.** It says where each piece of curve is (a lane, or one piece per note), how a value
  maps to a height, and how to read and write points as one undoable Command. Each editor converts its own point type
  (`AutoPoint`, `ExprPoint`) to and from the simple curve.
- **One toolbox widget and one set of gestures, in `src/ui/`.** These are the icon strip and the gestures every host
  shares:
  - select a part, draw, line and erase,
  - a shape with live handles,
  - the box around the picked part,
  - dragging points with a larger grab area.

  Every key goes through `src/ui/interaction/Shortcuts.cpp` (the existing Pointer, Draw, Erase and Quantize actions),
  so the help overlay and the tooltips stay right.
- **Point kinds become the same everywhere.** `ExprPoint` gains a kind (Hold, Straight, Curved) next to its bend.
  Hold, Straight and Curved map to `CurveType` Hold, Linear and SCurve. An Exponential point that already exists keeps
  working and shows as Curved.
- **Range and rest.**
  - `restValue(lane)` becomes "where 0 V falls in the range, kept inside it".
  - `bipolar` is no longer saved. The Tempo lane (±BPM) and MIDI pitch-bend lanes (±2 semitones) already centre on
    0, so they behave as before.
  - Knob lanes have no volts. They keep resting at the bottom of the knob, as today.
  - `NoteCurveDef` gains `rangeMin` and `rangeMax`. `Engine::writeNoteCurves` sends `lo + v * (hi − lo)` instead of
    `v * 10`, and the rest value where a note has no points.
- **Old files (schema 18 → 19).**
  - A lane saved with "Rests in the middle" on a range that isn't centred on 0 V (for example 0 to 10 V) and with no
    points gets one point at its old rest value, so it sends what it did before.
  - With points, only the edits that fill a cleared span with the rest value change. That is accepted and written in
    DECISIONS.
  - Note curves load as 0 to 10 V, which is what they send today.
- **Drawing cost.** Curves drawn on every note go through `CachedLayer` or `GuardedFramebuffer`, never a plain
  `FramebufferWidget` (DECISIONS §168). They redraw only when the curves, the view or the hovered note change.

## 4. Steps

Each step can be used and shipped on its own. Each one ends with its tests, a manual update (with screenshots), a
DECISIONS entry and QA.md steps, as the project rules ask.

### Step 1: Range as Top and Bottom, 0 V where nothing is drawn, easier points

Build:
- Range as Top/Bottom on lanes and on note curves (the lane menu, and the note-curve menu in the lower lane).
- The 0 V rest rule, with the schema 19 migration.
- `NoteCurveDef` gains a range, and the engine uses it.
- Points win over "add a point" within about 8 px, in the expression lane and the drum stems.

QA checks:
- Unit tests:
  - `restValue` for 0..10, −5..5, 2..8 and −8..−2,
  - the migration of an empty "rests in the middle" lane at 0..10 V, which still sends 5 V,
  - a note curve at −5..5 V with no points sends 0 V per voice,
  - the Tempo lane and a pitch-bend lane send what they did before.
- Old files: run the compatibility replay harness (memory: compat-replay-check) on the user's patches and the demo
  songs. The output must be identical, apart from the cases listed above.
- Audio thread: run the LD_PRELOAD audit on the test Rack while a note curve at −5..5 V plays. No allocations, no
  locks.
- In the hidden Rack:
  - On Auto Out, an untouched note sends 0 V and a drawn note its value (read on a scope).
  - Undo and redo of a range change.
  - Save, reload, and the same output.

UX checks:
- Every place that showed "Rests in the middle" now reads clearly without it: the lane menu, the manual pages and
  their screenshots.
- On a 70 px lane and on a 1/16 note, the first point can be grabbed on the first try (the bug the user reported on
  21 Dec).

### Step 2: The toolbox on automation lanes

Build:
- `CurveEdits`, the toolbox widget, and the shared gestures:
  - select a part, Draw (and Line with Shift), Erase, Quantize,
  - Smooth, Simplify, Reverse, Invert, Clear,
  - the point kinds,
  - Copy and Paste shape,
  - The box around a picked part, with its Scale chip.
- It works on arranger lanes and clip lanes. The lane menu keeps the same actions, so nothing is only an icon.
  Randomize becomes Jitter in step 3.

QA checks:
- Unit tests for each edit in `CurveEdits`, on a lane with Hold, Straight and Curved points, at the edges of the part
  (nothing outside the part moves).
- Each tool is one undo step, and redo gives the same points.
- Every icon's tooltip names its key, and the help overlay lists the same keys.
- Performance: a lane with 2,000 points keeps the editor at its frame budget (DESIGN §18), measured.

UX checks:
- The lane walkthrough from the mockup ("shape a filter lane"), done cold, in under 30 seconds.
- Every action is reachable three ways: icon, right-click menu, and key where one exists.
- The strip fits in a narrow pane with the divider moved (memory: panel-editor-fit). Narrow panes fold the groups
  into a "more" menu rather than clipping them.
- The light colour schemes: icons and handles keep their contrast.

### Step 3: Shapes with handles

Build:
- Wobble, Ramp, Swell, Steps and Jitter. Each places on a picked part, or by clicking it and then dragging across.
- Live handles for fade in, fade out, depth and speed, plus ✓ Keep and ✕.
- Shapes add to the curve under them. Wobble and Jitter swing both ways around it; where the curve runs too near an end
  of its range, only away from that end.
- This replaces "Stamp a shape".

QA checks:
- Unit tests:
  - each shape with no fades and with both fades,
  - negative depth,
  - a part that crosses a point,
  - the baked points stay within 1% of the live shape (using `fitCurves`; a wobble has its points on its peaks and dips and strays up to a tenth of its depth between them, DECISIONS §231).
- Keep, a click elsewhere, switching tool, and Esc each finish or cancel correctly, as one undo step.
- Moving a handle never allocates on the audio thread: the shape lives in the editor until it is kept, and is heard
  through a snapshot built with it (DECISIONS §231).

UX checks:
- The walkthrough "wobble that fades in at the end of a note", done cold.
- Handles stay grabbable on a part 40 px wide. When the part is narrower, the handles move into the strip.

### Step 4: Note curves on the notes

Build:
- In the piano roll, a picked curve is drawn on every note: the note line is 0 V, and one scale is shared by every
  note.
- The tool strip switches between Notes and the curve (by picking it, clicking its line, or Esc).
- Select a part across the clip, limited to the picked notes when some are picked.
- A Draw stroke across many notes.
- The height grip, and Alt + scroll. First check that Alt + scroll over the roll is free.
- Timbre and Pressure work the same way. Pitch is drawn in rows, with no Range and no height grip.
- The lower lane stays for Velocity, Chance and the other one-value-per-note lanes.

QA checks:
- Unit tests:
  - a stroke over a chord writes every note under it,
  - picked notes limit an edit,
  - Paste shape fits each picked note's length,
  - a note moved or resized keeps its curve.
- In the hidden Rack:
  - per-voice Auto Out output for a three-note chord with three different curves,
  - MPE export of a note curve at −5..5 V (CC values centred),
  - the Note modulator following a note curve.
- Gates: no gate stays high when you switch editing modes or edit during playback.
- Performance:
  - a 4-bar clip with 400 notes, each with a curve, scrolls and zooms at the frame budget,
  - a pane drag stays inside the GPU-memory guard (DECISIONS §168).

UX checks:
- The walkthrough "pan a phrase", done cold, in under 20 seconds.
- Chords: when curves overlap, the one nearest the pointer is the one that moves. Check this with the curves taller
  than the row spacing.
- Short notes (1/32 at the default zoom) can still take a stroke and show their curve.
- A user who doesn't know the modes: clicking a curve line by accident while editing notes doesn't change anything,
  it only switches the strip. The strip and the status line say so.

### Step 5: Drum hits and the Curve modulator

Build:
- Drum hit curves (the stems and the zoomed hit) and the Curve modulator's drawing use the same toolbox and gestures.
- The Curve modulator keeps its Length and segment; its Step and Ramp points become Hold and Straight.

QA checks:
- Unit tests for the hosts' conversions (an `AutoPoint` or `ExprPoint` round trip gives the same points).
- The Curve modulator's output is the same before and after, on the user's patches.

UX checks:
- The consistency pass: the same part edited with the same tool in all four editors gives the same result, the same
  handles and the same status text. Record each one side by side in the manual's screenshots.

### Step 6: The whole thing, with fresh eyes

- **An outside review.** An outside reviewer gets a release build and the three walkthroughs, and nothing else. They
  report where they hesitated. Fix what they find before release.
- **A plain-language pass over every new label and tooltip:** Tessera's own terms only, no other apps' names
  (CLAUDE.md).
- **A full manual pass:** chapters 08 (shaping notes), 12 (automation) and 13 (devices) describe one toolbox, with the
  same screenshots style.
- **The full test suite, and the audio-thread audit, once more.**

## 5. Risks

- **Mode confusion between Notes and a curve.** The strip, the status line and the curve name in the header must
  always say which one you are editing. Watch this in step 4's checks.
- **Ctrl+C and Ctrl+V.** They copy a shape only while a curve part is picked; otherwise they copy notes, as now. If
  this surprises people in step 6, give Copy shape its own menu item and no key.
- **Old songs with "Rests in the middle" on a lane with points.** Clearing a span now fills it with 0 V, not with the
  middle. This is rare, and it is listed in the manual's upgrade notes.
