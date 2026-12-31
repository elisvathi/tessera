# 12. Automation

Automation is a curve that changes a value over time: a filter opening during the chorus, a slow fade, a wobble.
Roll sends each curve as a voltage, and it can also turn knobs on other modules directly, with no cable.

## Two kinds of lane

- **Track lanes** follow the song position. They open under their track in the song pane. Use them for changes over
  the whole song.
- **Clip lanes** belong to a clip and loop with it. They open in the piano roll's lower lane. Use them for a movement
  that repeats with a pattern. See [Clip automation](#clip-automation).

Each lane uses an **AUTO channel** from 1 to 8. AUTO channel 3 comes out of:

- channel 3 of the **AUTO** poly jack on the track's Track Out or Drum Out, and
- jack 3 of an **Auto Out** set to that track.

A track and a clip can each have up to 8 lanes.

The Master row has two lanes of its own, which use no AUTO channel: **Volume** (its fader) and **Tempo** (the song's
tempo changes, see [Tempo changes](06-timeline.md#tempo-changes)).

## Adding a track lane

On a track with no lanes yet, click the small curve before its name. On a track with lanes, click **+ Add automation**
under them. The track menu (**Add automation lane ▸**) and the inspector's **Track** tab (**Add automation**) open the
same choices:

- **Volume** and **Pan**, on tracks with sound: the lane moves the track's own fader or pan. See
  [The mixer](18-mixer.md#automating-the-fader-and-pan).
- **Automate a knob…**: the lane turns the knob you touch. See
  [Turning knobs without cables](#turning-knobs-without-cables).
- **MIDI control ▸**: **Pitch bend**, **Pressure**, **Mod wheel**, **Sustain** and other common controls by name,
  or any CC by typing its number. The lane is named, records that control when the track records, and plays
  where it belongs: pitch bend on **V/OCT**, pressure on **PRESS**, a CC on the next free AUTO channel. If the
  lane is already there, it is shown instead.
- **Modulator ▸**: **LFO**, **Steps**, **Random**, **Curve** or **Ramp**: a lane that moves by itself, in time with
  the song. See [A lane moved by a modulator](#a-lane-moved-by-a-modulator).
- **Empty lane**: takes the first free AUTO channel.

The lane opens under the track. The small curve becomes an arrow (▸), which shows and hides the lanes; so does **Show lanes,
parts and sends** in the track menu. The track's own lanes come first. A lane that moves a part's level or pan sits
under that part, and a send's lane under that send. To edit a lane of a track you folded, click **Edit curve** beside its
name in the inspector.

![Adding a lane for a MIDI control](images/add-lane-menu.png)

![A track automation lane called Cutoff, under the Chords track](images/automation-lane.png)

The lane header shows the lane's name, where it plays (its AUTO channel, or **V/OCT** or **PRESS** for pitch bend and
pressure lanes), its value right now in volts, what it records from, any knobs it turns, the modulators that move it,
and mute (M). Drag the lane's bottom edge to make it taller.

While its track is armed, a mark beside the lane says what the next take does to it:

| Mark | Meaning |
|---|---|
| Red dot | It records. |
| Amber **!** | It has a source that isn't there (the header says what, e.g. nothing patched to its AUTO REC channel). |
| Crossed circle | You chose **Don't record this lane**: takes leave it as it is. |
| Nothing | It has nothing to record from (a lane you draw), or the track isn't armed. |

## The curve toolbox

Click a lane, or its name, to edit it. The **curve toolbox** opens on top of that lane, over the row above it (under
the lane when it is at the very top of the pane): one row of icons, the same on every curve. No track or lane moves or changes its height for it. For more
room to draw, drag the lane's bottom edge. **Done** at the left (or
**Esc**) closes the toolbox. After the icons, a short line says what to do next, when there is room for it. In the
piano roll, a clip lane's toolbox opens on top of the lower lane, and the note tools stay at the top. The same
toolbox edits the curves on notes (see [Curves on the notes](08-shaping-notes.md#curves-on-the-notes)), a Curve
modulator's drawing (see [Curves](13-devices.md#playheads), in its own header) and a drum hit's curve zoomed in the
lower lane (see [Shaping a hit's curve](09-drums.md#shaping-a-hits-curve)). Everything below works the same in all
of them.

![The curve toolbox on top of the Cutoff lane, and a part of the Cutoff lane picked, with its box and the Scale chip](images/curve-toolbox.png)

| Icon | What it does |
|---|---|
| **Select** (S) | Drag across the lane to pick a part of it, from one time to another. It snaps to the grid; **Alt** is free. Click a point to pick it, **Shift**-click for more (see [Picking points](#picking-points)). |
| **Draw** (D) | Draw freehand. The line becomes a few clean points when you let go. **Shift** draws a straight line. |
| **Line** | A straight line from where you press to where you let go. |
| **Erase** (E) | Sweep across points to remove them. |
| **Fade** (6) | Fades what is in the part in and out, with handles (see [Fade](#fade)). |
| **Wobble** (1), **Ramp** (2), **Swell** (3), **Steps** (4), **Jitter** (5) | Put a shape on the part, with handles (see [Shapes](#shapes)). |
| **Smooth** (7) | Rounds sharp corners into curves and evens out small wiggles. A wave keeps its height. |
| **Simplify** (8) | Fewer points, same shape. A recorded lane often has hundreds of points. |
| **Quantize** (Q) | Moves the points onto the grid. |
| **Reverse** (9) | Plays it backwards. |
| **Invert** (0) | Turns the values upside down within the lane's range. |
| **Hold**, **Straight**, **Curved** | How a point goes on to the next: stays flat, then steps; goes in a straight line; or eases in and out. The button of the points you picked is lit. See [Steps](#steps). |
| **Copy shape** (Ctrl+C) | Copies it as a shape. |
| **Paste shape** (Ctrl+V) | Fits the copied shape into the part or points you picked, however long that is. Paste a one-bar wiggle into eight bars and it stretches. It works across lanes, and between song and clip lanes. |
| **Clear** | Removes the points. In a part it leaves a straight line across it. |

The buttons act on what is lit up: the picked points, or the picked part. With nothing picked, they act on the whole
lane. Hold the mouse over a button to see it before you click: the lines it would change light up on the curve, and the
text after the icons says it too ("Hold: 3 points").

The key in brackets does what a click on the button does. The number keys follow the row of icons: **1** to **5** are the
shapes. So you can pick a part, press **1** for a wobble, press **5** to try a jitter in its place, and press **Enter** to
keep it.

### Picking points

| You do | What it picks |
|---|---|
| **Click** a point | Just that point. |
| **Shift**-click a point | Adds it to the picked points, or takes it out. |
| Drag across the lane | A part, with every point in it. **Shift**-click a point there to take it out: what is left is picked points. |
| Click beside the curve, or **Esc** | Lets go of a part or of several points. |

![Two points picked on a lane, the mouse over Curved: the line between them is lit](images/curve-pick-points.png)

**Hold**, **Straight** and **Curved** set the line that starts at a point. With one point picked, that is the line after
it. With neighbours picked, only the lines between them change: pick two points and click **Hold**, and the line from the
first to the second holds. On the last point of a curve, the line that leads to it changes.

### Steps

A **Hold** point stays flat until the next point, and then the curve steps to it. Hold points are **square**; the others
are round.

![A lane with steps: each square point starts a flat line](images/curve-hold.png)

- **One point is one step.** Drag it sideways to move the step in time, and up or down to change its height. The lines
  beside it get longer or shorter.
- **Click** the lane for the next step: a new point is of the same kind as the line you click on. On an empty curve,
  click **Hold** first.
- **Turn a curve into steps** with **Hold** and nothing picked. A step drawn with two points on top of each other becomes
  one Hold point, and sounds the same.

**Smooth** and **Simplify** need more than a point: they take the curve from the first picked point to the last, or
around a single point. **Reverse** needs two points or more. The shapes go from the first picked point to the last.
Dragging a picked point moves all of them.

### The box around a part

A picked part has a box around its curve. Drag the box to change the part:

| Drag | What it does |
|---|---|
| The **top** or **bottom** | Makes the part taller or flatter. The other side stays where it is. A curve that swings both above and below its rest (0 V, the centre of a pan or of a setting that goes below zero, or the note) grows around that line instead, so a vibrato stays in tune. **Alt**: around the middle. |
| A **side** | Stretches or squeezes the points in the box in time. |
| A **corner** | Both at once. |
| **Ctrl + a top corner** | Tilts the part: one end gets taller or flatter, the other end stays. Use it to fade a movement in or out. |
| The **inside** | Moves the points in the box, sideways and up or down. |
| The **Scale** chip | Up makes the part taller, down flattens it, always toward where the lane rests. |

The box moves the points in it, and only those. The lines to the points beside the box get longer or shorter, so no
points are added. Points never pass each other: at the next point, the box stops. Around a plain piece of line, with no
point in it, the box can raise or lower that piece, and it gets points at its two ends.

Times snap to the grid; **Alt** is free. **Shift** or **Ctrl** gives fine values (on a top corner, Ctrl
tilts). Each drag is one undo step. To pick another part
inside the box, click once first to let go of it (**Esc** does it too). On notes you can also **Shift**-drag.

A point inside the box can still be dragged on its own.

When the lane is narrow, the groups that don't fit go into a **⋯** menu. The tools, the shapes and the point types stay in
view the longest.

**Right-click** any curve for the same commands, right where you are: the five shapes, **Adjust ▸** (Smooth, Simplify,
Quantize, Reverse, Invert), **Point type ▸** (Hold, Straight, Curved), then copy, paste and clear. The title says what
they act on, such as **Cutoff · this bar**. With no part picked, a shape goes on the bar you clicked (on notes: on the
note you clicked; on a Curve modulator or a drum hit: across all of it). On a point, the point's own settings come first
and the shapes are under **Shape ▸**.

![The curve tools in a lane's right-click menu](images/curve-menu.png)

## Shapes

A shape adds a movement on top of the curve that is already there: a wobble on a filter sweep, a rise into a
chorus, a few random wanders.

1. Pick a part with **Select** (drag across the lane), then click a shape. Or click the shape first and drag across
   the lane to place it.
2. The shape shows in a yellow box, with a row of chips. It plays right away, and follows the chips and handles as you
   drag them. Nothing has changed in the song yet, so you can try things out.
3. Click **Keep**, or click anywhere outside the box, to turn it into points. You can also drag there to pick the next part. That is one undo step. **Discard** or
   **Esc** throws it away. A kept wobble has one point on each peak and dip, joined by curved lines.

![A wobble on a part of the Cutoff lane: its yellow box with two round fade dots, then the depth, speed, Keep and Discard chips](images/curve-shape.png)

| Shape | What it does | What you can set |
|---|---|---|
| **Wobble** | Goes up and down, like an LFO drawn in. | Depth, speed (cycles), fade in, fade out |
| **Ramp** | Rises across the part, or falls: the button beside **Depth** flips it. | Depth, rise or fall, fade in, fade out |
| **Swell** | Up and back down. Drag **Depth** down for a dip. | Depth, fade in, fade out |
| **Steps** | Stairs across the part. | Depth, how many steps |
| **Jitter** | Wanders at random. | Depth, how often it changes, fade in, fade out |

- The chip with the **up-down arrow** is the depth: how far the shape moves, in volts. Drag it up or down.
  Below zero the shape goes the other way.
- The chip with the **shape's own icon** is its speed: how many cycles, steps or changes. Drag it up or to the right for
  more. The further you drag, the faster it grows, so a short drag gets to hundreds. A longer part takes more: 64 on up
  to four beats, 256 on four bars of 4/4, and at most 1,024.
- **Ramp** and **Steps** have a **flip** button beside **Depth**. A rising ramp starts on the curve and ends at its full
  depth. A falling one starts at its full depth and comes back to the curve. The next one starts the way you left it.
- **Jitter** has a **dice** chip: each click gives another random movement with the same depth and speed. Every new
  Jitter starts with a different one. **Keep** fixes the one you see.
- Drag the left or right **side** of the box to stretch the shape. Drag **inside** the box to move it in time.
- The two **round dots** on the box are the fades. Drag the left one in to fade the shape in, the right one to fade it
  out. The dashed line shows how it grows and shrinks. They snap to the grid; **Alt** is free.
- Hold **Ctrl** (or **Shift**) while you drag a chip, a dot or a side for fine control: it moves a tenth as far, and times
  leave the grid. A Wobble's speed then goes in tenths of a cycle, such as 4.3 (whole cycles from 100 up).
- **The next shape starts the way you last set that kind**: its depth, speed and fades, in every patch, also after you
  restart Rack. The speed is kept per beat, so a wobble sounds as fast on a longer part (Steps keep their count). The
  fades keep their share of the part. The notes' pitch, their other curves, and lanes each keep their own settings, so a
  slow sweep on a lane doesn't change your next vibrato.
- The chips sit above the box, below it, or beside it, wherever there is room.
- Wobble and Jitter swing above and below the curve. Where the curve runs close to the end of its range, such as a line
  at 0 V on a 0 to 10 V lane, they only move away from that end, so nothing is cut off.
- Clicking another shape while one is live swaps it, keeping the part, fades and depth; the speed is the one you
  last gave that shape. Any other button, another
  tool or another lane keeps the live shape first.

### Fade

**Fade** fades whatever is already on the curve in and out. Pick a part and click **Fade**: at the part's ends the curve
now starts from where it rests (0 V on a lane, the note itself on a note curve) and goes back to it.

- Drag the two **round dots** to set how long each fade is. Drag one all the way out for no fade on that side.
- **Keep** and **Discard** work as on a shape, and Fade remembers its two lengths in the same way.
- If a shape is still live, clicking **Fade** keeps it first and then fades it, together with what was under it.

## Drawing and editing points

Points show as small beads on the line. Move the mouse near them and they open into rings you can grab. Every curve in
Tessera draws its points this way.

| To do this | Do this |
|---|---|
| Add a point | Click. On the line, the curve keeps its shape, and it works inside a box too. Away from the line the point goes where you click; **double-click** if a box is in the way. **Alt+click** puts it on the curve, off the grid. |
| Move a point | Drag it. It snaps to the grid in time; **Alt** is free; **Shift** keeps one direction and gives fine values. Where many points stand close together, as in a fast wobble, only a drag up or down moves one; sideways picks a part. Click the point first, or zoom in, to drag it any way. |
| Delete a point | Double-click it. |
| Bend a segment | Drag the handle in the middle of the segment up or down. Sideways picks a part instead, or moves the box around it. |
| Move a segment | **Ctrl+drag** the segment: both its points move. |
| Change the curve type | Right-click a point: **Hold**, **Straight**, **Slow, then fast** or **Curved**. The same menu sets an exact value (in volts) and deletes. |
| Draw freehand | **Draw** tool: drag. The line is turned into a few points when you let go. **Shift** (or **Alt**) draws a straight line. |
| Draw steps | **Paint** tool (**P**): held steps on the grid. |
| Erase points | **Erase** tool: drag across them. |
| Pick a part | **Select** tool: drag across empty space, or sideways along the line or a crowd of points. A click off the line adds a point, or lets go of a part or of several points. |
| Select points | Click one, **Shift**-click for more, or **Shift+drag** a box around them. |

Two or more selected points get the same box as a picked part (see
[The box around a part](#the-box-around-a-part)). It changes only those points.

Keys (with the mouse over the lane): **Delete**, **Ctrl+A**, **Ctrl+C / X / V** (paste at the playhead), **Up /
Down** (1%, Shift for 0.1%), **Left / Right** (one grid step), **Q** (quantize). With a part picked, **Ctrl+C** and
**Ctrl+V** copy and paste its shape, and **Delete** clears it.

The readout always shows the real output voltage.

## The lane menu

Right-click the lane header, or the lane. The curve commands come first (see [The curve toolbox](#the-curve-toolbox)),
then the lane's own. On a lane that only a modulator moves, the modulator's settings and **Draw points** take the place
of the curve commands.

![The automation lane menu](images/automation-lane-menu.png)

| Item | What it does |
|---|---|
| **Lane settings ▸ Name** | The name shown in the header and on the Auto Out. |
| **Lane settings ▸ Output** | The AUTO channel, 1 to 8. The lane's modulators move with it. |
| **Lane settings ▸ Voltage range** | Pick 0 to 10 V, −5 to 5 V, 0 to 5 V, −10 to 10 V or 0 to 1 V, or type any **Top** and **Bottom** (−12 to 12 V). The points keep their volts, and stop at the end of the range when they don't fit. A lane with no points sends 0 V. When 0 V is outside the range, as in 2 to 8 V, it sends the end nearest 0 V, and the menu says which. A thin line marks 0 V on the lane when it falls inside the range. |
| **Lane settings ▸ Slew** | Smooths jumps, from Off to 100 ms. |
| **Recording ▸** | What the lane records, and how. See [Recording automation](#recording-automation). |
| **Modulators ▸** | Each modulator that moves the lane, **Convert to points** and **Add a modulator**. See [A lane moved by a modulator](#a-lane-moved-by-a-modulator). |
| **Mapped knobs ▸** | The knobs in the rack the lane turns, and **Map a knob…**. See below. |
| **Mute** | The lane stops sending. |
| **Delete lane** | Removes the lane, and the modulators that move it. A modulator that also moves something else keeps that, and stops moving this lane's channel. |

## Turning knobs without cables

A track lane can turn up to four knobs anywhere in the rack. The quickest way: click **+ Add automation** and
choose **Automate a knob…**. It makes a lane, and the knob you touch is mapped to it, names it, and is what it
records. To map a knob to a lane you already have:

1. In the lane menu, choose **Mapped knobs ▸ Map a knob…** (**Map another knob** for a second
   one), or **Recording ▸ Learn what to record: move a MIDI control or touch a knob**, which also makes the knob what the lane records.
2. The editor shrinks to a banner. Click the banner to cancel.
3. Turn or click the knob you want, for example a filter's cutoff. The editor comes back.
4. The lane header now names the knob ("→ VCF · Cutoff"). The knob shows a small mark in the track's colour.

While the song plays, the knob follows the lane. Each mapped knob is listed under **Mapped knobs ▸** in the lane menu,
where you can set how far
the lane turns it: **Full range**, **Lower half**, **Upper half**, **Middle half** or **Reversed**. A knob only moves when the lane's value changes, so a still lane never fights your
hand. If the knob is already mapped by another module, Roll asks before taking it over.

Mappings are saved with the patch. They work even if no output module plays the track.

## A lane moved by a modulator

A lane can move by itself, in time with the song, instead of following points you draw, or as well as following them.
For example: a slow LFO on a filter's cutoff, or three lanes with LFOs of different lengths, each turning one
oscillator's knob.

1. Click **+ Add automation**, choose **Modulator**, then **LFO**, **Steps**, **Random**,
   **Curve** or **Ramp**.
2. The new lane is named after the modulator ("LFO") and takes the first free AUTO channel, so it plays on that jack
   of Track Out, Drum Out and Auto Out. The modulator's settings open in the device strip. A Curve also opens its
   drawing in the lower pane.
3. To have the lane turn a knob in the rack too, choose **Mapped knobs ▸ Map a knob…** in its lane menu. See
   [Turning knobs without cables](#turning-knobs-without-cables).

![The Modulator item in the add-lane menu: LFO, Steps, Random, Curve, Ramp](images/add-lane-modulator.png)

![A lane called LFO, moved by an LFO: its chip in the header, the wave drawn across the lane](images/automation-lane-modulator.png)

Click the lane, its name or the wave, to open the modulator's settings: its shape, rate and the rest. The curve toolbox
doesn't open, because nothing is drawn on the lane. The lane header shows a chip for each modulator that moves the lane
("~ LFO"); click a chip to open that one's settings. It is the same modulator as the one in the TRACK section of the
device strip, so a change in one place shows in the other. The lane draws what it plays: its points and its
modulators added up. A modulator that follows notes instead of the song (an Envelope, or an LFO that starts again
with each note) has a chip but isn't drawn.

How the parts add up: the modulator **adds** onto the lane's points. On a 0 to 10 V lane where your curve is at 5 V, an
LFO with **Polarity** on **Bipolar** and an amount of 20% moves the lane between 3 and 7 V. The movement has the same size wherever
the curve is, and it never goes past the lane's range.

- **On an empty lane** a new modulator uses the whole range. The lane sits at the bottom, and the LFO only goes up. A
  Curve goes both ways, so its lane starts with one point in the middle and the Curve adds at half amount: a point's
  height in the drawing is the lane's value.
- **On a lane you drew** (**Modulators ▸ Add a modulator** in its menu) a new modulator starts at 20% and moves up and
  down around your curve, so the curve still shows. A Ramp only goes up. Set the amount under **Moves** in the
  modulator's settings.

To draw a curve under a modulator that is alone on its lane, right-click the lane and choose **Draw points**: the curve
toolbox opens. Lower the modulator's amount to leave room for the curve. A lane with points of its own opens the toolbox
with a click, like any other.

The lane menu starts with the modulator's settings (**LFO settings**) and **Draw points**. Under **Modulators ▸**:

- Each modulator by name: **Open its settings**, and **Delete modulator**. A modulator that also moves something else
  offers **Take it off this lane** instead, which keeps it for the rest.
- **Convert to points**: puts what the modulators play into the lane's own points, from the song's start to its end
  (at least 16 bars), and deletes them, in one undo step. Its points use curved segments, so a sine wave takes
  about two points a cycle. Then edit the points like any drawn lane. A modulator that
  doesn't follow the song (a free LFO set in Hz, or one that starts again with each note) can't be converted and
  stays.
- **Add a modulator**: another one on the same lane, added onto what is there.

**Delete lane** deletes the lane's modulators too, in the same undo step. A new lane takes an AUTO channel no
modulator moves, so it starts still. (An older patch can have a modulator sent to an AUTO channel with no
lane. A new lane takes that channel only when no other is free, and then shows the modulator as a chip.)

![The lane menu's Modulators submenu: the LFO, Convert to points, Add a modulator](images/lane-modulator-menu.png)

A modulator you made in the device strip can move a lane too: **CV out** in its settings lists the track's lanes. See
[Sending a modulator out through a lane](13-devices.md#sending-a-modulator-out-through-a-lane).

## Clip automation

A clip can move knobs, the volume and the pan while it plays. Each clip has its own curves: one clip opens the
filter, the next keeps it closed. Curves loop with the clip, in the clips panel and on the timeline.

![A clip's automation under its notes: the curve toolbox, then the bar with the Cutoff chip, the add icons and the Record dot, and a curve drawn on the cutoff](images/clip-automation.png)

1. Open a clip and press **A**, or click the curve icon at the left of the lower lane's bar.
2. The bar lists everything the track can move. It is the same list for every clip of the track. The small ring shows
   where each one is now. A dot after the name means this clip moves it.
3. Click a name, then draw. The dashed line shows where the knob is now. Until you draw, the clip leaves it alone.

When you click the curve, the curve toolbox opens on top of the lane. **Done** or **Esc** closes it. Press **A** again to see
the note values. When you open another clip, the lane stays on the same knob. Drag the line above the lane to make it
taller. In a very short pane the toolbox takes the note tools' place at the top instead.

To move something that is not in the list yet, use the icons after the names:

| Icon | What it adds |
|---|---|
| Knob | Steps aside so you can touch a knob in the rack. The knob joins the list, with no cable. Click the message at the top to cancel. |
| MIDI plug | A MIDI control, such as the mod wheel or a CC number. |
| Jack | A free AUTO channel, for a cable from Auto Out. |

**Volume** and **Pan** are in the list when the track makes sound in Roll (its audio inputs are patched).

A knob is only turned while a curve for it plays. When no playing clip or lane moves it, it stays where it was and
you can turn it by hand.

**Recording knob moves.** Open a clip from the clips panel and click the **Record** dot at the right of the bar. It
arms the track, plays the clip and records. Turn a knob, or move the track's volume or pan: the move becomes the clip's
curve. Click the dot again to stop. The track stays armed.

A clip in the clips panel that has a curve shows it as a thin line.

Right-click a name for the curve tools and the lane's settings: its range, its output, muting and deleting it.

When a clip lane and a track lane use the same AUTO channel, **Lane settings ▸** in the lane menu decides how they mix:

- **Override**: the clip lane wins.
- **Modulate**: the clip lane moves the track lane's value up and down around its middle.

## How automation plays

- Track lanes follow the song position in both Plays modes. While the timeline plays, a track taken over by a
  launched clip pauses its track lanes until it goes back to the timeline (see
  [Clips and scenes](05-clips-and-scenes.md#what-plays-clips-or-timeline)).
- Stacked timeline clips: for each AUTO channel, the clip on top that has a lane there plays it.
- A channel with nothing playing holds its last value. Pitch bend and pressure lanes go back to 0 instead, so a track
  never stays bent.
- Muted lanes are left out. So are all lanes of a muted track, and of a track left out by a solo: the track's
  channels hold their last value and its pitch bend and pressure rest at 0.

## Moving clips takes their automation along

With **Automation follows clips** on (song pane ▾ menu, on by default), moving or copying a timeline clip also moves
or copies the track automation under it. Range edits (see [The timeline](06-timeline.md#working-with-time-the-range-tool))
change clips and automation together.

## Recording automation

There is one switch: **arm the track**. When it records, every lane that has something to record from records too,
into the same take as the notes, as one undo step.

What a lane records from (lane menu, **Recording ▸ Records from**):

- **A MIDI control**: pick it by name, or choose **Learn from a controller…**. Moving a control while
  recording also makes its lane in the clip for you (see [Recording](11-recording.md#expression-and-controls)).
- **The mapped knob**: the lane's first mapped knob, turned by hand.
- **AUTO REC input**: a channel of the **AUTO** input on the Roll panel. **AUTO REC channel** picks which one
  (at first, the lane's own AUTO channel), so one mono cable is enough.

**Learn what to record: move a MIDI control or touch a knob** waits for the first thing you move and makes it the source.

For knobs and AUTO REC, a **Record mode**:

- **Touch** (knobs start here): records while the knob or input moves, and lets go half a second after it stops.
- **Latch**: records from the first move until recording stops.
- **Write** (AUTO REC starts here, since a steady CV doesn't move): records all the time.

Where it goes:

- **A launcher take** (into a clip in the clips panel): into the clip's lane on the same AUTO channel, made for you if
  the clip has none. The knob mapping stays on the track lane.
- **A timeline take**: knob and AUTO REC moves go to the track lane, song-wide like a mix. MIDI controls go into the
  clip the notes go into (which one depends on **Recording over timeline clips**: see
  [Where the recording goes](11-recording.md#where-the-recording-goes)).
- **Any take, for a MIDI control the track has its own lane for**: into that track lane, at the song position.

To protect a lane, choose **Don't record this lane (keep what's there)** in its menu.

Each pass is drawn in red while it records. When recording stops (or the loop wraps), it is thinned to a few points.
While you record a mapped knob, its playback pauses so your hand wins.

Device knobs inside Roll can be automated too. See [Devices](13-devices.md#automating-a-device-setting).
