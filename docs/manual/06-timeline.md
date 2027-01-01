# 6. The timeline

The timeline lays your song out from left to right, bar by bar. Each track is a row. Each clip on it is a tile with
a coloured title bar and a small picture of its notes. Set **Plays** to **Timeline** to hear it. On a track with
[playheads](13-devices.md#playheads), a tile shows where each playhead goes instead of the notes, one band per
playhead: its notes as written aren't what plays.

![The timeline: three sections, an automation lane under Chords](images/timeline.png)

## Putting clips on the timeline

- **Drag a clip from the clips panel** onto a track. It lands where you drop it, snapped to the grid.
- With the **Draw** tool (D): drag in an empty row to make an empty clip that long, or click for a one-bar clip.
- **Double-click** an empty row for a one-bar clip.
- Right-click an empty row for **Paste**, **Place launcher clip**, and **Import MIDI file here…** (note and drum tracks) or
  **Import audio file here…** (audio tracks).
- In a clip's menu in the clips panel: **Place on the timeline at the playhead**.

A clip on the timeline points to a clip, the same way a slot does. Many tiles can point to one clip: they are
**linked**. A linked tile shows a link badge (∞) in its title bar. Edit the notes of one and every linked tile
changes.

## Selecting

- **Click** a clip to select it. **Shift+click** adds, **Ctrl+click** adds or removes.
- **Drag from empty space** (Select tool) to draw a box. Every clip it touches is selected.
- **Ctrl+A** selects all clips (with the mouse over the song pane).
- **Double-click** a clip to open it in the piano roll. Double-click again to maximize the notes.

## Moving and copying

- **Drag** a clip to move it. Drag up or down to move it to another track.
- A clip stays on tracks of its own kind: note clips never go on an audio track, or audio clips on a note track.
- Clips snap to the grid, and also to nearby clip edges, markers, the loop ends and the playhead.
- **Alt** while dragging: no snapping. **Shift**: move only across time, or only across tracks.
- **Ctrl+drag**: an independent copy (its own clip).
- **Ctrl+Alt+drag**: a linked copy.
- **Ctrl+D**: an independent copy right after the selection. **Paste** makes independent copies too.
- **Ctrl+U** (**Make unique**): gives each selected tile its own copy of the clip, so you can change it alone.
- **Link identical clips** (right-click a track; shown when there is something to link): tiles on that track that play exactly the same thing become linked.
- **Splitting an audio clip** gives each piece its own clip. Pieces with the same settings still glue back together.
- **Left / Right arrows** nudge by the grid. **Shift+Left / Right** nudge by a bar.

## Changing a clip's length and content

Hover a clip's edges and body. The mouse cursor shows what a drag will do.

| Drag | What it does |
|---|---|
| **Right edge** of a looping clip | Makes the tile longer: the loop repeats. Small notches mark each repeat. |
| **Right edge** of a clip that doesn't loop | Trims or extends its end. |
| **Left edge** | Trims the start. The notes stay where they are in time. |
| **Alt + body** | Slips the notes inside the tile, without moving the tile. |
| **Alt + right edge** | Time-stretches the tile. The readout shows the factor (×2, ×0.5…). |
| **Title bar** | Moves the clip, like its body: along the track or to another track. |
| **Level line** (audio clips) | The clip's gain: see [Audio](17-audio.md). Note clips have no level line; change their notes' velocity in the piano roll, or with a **Velocity** device. A song from before Tessera 2.0.12 whose tiles had a velocity keeps its sound: the velocity is written into the notes, and a tile that played a shared clip differently gets its own copy of it. |

With the keys: **Shift+Alt+Left / Right** makes the selection shorter or longer by one grid step. **Up / Down**
transposes the selected tiles. Transpose and stretch change only that tile, not the clip. On a track with
[playheads](13-devices.md#playheads), a tile's transpose changes the notes the playheads read from it, in playback
and in MIDI export.

## Cutting and joining

- **Ctrl+E** splits the selected clips at the mouse (or at the playhead when the mouse is elsewhere).
- The **Slice** tool (C) cuts a clip where you click. A line shows where the cut will go.
- **Ctrl+J** (**Glue**) joins the selected clips into one new clip, with loops, stretch and transpose baked
  in.
- **Delete** removes the selected clips. **Ctrl+C**, **Ctrl+X** and **Ctrl+V** copy, cut and paste (at the
  playhead). If you copied notes last, **Ctrl+V** pastes them on the selected track at their original time: see
  [Copying notes to another track](07-piano-roll.md#copying-notes-to-another-track).

## The clip menu

Right-click a clip on the timeline:

![The menu of a timeline clip](images/timeline-clip-menu.png)

| Item | What it does |
|---|---|
| **Open in piano roll** (**Open in the audio editor** on an audio clip) | Shows the clip below (same as double-click), also when the lower pane was showing the mixer. |
| **Rename**, **Duplicate**, **Delete** | As usual. |
| **Colour** | **Track colour** or one of 16 colours, for every selected clip (and the clip's other copies and its slot). |
| **Split here**, **Glue**, **Make unique** | As above. |
| **Mute** | Silences this tile. Muted tiles are drawn dim. |
| **Move up a row**, **Move down a row** | For overlapping clips: swaps the clip with the one in the row above or below. |
| **Transpose** | Per tile. The clip itself doesn't change. |
| **Reset stretch** | Undoes a time-stretch. |
| **Loop** | Turns the clip's loop on or off. |
| **Length** | ×2, ×½ or a percentage, for the clip itself and every place it is used. |
| **Devices** | For every selected clip: play through the track's devices or its own, or delete its own (see [A clip's own devices](13-devices.md#a-clips-own-devices)). A tile with its own devices shows a small device-card mark in its title bar. |
| **Bounce audio to a new track…**, **Bounce notes to a new track…** | See [Audio](17-audio.md) and [Tracks](04-tracks.md#bounce-notes-to-a-new-track). |
| **Files ▸** | **Export as MIDI…** saves the clip (or the selected clips) as a MIDI file. **Save as Tessera clip file…** saves the clip to reuse elsewhere. |

When a timeline clip is selected, the inspector's **Clip** tab has an **On the timeline** section with its start, length,
offset, transpose, stretch and mute.

## Seeing a timeline clip in the piano roll

Click a timeline clip and the piano roll shows its notes. If the tile is longer than the clip's loop, the repeats are
drawn faded, up to a yellow line where the tile ends. The header says, for example, "8 bars on the timeline". A thin
yellow bracket under the ruler's loop bar marks the same span. Drag the bracket's end to make the tile longer or
shorter.

## The song pane's tools and settings

Click the **▾** next to Select and Draw (top left of the song pane):

![The song pane's tool menu](images/song-tool-menu.png)

- **Erase** (E), **Slice** (C), **Mute** (T) and **Range** (Alt+R).
- **Ripple**: deleting clips or time closes the gap, so later clips move left. A **RIPPLE** tag shows while it is on.
- **Stack** (on by default): clips may overlap on a track and all of them play. The row splits to show them. With
  Stack off, a clip you drop on another trims or replaces it. Right-click a stacked clip for **Move up a row** and
  **Move down a row** to change the order. Where stacked clips have automation on the same AUTO channel, the clip on
  the lowest row plays it (a new take lands there). Audio tracks never stack: there an overlap is a crossfade (see
  [Audio](17-audio.md#overlaps-are-crossfades)).
- **Automation follows clips** (on by default): moving or copying a clip takes the track's automation under it
  along.
- **Reset track heights** (Alt+F) and **Collapse all tracks** (Alt+C): see
  [Resizing rows](04-tracks.md#resizing-rows).

## The song pane's grid and key

In the top bar, after the time signature and the swing, are two values:

- **Key** (the sharp sign ♯: **No key**, **A Minor**): the song's key. It opens the key picker for the whole song. The
  piano roll's key chip shows the key of the clip you edit, and a clip can have its own key there (see
  [Keys, scales and chords](10-scales-and-chords.md)).
- **Snap** (the magnet: **Adaptive**, **Bar**, **1/4** and so on): the grid for clips, the loop, markers and lanes on
  the timeline. The song pane has its own grid, apart from the piano roll's. So you can move clips by bars while you
  draw notes on 1/16. The menu is the same as the piano roll's, tuplets too (see
  [Snap and grid](07-piano-roll.md#snap-and-grid)). **Ctrl+1 / 2 / 3 / 4** change the grid of the pane under the
  mouse.

The editor inside the panel has no top bar. There they are two small icons after Select, Draw and **▾**, top left: a
magnet for **Snap** and a sharp sign (♯) for the **song key**. Point at one to see the current setting, and click it to
change it. If you drag the track column too narrow for them, the **▾** next to Select and Draw holds **Snap ▸** and
**Song key** instead.

## Time signature changes

The song starts in the time signature shown in the transport bar (**4 / 4**). To change it later in the song:

1. Right-click the ruler at the bar where it should change.
2. Choose **Time signature from bar 9…** (the bar you clicked), type the new one, such as **7/8**, and press
   **Enter**.

A chip such as **7/8** shows on the ruler, right of the bar number where the change starts. A chip at bar 1 shows the
song's own time signature. A chip works like the time signature in the transport bar:

- Drag its top or bottom number up or down, or turn the mouse wheel over it, to change that number.
- Double-click it to type a new one.
- Drag it sideways to move the change to another bar line.
- Right-click it to **Remove this change**.

What follows the changes: the bar lines and bar numbers on the ruler and the grid, snapping to bars, the metronome,
launch quantize (**1 bar** waits for the next bar line), the song position, and the files you export. Clips
don't move when you add a change: their place is counted in beats. A clip counts its own bars in the song's first time
signature, so its piano roll looks the same wherever it plays.

## Tempo changes

Draw tempo changes in the **Tempo** lane under the Master row:

![A 7/8 bar from bar 9 on the ruler, and a Tempo lane under the Master row: up to a faster tempo, held, then slower](images/tempo-lane.png)

- Right-click the **BPM** field in the transport bar and choose **Draw tempo changes (tempo lane)**. Or right-click
  the Master row's level bar and choose **Tempo lane: draw tempo changes**.
- The lane starts flat at the TEMPO knob's tempo. Draw points as on any lane (see [Automation](12-automation.md)). A
  held point makes a step, and a straight or bent line between two points makes a ramp.
- The lane's scale reads in BPM. **Range** in the lane's menu sets how far above and below the knob it reaches, from
  ±5 to ±160 BPM. A small range gives finer control.
- The lane is added to the knob: turning **TEMPO** moves the whole lane up or down.
- While the lane plays, the BPM field shows the tempo it plays.
- The lane plays only while **Plays** is set to **Timeline**. In **Clips**, the knob sets the tempo, and scene tempos
  work as before. With a cable in **CLOCK**, the clock sets the tempo and the lane waits. **Mute** the lane to play
  at the knob's tempo.
- Audio clips: a stretched clip sounds clean once the tempo has held still for half a second. While the tempo ramps,
  it plays its quick version, like tape, so its pitch moves with the speed.
- Exports: a MIDI file gets the tempo changes, with a ramp as a step every 1/16, and the time signature changes. A
  DAWproject file gets both as you drew them. Importing either file reads them back.

## Working with time: the range tool

To change a stretch of time across tracks, select a **range**: **Alt+drag** in empty space on the timeline, or use
the **Range** tool (Alt+R). Then:

| Key | What it does |
|---|---|
| **Delete** | Empties the range. Clips are cut at its edges. (With Ripple on, it deletes the time.) |
| **Ctrl+Shift+Delete** | Deletes the time: everything after it moves left. |
| **Ctrl+Shift+I** | Inserts silence as long as the range: everything after it moves right. |
| **Ctrl+D** | Copies the range right after itself. |
| **Ctrl+L** | Sets the song loop to the range. |

Range edits change clips and automation together.

## The song loop

The loop strip under the markers sets the song loop (see [The editor](03-editor.md#the-ruler-loop-and-markers)).
With the loop on, the timeline repeats that part. Notes never ring past the loop end. **Ctrl+L** with clips selected
loops around them.

## Recording what you launch

You can play the song live from the clips panel and keep the result on the timeline:

1. Open launch quantize (the clock above the track names) and turn on **Record into timeline**. It turns red.
2. Press play and launch clips and scenes as you like.
3. Stop the transport, or turn **Record into timeline** off.

Each clip you launched now sits on the timeline where it played. It is one undo step. With the song loop on, the last
pass wins.
