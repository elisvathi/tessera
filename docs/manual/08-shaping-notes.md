# 8. Shaping notes

This chapter covers everything beyond pitch and timing: the inspector, notes that play only sometimes, ratchets,
bends, transforms and MIDI channels.

## The inspector

The inspector is the panel on the right of the editor. Press **I** to show or hide it. It has three tabs, and it opens
the one for what you select:

| Tab | Opens when you | What it has |
|---|---|---|
| **Note** | select notes | **Position**, **Sound**, **Conditions** and **Motion** of the selected notes. Grey while no notes are selected. |
| **Clip** | click a clip, in the clips panel or on the timeline, or let go of the notes | **Content** (length, key), **Playback** (loop, quantize, next action, the chance dice), **Automation** (its curves) and **Devices**. A clip picked on the timeline adds **On the timeline**. An audio clip has **Audio** and **File**. |
| **Track** | click a track's name | **Voices**, **Input**, **Output** (with volume and pan when the track makes sound) and **Sends**. |

Only your own selection changes the tab. Playing, launching clips and changing scenes never do. A tab you click stays
until you select something else.

Click a section's title to fold it; the patch remembers which are folded. Click the name at the top of the Clip or Track
tab to rename the clip or the track. Fields with a small arrow open a list. Drag a bar to change its value, or
double-click it to reset it.

![The inspector with five notes selected and the velocity chart open](images/inspector-notes.png)

### Note fields

