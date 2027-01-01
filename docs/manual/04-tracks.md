# 4. Tracks

A track is one part of your song: a bass line, chords, a lead, drums. Each track has its own clips, its own notes
and its own output module. A song has 1 to 64 tracks.

## Three kinds of track

- **Instrument tracks** play notes with pitch. Each plays through a **Track Out**. A track can play up to 16 notes
  at once.
- **Drum tracks** play drum sounds. Each sound is a "lane" with its own trigger output. They play through a
  **Drum Out**. Drum tracks open in the drum editor. See [Drums](09-drums.md).
- **Audio tracks** play audio files: loops, hits, recordings. They play out of **MAIN L** and **MAIN R** on the
  Tessera panel, through the mixer. Dropping a file makes one. See [Audio](17-audio.md).

A new song has three instrument tracks and one drum track.

## The track header

![Track headers, clips and the timeline](images/clips-playing.png)

Each track has a header row on the left:

- **The colour tile** with the track number. A drum track also shows a small drum.
- **The arrow** (▸ after the number): opens everything under the track, in one place. First the track's own
  automation lanes and **+ Add automation**, then its parts (each drum lane or input), its sends and the sends it
  receives. A part has its own arrow for its lanes and sends. Next to each arrow, one dot per row it
  would open. A track with nothing under it has a small curve there instead: click it to add
  automation. See
  [The mixer](18-mixer.md#parts-and-sends-in-the-track-rows).
- **The name.** Double-click it to rename. Enter keeps the new name, Esc cancels.
- **Where it comes from**, in small grey words with an arrow in the source's colour: **← Bass** on a track that plays
  Bass's notes (its **Input**), **← 2 sends (Drums, Keys)** on a track others send sound to. A track that plays
  another track's notes opens tall enough to show this on a line of its own; in a row you made short, the words sit
  after the name and go first when there is no room. Click them for the menu that sets it.
- **An amber jack** appears left of the arm button when the track has notes but no output module plays it. Click it
  to add a Track Out (a Drum Out for a drum track) bound to this track, in the first free space right of Roll.
  The track menu has the same command, **Add a Track Out for this track**, for any track. Both are one undo step.
  Once the track has one, the menu offers **Show Track Out in the rack** and **Add another Track Out** instead.
- **Arm** (the ring): arms the track for recording. It turns red while armed. See [Recording](11-recording.md).
- **M** mutes the track. **S** solos it.
- **The level line** (audio tracks): a second line with the volume, its dB value and a pan knob. See
  [The mixer](18-mixer.md#levels-in-the-track-rows).

Click a header to select the track. The piano roll then shows its clip.

## Adding and removing tracks

| To do this | Do this |
|---|---|
| Add an instrument track | **Ctrl+T**, or the note icon in the **Add a track** row under the last track |
| Add a drum track | **Ctrl+Shift+T** (with the mouse over the song pane), or the drum icon in that row |
| Add an audio track | The audio icon in that row, or drop an audio file (see [Audio](17-audio.md)) |
| Add a track at a spot | Right-click empty space in the headers or the timeline |
| Add an instrument track quickly | Double-click empty header space |
| Duplicate a track | **Ctrl+D** after clicking its header, or the track menu. The copy gets its own clips. |
| Delete a track | **Delete** after clicking its header, or the track menu. A song always keeps one track. |

New tracks go right after the selected one.

When you delete a track, an output module that played it shows **Track deleted** and goes quiet. Undo the delete and
it plays again. Clips that only that track used are deleted with it; clips shared with other tracks stay.

## Selecting several tracks

- **Shift+click** headers to select a range. **Ctrl+click** to add or remove one.
- Mute, solo, colour and voices then change every selected track at once.
- **Ctrl+Up** and **Ctrl+Down** select the track above or below.

## Mute and solo

- **M** (or the **M** key) mutes. A muted track sounds nothing, at once: its notes stop and its automation output
  stops following its lanes (a channel with nothing playing holds its last value, as with a muted lane).
- **S** solos a track: only soloed tracks play. Clicking **S** on another track adds it to the solo.
- Solo a track that receives sends, such as a reverb, and the tracks that send to it keep playing into it. You hear
  only what comes out of the soloed track.
- **Shift+click S** solos only this track and un-solos the others.
- **Alt+S** adds the selected tracks to the solo.
- The **Tracks** submenu in Roll's module menu also mutes and solos, without opening the editor.

## Reordering and groups

- **Drag a header** up or down to move the track. A line shows where it will land.
- **Ctrl+G** puts the selected tracks in a **group**. A group header gets a fold arrow. Folding hides the group's
  tracks and shows their clips on one row. Folding is only a view: it doesn't change the song.
- Drop a track on the lower half of a group header to put it in that group. Drag a group header to move the whole
  group.
- **Ungroup** is in the group's right-click menu.
- Groups can't hold other groups.

## Resizing rows

- Drag the bottom edge of a header to make the row taller or shorter. **Alt**+drag resizes every track.
- Double-click the bottom edge to switch between short and tall.
- **Shift+F** fits all tracks in the pane.
- **Alt+F** puts every track and automation lane back to its usual height. Press it again to get your own heights back.
- **Alt+C** collapses all tracks: it closes the rows under them (lanes, parts and sends), in the mixer too. Press it again
  to open the ones that were open. Groups stay as they are.
- Both are also in the menu of the arrow beside the song pane's tools, under **Tracks**.
- Drag the right edge of the headers to make the whole column wider or narrower, for longer names, dB values and
  where a track comes from. Double-click that edge for the usual width. Each editor (the full one and the in-panel
  one) keeps its own width, saved with the patch.

## The track menu

Right-click a track header for its menu.

![The track menu, with the Input submenu open](images/track-menu.png)

The menu starts with the track itself, then how it plays and records, its lanes, where its sound goes, grouping, and
adding tracks last.

| Item | What it does |
|---|---|
| **Rename / Colour / Duplicate / Delete** | As above. **Colour** is one of 16 track colours. Clips and notes take the track's colour, unless a clip has a colour of its own (right-click the clip, **Colour**). |
| **Group** | Groups the selected tracks. |
| **Voices** | How many poly channels the Track Out sends. **Auto** (the default) sends as many as the track ever plays at once: a part with 3-note chords sends 3, an Echo adds room for each repeat, and with playheads each channel gets its own voices (more for one faster than 1x). Or pick a fixed number from 1 to 16 (with playheads, for each channel: the menu then reads, for example, **4 per channel (12)**, with the total the track sends). **1** makes the track mono: keys you play overlapping sound legato and record as [ties](08-shaping-notes.md#ties-and-glides). **Allocation** (at the bottom of the menu) decides which channel a new note takes: **Rotate** (the default) takes the next free one, so release tails ring out; **Reuse** puts each pitch back on the channel it played on last; **Reset** takes the lowest free one, and notes that start together (even strummed) go low to high, so channel 1 is always the bass of a chord; **Channel** plays each note channel on the poly channel of the same number (note channel 3 on poly channel 3), so one Track Out sends a separate line per channel, and **Auto** sends as many channels as the highest note channel the track uses. Every pass of a loop lands its notes on the same channels, a tied note keeps its channel, and a playhead's notes take its own first free voice under Rotate, so a one-note line sends one channel. |
| **Input** | Note and drum tracks. What the track plays besides its clips. See below. |
| **Recording ▸** | **Armed for recording**, **Record from**, **MIDI channel** and **Monitor while armed**. See [Recording](11-recording.md); for audio tracks, [Audio](17-audio.md#recording-audio). It says **Armed** on the right while the track is armed. |
| **Show lanes, parts and sends** | Opens the track's arrow, as above. |
| **Add automation lane ▸** | A lane for the volume, the pan, a knob in the rack or a MIDI control, one moved by a modulator, or an empty one. See [Automation](12-automation.md#adding-a-track-lane). |
| **Output ▸** | **Show Track Out in the rack** and **Add a Track Out for this track** (**Drum Out** on a drum track). See above. |
| **Sends** | Tracks that make sound: where the track goes after its fader (**To the Master** or **Only its sends**), its sends with their levels, and **Send to ▸**. See [The mixer](18-mixer.md#sending-to-other-tracks). |
| **Bounce audio to a new track…** | Records what the track sounds like onto a new audio track. Shown when the track makes sound. See [Audio](17-audio.md). |
| **Bounce notes to a new track…** | Note and drum tracks. Makes a new track from the notes, at once. See below. |
| **Import audio file…** | Audio tracks. Puts a file on this track. See [Audio](17-audio.md). |
| **Import MIDI file…** | Note and drum tracks. Puts a MIDI file on this track's timeline, in the first empty space long enough for it, starting on a bar line. With nothing on the track it goes at bar 1. A message says which bar. See [Importing MIDI files](14-files.md#importing-midi-files). |
| **Link identical clips** | Shown when timeline clips on this track play exactly the same thing: they become linked. |
| **Add track ▸** | **Instrument track**, **Drum track** or **Audio track**, added after this one. |

Click a track's name and the [inspector](08-shaping-notes.md#the-inspector) shows its **Track** tab, with the same
settings: **Voices**, **Input** (**Notes from**, **Record from**, **Arm**), **Output**, **Automation** (its lanes: **Edit curve** opens one in
the timeline, **Add automation** adds one) and **Sends**. **Module** names
the output module that plays the track (**Track Out**, or **Track Out +1** when there is one more); click it to show the
module in the rack or add another. A track with none shows **Add Track Out** (**Add Drum Out** on a drum track): click
it to add one, bound to the track, right of Roll. A track that makes sound also has its **Volume** and **Pan** there.

## Bounce notes to a new track

Right-click a note or drum track, a clip on the timeline or a clip in the clips panel, and choose **Bounce notes to a
new track…**. It takes no time and nothing has to play. **Ctrl+B** opens this on a track that makes no sound.

- **Length**: the selected clips, the selected area or the whole track. Clips you didn't select stay out.
- **Notes**: **As it plays** has the devices and playheads applied. **As written** is the clip's own notes.
- **Playheads**: all of them, each on its own channel on the one new track, or just one.

**As it plays** gives you what recording the track's pitch, gate and velocity would give. A track whose **Input** plays
another track's notes has those in its bounce too, through its own devices, even when that track is muted (see
[A track that plays another track](#a-track-that-plays-another-track-input)); **Whole track** then runs over that
track's clips as well. **As written** stays the track's own clips.
Devices on **New each pass** and clips on **New** roll fresh for the bounce; its message offers **Keep it**. Curves and lanes that turn a
device, a Motion device or a playhead setting are in the notes, at the moment each note plays.

The rest of the track's signals come along too. Each note keeps its own bend, timbre and pressure curves. AUTO jacks come
across to the new track, one per jack, with the clip's own lanes and any curves sent to the jack combined in. Pitch bend
and pressure lanes come across too.

The result is one clip on a new track under the original, with no devices, in one undo step. A clip from the clips
panel lands in the same scene on the new track. To bounce what a track sounds like, choose **Bounce audio to a new
track…** (see [Audio](17-audio.md)).

## A track that plays another track (Input)

This is for note and drum tracks, and it only lists those: audio tracks have no notes to give or take, so an audio
track has no **Input** item.

A track can play notes from somewhere else, all the time, without being armed. Set this in **Input**:

- **Nothing** (the default): the track plays only its clips.
- **External**: notes coming in from MIDI or the REC CV inputs.
- **Another track's notes**, either **after its devices** (what it really plays, such as an arpeggio) or **before
  its devices** (its clips as written).

The notes go through this track's own devices. So one melody can drive a second track that adds a chord, or an
arpeggio, with its own synth. The track's own clips keep playing too.

- The track's header says where its notes come from: **← Arp** under its name, the arrow in Arp's colour.
- On the timeline, the other track's clips show in this track's row as faint ghosts with a dashed border and their
  notes, named **From Arp: Verse**. They show where notes come in. Where this track has a clip of its own, the
  ghost is hidden under it. You can't select or move a ghost: clicks and drags work as on empty space, so you can
  still draw this track's own clips over it. Double-click a ghost to open the clip it shows. To make a new clip
  where a ghost is, draw it with **Draw**, or right-click → **Create clip here**.
- A muted track still feeds the tracks that listen to it, like a MIDI send.
- Tracks that already listen to this one are greyed out in the menu, so you can't make a loop.
- If the source track is deleted, the menu shows **Missing track** and nothing plays until you undo.

![Lead takes the notes of Chords: Chords' clips show as ghosts in Lead's row, Lead's own Hook on top](images/ghost-clips.png)

Use a **Note Filter** device set to a MIDI channel to pick out one part of the other track. See
[Shaping notes](08-shaping-notes.md#midi-channels).