The note fields are **Start**, **Length**, **Pitch**, **Channel**, **Velocity**, **Release** and **Micro-timing**.
On drum tracks there are also **Pitch**, **Timbre** and **Pressure** for each hit, and the note's own pitch is
called **Note**. See [Drums](09-drums.md#pitch-timbre-and-pressure).
Each field is a slider that fills to its value. With several notes selected, a band shows the range of their values
and a tick marks each note.

| To do this | Do this |
|---|---|
| Change all selected notes together | Drag the field left and right (or up and down). They keep their differences. |
| Type a value | Click the field and type, then Enter. |
| Type a change | Click and type `+10`, `-5%`, `*0.8` (times 0.8) or `=64` (set all to 64). |
| Reset a field | Double-click it. |

**Start** is written as the ruler writes it: bar.beat.sixteenth (1.4.1). **Length** is in bars and beats.
**Micro-timing** moves a note a little early or late (up to half a sixteenth) while it stays on the grid in the
editor.

**Tie to the note before** ties the selected notes (see [Ties and glides](#ties-and-glides)). On tied notes two more
fields appear: **Glide before** and **Glide after**.

### The chart: Mean, Spread and Chaos

With several notes selected, click a field such as **Velocity** to open its chart below it. The chart shows how many
notes sit at each value, with a marker at the average.

- **Mean**: drag to move every note's value up or down. Click it to type a value.
- **Spread**: drag right to pull the values apart, left to bring them closer to the average. It springs back when
  you let go, so you can drag again.
- **Chaos**: drag right to scatter the values at random. It also springs back.

Each drag is one undo step. The changes are written into the notes: what you see is what plays, every time. For a
smooth ramp across the notes, use **Change notes → Shape velocity…**.

## Operators: notes that change from pass to pass

Operators make a note play differently on different passes of the loop, without changing the written note. Select
notes, then switch an operator on in the inspector's **Conditions** section, on the **Note** tab. Each switch starts with a value you can
hear at once. Switching it off puts the note back to normal. A switch is half lit when only some selected notes use
it.

![Chance and Repeats switched on for the selected notes](images/note-operators.png)

| Operator | What it does |
|---|---|
| **Chance** | The note plays only some of the time: 50% means about every other pass. |
| **Repeats** | Ratchets: the note is split into fast repeated hits. Set the **number** (a negative number means "this many per beat"), the **curve** (speeding up or slowing down), the **end velocity** (fade in or out) and the **gate** (how long each hit is). |
| **Play** | When the note plays: **Always**, or only on a condition: **First pass**, **Not first**, **After played** (the note before it played), **After silent** (the note before it didn't play), **Fill**, **Not fill**. Fill follows the panel's **FILL** button, the **FILL** input, or the **F1** key. |
| **Every … passes** | The note plays only on some passes of a cycle. A row of 16 bars shows the passes: click a bar to play or skip that pass, click a grey bar to make the cycle longer, right-click to end the cycle there. For example, a cycle of 4 with pass 4 on plays the note only every fourth loop. |

**The dice.** Each clip decides its chance, velocity spread and timing spread with a dice of its own, in the
inspector's **Clip** tab, on the **Chance** row: a dice button and a two-part switch.

- **New** (where a new clip starts): the choices are made again on every play and every pass of the song loop.
- **17**, or any number from 1 to 999: the same choices every time, so a loop you like stays. Click the number half to
  switch to it; the dice rolls another number and keeps it.

A bake or export of a clip on **New** makes fresh choices; its message offers **Keep it**, which sets the clip's
switch to the number it used, so you hear what you baked.

### Badges

Notes with operators show small marks: a percentage for chance, ticks inside the note for repeats, dots along the
bottom for "every … passes". Turn them off in **View → Show chance and repeats on notes**.

![Badges: chance 50% and repeat ticks inside the notes](images/note-badges.png)

The lower lane can also show **Chance**, **Repeats** and **Micro-timing** as stems, to edit them note by note.

## Bends, timbre and pressure

Each note can carry three curves that change while it sounds:

- **Pitch**: a bend of up to ±48 semitones. It is added to the Track Out's **V/OCT**.
- **Timbre**: 0 to 100%, sent on the Track Out's **TIMB** jack.
- **Pressure**: 0 to 100%, sent on the **PRESS** jack.

### Curves on the notes

Every curve is drawn and edited right on the notes, for the whole clip at once. You never open a note, edit it,
close it and move to the next.

1. Press **N**, or click the wave in the switch beside the clip's name. The notes step back to pale boxes, and every
   note shows its curve over its whole length. A thin flat line means nothing is drawn on that note yet. You can't move
   notes here, only shape their curves.
2. The tool strip becomes the curve toolbox: the same icons as on automation lanes (see
   [The curve toolbox](12-automation.md#the-curve-toolbox)). The first button names the curve. Click it to pick
   **Pitch**, **Timbre**, **Pressure** or one of your note curves, to add a note curve, or to set a note curve's range.
   Clicking a curve's name on the lower lane's bar takes you straight to it.
3. Press **N** again, click the note blocks beside the wave, or press **Esc**: the notes are back, with the note tool you had. Clicking
   **Velocity**, or another value that is one number per note, on the lower lane's bar does the same. Each clip keeps
   its own choice while the patch is open: a clip you left on its curves opens on its curves, any other clip opens on
   its notes. While the lower lane
   shows a curve, that curve stays on the notes as a thin line. Click a timbre, pressure or note curve's line where it
   leaves the notes to edit it again; that click only switches, it changes nothing.

![Timbre on every note of a phrase: the notes are pale boxes, each curve rests on its note's row, and the hovered note shows a box around its curve, with the height grip](images/note-curves-on-notes.png)

Each curve rests on its note's own row: the note line is where the curve sends 0 V (a note with nothing drawn sends
that). Every note uses one scale, so the same height means the same value on every note.

Hover a note with a curve to see a box around it. Drag the small grip on the box to make that curve taller or shorter on
every note. This only changes the view. Each curve of a track has its own height, saved with the patch. With **Draw** or
**Line** the box shows the curve's whole range instead, with its highest value (and its lowest, when it goes below 0 V).

While a curve is edited:

| You do | What happens |
|---|---|
| **Draw** across the notes | Each note the stroke passes over gets it. Over a chord, only the note whose curve you draw on gets it: draw just above a note's row to draw on that note. Moving up or down onto another note of the chord carries on there. A fast stroke still reaches across the gaps between notes. Hold **Shift**, or use **Line**, for a straight line. With notes picked, only they change; start the stroke on another note to pick that one instead. |
| **Select**, drag a box over the notes | Picks the notes it touches and the time it covers, in one go. A box over one note of a chord picks only that note; a tall one takes the whole chord. The other notes fade. The Change buttons and the shapes then work on what you picked. A very narrow box picks its notes whole. |
| Drag the **Scale** chip by the box | Makes every curve in the box taller or flatter, each from its own note's line. |
| Drag inside the box | Moves the curves up or down. Around one note's curve the box can do more: its top, bottom, sides and corners scale and stretch it, and its points move in time (see [The box around a part](12-automation.md#the-box-around-a-part)). Around several notes, the sides only change the length of the part. |
| **Shift**-drag inside the box | Draws another box there. |
| Click a note beside its line | Picks the whole note: edits then change only it. **Shift**-click adds or takes away notes. |
| Click empty space | Lets go of what you picked. **Esc** does it too. |
| **Click** a curve's line | Adds a point there, on a flat line too, and inside a box. The sound stays the same until you drag the point. |
| **Double-click** above or below a line | Adds a point where you click. In a chord it goes on the note you would draw on. A click with **Draw** does the same, and so does **Add point** in the right-click menu. |
| Drag a curve's line up or down | Adds a point there and moves it. |
| Click a point | Picks just that point, on that note. **Shift**-click picks more points, or takes one out, also of a picked part. The buttons then change only those: see [Picking points](12-automation.md#picking-points). |
| Drag a point | Moves it, and the other picked points with it. Point at the line between two points and a hollow handle shows in the middle: drag it to bend that segment. Double-click a point to delete it. |
| Right-click | The shapes, **Adjust ▸** and **Point type ▸**, where you are. With nothing picked, a shape goes on the note you clicked, and only on that one. |
| **Erase** across the notes | Removes the points you sweep over, on the note under the pointer only. Starting on a faded note picks it, as **Draw** does. |
| A shape (Wobble, Ramp…) | Lands on the part, or across the picked notes, with its box and chips. One depth chip sets every note. A shape across a phrase is one shape: each note takes the slice under it, so a slow wobble keeps going from note to note. **Keep** (or **Enter**) turns it into points, one undo step. **Discard**, **Esc** or **Ctrl+Z** drops it. |
| Click another note, or drag the next box, while a shape is live | Keeps the shape and goes on there. |
| **Paste shape** | Fits the copied shape into the part, or into each picked note's length. |
| **Q** | Quantizes the curves' points to the grid. |
| **Ctrl+C** / **Ctrl+V** | Copy and paste a shape. |
| **Delete** | Clears the curve on the part, or on the picked notes. It never deletes notes. |

While you edit another curve, such as Timbre, notes with a pitch curve or a glide show it as a thin grey line behind
the curve you edit. It is there to look at only: open **Pitch** to change it.

When you change a note's length or start, its curve stays at the same beat.

To shape a chord note by note, drag a box over a part of its first note, click **Wobble** or **Jitter** and set its
chips. Then drag a box over the next note: the first shape is kept, and the next one goes there. Each note gets its own
depth, speed and fades.

![A chord of three notes: the A shows a wobble with its box and chips, and the C above it keeps its own, faint](images/note-curves-chord.png)

### Bending notes

Pitch works the same way, with four differences:

- The bend is drawn at the pitch it really plays, in the roll's own rows, so you see which note it lands on. It has
  no box to set its height: up to ±48 semitones.
- Dragging a bend point snaps to whole semitones (to key steps when snapping to a key). Hold **Alt** for any value.
  With several notes picked, they all bend together, by the same amount, so a chord glides to another chord.
- Dragging inside the box moves the part by whole semitones; hold **Alt** for any value.
- A **Wobble** or **Jitter** starts one semitone deep, like a vibrato. The other shapes start at two semitones.

![A bend drawn on a note: the line heads for the row it lands on](images/pitch-bend.png)

The lower lane edits the same curves, with all notes on one scale: pick **Pitch**, **Timbre**, **Pressure** or a note
curve on its bar. The curve toolbox comes down with you: it sits on top of the lane while you work there, and goes back
to the top when you click on the notes. Every tool works in both places.

In the lower lane, drag across to pick a part of time. **Draw**, **Line**, **Erase** and the shapes change every note under
them, so a whole chord at once. Pick notes first to change only those.

![A Wobble placed in the lower lane on Timbre: the toolbox sits on top of the lane, the wobble has its box and chips there, and the notes above show the same curve](images/note-curves-lane.png)

### Timbre and pressure

**Timbre** and **Pressure** go from 0% on the note's row to 100%.

### Note curves

Timbre and pressure are two curves inside each note. When you need more, add your own: a filter sweep for each note
of a chord, a second envelope's depth, a wavefolder's amount.

![The lower lane's ⋯ menu with a note curve called Curve 1, and its own items below it, Voltage range among them](images/note-curves-menu.png)

1. In the lower lane's **⋯** menu, choose **Add note curve**. A track holds up to eight. Each is named **Curve 1**,
   **Curve 2** and so on, and takes a free AUTO channel.
2. It shows on every note, with the curve toolbox. Draw it as described in [Curves on the notes](#curves-on-the-notes).
   A new curve goes from 0 V at the bottom to 10 V at the top. A note you don't draw on sends 0 V. Dragging shows
   the volts.
3. To change the range, use **Voltage range** in the same menu, or in the menu of the curve's name in the toolbox, as
   for an automation lane. For panning, pick **−5 to 5 V**: the note's row is then the middle, 0 V, and the curve
   goes above and below it.
   The lower lane shows the volts at its left edge and a line at 0 V, and fills the curve from that line. Changing the
   range keeps the volts you drew, so 0 V stays 0 V and the points move to where that is now. Volts outside the new
   range stop at its end.
4. Patch the Auto Out jack of that channel to the module you want to move. It is a poly cable with one channel per
   voice, so in a chord each note moves its own voice. Patched into an input that takes one channel, it gives voice
   1 only, as any poly cable in Rack does. The poly **AUTO** jack on Track Out sends the value of the note that
   started last.

Double-click a note curve's name in the lower lane's bar to rename it. Right-click the name for these items, which the
**⋯** menu also has while the curve is shown:

| Item | What it does |
|---|---|
| **Rename…** | Gives it a name, such as **Cutoff**. The lane, Auto Out and a **Note** modulator use it. |
| **Output** | Picks its AUTO channel. Channels an automation lane already uses can't be picked. When no Auto Out follows the track, the menu says **No Auto Out follows this track**. |
| **Voltage range** | The volts at the bottom and the top, from the presets or typed as **Top** and **Bottom**. Drawn points keep their volts, and stop at the end of the range when they don't fit. A note with nothing drawn sends 0 V, or the end of the range nearest 0 V. A MIDI export with MPE sends that as the CC value at the same height. |
| **Delete note curve** | Removes it, and its points from every note. **Undo** brings both back. |

A **Note** modulator can follow a note curve: pick it in **Follows**. It moves along the curve while the note
plays, then holds the curve's end value. A note curve's channel isn't moved by modulators.

Copying notes to another track takes their note curves along by name: a curve called **Cutoff** lands on that
track's **Cutoff**. Points with no curve of the same name there are left out.

## Ties and glides

A tie joins a note to the one before it. The gate stays high, so the envelope does not start again: the pitch just
moves on, as when you play legato on a mono synth. The pitch can jump, or glide from one note to the other.

![Ties: A1 glides into C2, C2 is tied on at the same pitch, and E2 jumps to D2](images/ties.png)

| To do this | Do this |
|---|---|
| Tie notes | Select them and press **J** (or right-click → **Tie to the note before**). One note ties to the note before it. Several tie to one another, and only to one another: to tie a note to one note of a chord, select just those two. Notes up to a 1/16 apart close up; a note that overlaps the next is trimmed. |
| Make a glide | Drag the dot on the joint sideways. The glide opens evenly on both sides. |
| Set where the glide starts and ends | Select the tie. Drag the handle at the start (inside the first note) or at the end (inside the second). They snap to the grid; hold **Alt** for any place. |
| Bend the glide | Drag its hollow middle handle up or down (a slow or fast start). |
| Remove the glide | Right-click the tie → **No glide**. |
| Untie | Press **J** again: the glide stays, written into the two notes' own pitch curves, and the second note starts again. Right-click the tie → **Untie, remove the glide** drops the glide too. |
| Tie again | When the two notes' pitch curves still meet at the joint, tying them turns those curves back into the tie's glide, so only one thing moves the pitch. |

- A tie is drawn as a dot on the joint, with a straight line for a jump or the glide's curve. Two notes of the same
  pitch show a small arc: they play as one long note.
- With one note or whole chords selected, each note ties to the note before it nearest in pitch, so a chord can glide
  into the next. The tie then stays on that note, also when you move either of them up or down.
- To move a tie to another note of the chord, select that note and the tied one, and press **J**.
- A tied note needs a note on its channel that ends where it starts (or overlaps it). If you drag them apart, the
  tie shows as an empty dot and the note plays as a normal note again.
- One line moves the pitch of tied notes. A glide is a quick way to draw that line across the joint, and while it is
  the only thing there it belongs to the tie: move or transpose either note and the line stays joined.
- Open the pitch curve (**N**) and the glide is part of the curve, with points you can move. When you change the curve of
  tied notes, their glides become points of it for good. The notes stay tied, and it sounds the same until you change it.
  Move one of the notes up or down and the bend stretches with it.
- Dragging the dot on the joint of notes with a drawn curve draws a new glide in the curve, in place of what was there.
- Several selected tied notes change their glides together. **Glide before** and **Glide after** in the inspector
  type the same values in.
- Ties carry on round a clip's loop (the last note into the first). Stop, a loop of the song, and switching clips
  end the note.
- Drum tracks have no ties.

## Transforms

**Change notes** (the wand) in the header (and **Transform** in the note menu) changes many notes at once. With nothing selected,
it changes the whole clip.

![The Notes menu](images/notes-menu.png)

Most transforms open a small panel. The grid shows the result while you change the settings. **Apply** (or Enter)
keeps it as one undo step; **Cancel** (or Esc) leaves the notes alone.

![The Humanize panel](images/transform-panel.png)

| Group | Transform | What it does |
|---|---|---|
| Timing | **Quantize…** | Pulls notes to a grid, with a strength. The grids include quintuplets and septuplets (five or seven in the time of four). **Q** quantizes at once to the snap grid, a tuplet grid too. |
| | **Humanize…** | Small random changes to timing, velocity and length, for a looser feel. |
| | **Legato…** | Each note lasts until the next one. |
| | **Strum…** | Spreads the notes of each chord in time, like a guitar strum. |
| | **Flam…** | Adds a quick grace note before each note. |
| | **Chop…** | Cuts each note into several shorter notes. |
| | **Glue** | Joins touching notes of the same pitch. |
| Pitch | **Transpose…** | Moves notes by semitones or key steps. |
| | **Arpeggiate…** | Turns held chords into an arpeggio: pattern, rate, gate and octaves. |
| | **Fill gaps…** | Fills the gaps between notes with new notes that step from one to the next in the key: C, a gap and G in C major become C, D, E, F, G. **Rate** sets how long each new note is. To join two notes without a new gate, tie them instead (see [Ties and glides](#ties-and-glides)). |
| | **Invert…** | Flips pitches upside down around a centre note. |
| | **Reverse** | Plays the notes backwards in time. |
| | **Retrograde** | Reverses the order of the pitches but keeps the rhythm. |
| Values | **Scale velocity…** | Makes velocities louder or softer by a percentage. |
| | **Shape velocity…** | Draws a shape over velocities: ramps up or down, sine, triangle, random. |
| | **Scale length…** | Makes notes longer or shorter by a percentage. |
| | **Randomize…** | Random changes to the values you choose. |
| | **Euclidean fill…** | Adds evenly spread hits at the note under the cursor. |
| | **Select ▸** | Selects notes by velocity, on or off the grid, every Nth, muted, or with operators. |

Settings are remembered while Rack is open.

## MIDI channels

Every note has a MIDI channel from 1 to 16. Channel 1 is the default. Channels let one clip hold several parts, such
as a bass on channel 2 and chords on channel 1. Another track can then pick out one part: set its **Input** to this
track and add a **Note Filter** device set to that channel.

- Right-click notes and choose **Channel ▸** to set it, or use the inspector's **Channel** field (type `+1` to move
  every note up a channel).
- New notes use the channel of the selected notes, or of the last note you clicked or drew.
- Notes are coloured by channel. Channel 1 uses the track's colour, so songs without channels look as before.
- Notes recorded from MIDI keep their channel.
- MIDI export can write each note on its own channel (**Use note channels**). See [Files](14-files.md#exporting-midi).
