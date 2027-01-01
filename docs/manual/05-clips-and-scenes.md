# 5. Clips and scenes

A **clip** is a short piece of music on one track, such as a 4-bar bass line. Clips loop. You start (launch) them
while the music plays. A **scene** is a column of clips, one per track, that
you launch together: "Intro", "Verse", "Chorus".

## The clips panel

The clips sit between the track headers and the timeline. Each **row** is a track. Each **column** is a scene, with
the scene's ▶ and name on top.

![Clips playing: the Chorus scene is running](images/clips-playing.png)

The clips form a grid: each slot fills its track's row. At the usual height a slot shows ▶, the name, and
its notes in miniature under the name (beside it in a wide slot), with a line for its automation. The ▶ is a strip down the slot's whole left side, so it is an easy target at any height.
Make a track taller (drag the bottom edge of its header) and its slots grow with it: from about twice the usual
height the name sits on its own line at the top, right of the strip, and the notes fill the room below it.

A slot can look like this:

| Slot | Meaning |
|---|---|
| Dark, sunken, with a faint ■ | Empty. Click the ■ to stop the track. |
| Coloured, with a name and ▶ | A clip, ready to launch. |
| Bright, with a ring around ▶ | Playing. The ring fills up as the clip loops. |
| Blinking yellow ▶ | Waiting to start at the next launch line. |
| Red | Recording into this slot. |

![Verse queued: its triangles blink yellow until the next launch line](images/clips-queued.png)

**F2** (or the **›** handle on the clips' right edge) widens the clips across the song pane, for performing; the
timeline keeps whatever room the scenes leave. Press it again to go back to where you were. You can also drag the clips' right
edge. **Shift+wheel** scrolls through scenes.

## Making clips

- **Double-click an empty slot.** A one-bar clip appears, is selected, and opens in the piano roll.
- Or select a track and **double-click the piano roll**.
- New clips are called "Clip 1", "Clip 2" and so on. Rename them from the clip's menu.
- A new clip on a track that plays nothing starts launched. Press play and you hear it.

## Launching and stopping

- **Click ▶ in a slot** to launch that clip.
  - While playing, it waits for the next **launch line** (by default the next bar), blinking yellow. Then it starts
    exactly on time.
  - While stopped, it starts at once and starts the transport.
- **From the keyboard:** with the mouse over the clips, or after **F2**, the **arrows** move from clip to clip and
  **Enter** launches the selected one. A bright outline shows it. On an empty slot, Enter stops the track. **Delete**
  and **Ctrl+D** delete and duplicate the clip.
- **Click ▶ on a scene's header** to launch the whole column. Tracks with an empty slot in that scene stop.
- **Click the ■ in an empty slot** to stop that track (at the launch line).
- **Stop all** (the ■ next to launch quantize above the track names) stops every clip at the launch line.
- Only one clip plays per track. Launching another one replaces it at the launch line.
- A clip with looping off plays once, then the track stops.

When you press play later, the clips that were playing start again. If no clip is launched at all, play starts the
scene picked on the panel (the first scene, unless you pick another with **PREV** and **NEXT**), so play always
plays something.

## Launch quantize: when clips start

Click the clock (above the track names; it reads **1 bar**) to choose the launch line.

![The launch quantize menu](images/launch-menu.png)

- **None** starts clips at once.
- **1/16**, **1/4**, **1 bar** (default), **2 bars**, **4 bars** wait for that line. Lines follow the song's bar
  numbers.
- A clip can have its own setting: right-click it, **Launch quantize**. "Song setting" uses the menu above.
- Clicking a ruler to move the playhead while playing waits on the same lines, landing on the beat you clicked.
  See [The editor](03-editor.md#the-ruler-loop-and-markers).
- **Record into timeline** writes what you launch onto the timeline. See [The timeline](06-timeline.md#recording-what-you-launch).
- **Next actions** (on by default) lets clips move on by themselves. Turn it off to hold every clip where it is. See
  [Next actions](#next-actions-clips-that-move-on-by-themselves).

## Editing clips

- **Click a clip** to show it in the notes pane below.
- **Drag** a clip to another slot to move it. Hold **Ctrl** or **Alt** to copy it. Dropping on a slot that has a clip
  replaces that clip.
- **Drag a clip onto the timeline** to place it there. The timeline copy is **linked**: change the notes in one and
  both change.
- **Drag a timeline clip onto an empty slot** to link it into that slot.
- **Delete** removes the last clicked clip. **Ctrl+D** copies it into the slot below (a new scene is added if that
  slot is taken).

### The clip menu

Right-click a clip in a slot:

| Item | What it does |
|---|---|
| **Launch** | Same as its ▶. |
| **Edit this scene's clips together** | On a note clip: shows the other clips of the scene dimmed in the piano roll, so you can write parts that fit. See [The piano roll](07-piano-roll.md#editing-several-clips-together). |
| **Rename** | A new name for the clip. Every place that uses the clip shows it. |
| **Colour** | **Track colour** (the default: it follows the track) or one of 16 colours, for the slot and every copy of the clip on the timeline. Handy to tell takes apart, such as record, overdub and play clips. Its notes take the colour too. |
| **Duplicate**, **Delete** | As above. |
| **Loop** | On: the clip repeats. Off: it plays once and stops. |
| **Launch quantize** | This clip's own launch line. |
| **Next action** | What the clip does by itself after a few loops: play the next clip, a random one, and more. See [Next actions](#next-actions-clips-that-move-on-by-themselves). |
| **Length** | **×2 longer** (half speed), **×½ shorter** (double speed), or a typed percentage. Notes, loop and automation all stretch, and every timeline use grows or shrinks with it. |
| **Key…** | The clip's own key, or the song's. |
| **Devices** | Whether the clip plays through the track's devices or its own, and deleting its own (see [A clip's own devices](13-devices.md#a-clips-own-devices)). A slot with its own devices shows a small device card at the right of its name. Hover it to be told what it means. |
| **Automation ▸** | The clip's curves: open one, or add one. See [Automation](12-automation.md). |
| **Place on the timeline at the playhead** | Puts a linked copy on the timeline at the playhead. |
| **Files ▸** | **Export as MIDI…** saves this clip as a MIDI file. **Save as Tessera clip file…** and **Replace with Tessera clip file…** reuse a clip in another patch, as a `.tessera-clip` file. |
| **Learn MIDI** | Then press a pad or key: it launches this clip. |

On a note clip, **Bounce notes to a new track…** makes a new clip from what it plays, on a new track in the same scene.

Right-click an **empty slot** for: **Create clip**, **Import MIDI file…** and **Load a Tessera clip file…** (note
and drum tracks), **Import audio file…** (audio tracks), **Stop the track now** and **Has a stop button**. An empty
slot normally has a stop button (the small square): launching its scene stops that track. Turn **Has a stop button**
off and the slot is blank: its scene leaves that track playing whatever it plays, and
clicking the slot does nothing. Use it for a part that should keep going while other scenes change.

### Clip length and loop

The clip chip at the left of the notes header ("Lead · Hook · 4 bars ▾") changes the clip shown below:

- **Rename…**, **Loop** on or off.
- Lengths of **1, 2, 4, 8 or 16 bars**.
- **Double**: twice as long, with the notes copied into the new half (great for building variations).
- **Halve**: half as long.
- **Save as Tessera clip file…**, **Export as MIDI…**.
- **Track**: jump to the previous, next or any track.

In the piano roll's ruler, the coloured loop bar shows the clip's loop. Drag its ends to change it. If you draw notes
past the end of a looping clip, the clip grows to hold them, in whole bars.

## Next actions: clips that move on by themselves

A clip can launch another clip by itself once it has played for a while. For example: play the bass line 4 times,
then the next one. Or: after every loop, pick a lead line at random. Your song plays itself, and changes as it goes.

Right-click a clip → **Next action**, and pick what it does:

![The Next action menu of a clip](images/next-action-menu.png)

| Action | What happens |
|---|---|
| **Keep looping** | Nothing (the default). The clip loops until you launch something else. |
| **Play next** | The clip to the right, skipping empty slots. After the last clip, the track stops. |
| **Play previous** | The clip to the left. Before the first clip, the track stops. |
| **Play first**, **Play last** | The first or the last clip on the track. |
| **Play random** | Any clip on the track. It can be the same clip again: then it starts over. |
| **Play other** | A random clip, but never the one that just played. |
| **Round robin** | The next clip, and after the last one the first again. The track goes round and round. |
| **Go back** | The clip that played before this one. |
| **Stop** | The track stops. |
| **Back to timeline** | The track plays the timeline again, in either Plays mode. |

In the same menu:

- **After**: how long the clip plays first. Count **loops of the clip** (the default is 4) or **bars**. A clip with
  looping off plays once, then does its action.
- **How often**: **Always**, or a chance such as **75%**. The rest of the time the clip does its **Otherwise** action
  instead. For example: 75% **Play next**, otherwise **Play other**. With **Keep looping** as the Otherwise action,
  the clip plays another round and rolls again.
- **Pick from**: the **whole track**, or **this block**. A block is a run of clips with an empty slot on each side. So
  one track can hold two groups of clips, for example verse parts and chorus parts, and the next actions stay in
  their own group.

The inspector (**I**) has the same settings on its **Clip** tab, under **Playback**, when a clip in a slot is selected,
with a sentence that says what will happen, such as "Plays 4 times, then Bass 2."

**On the slot.** A clip with a next action shows a small tag at its right: the action's icon and its count, such as
→ **4** (4 loops) or ↻ **8 bars**. While the clip plays, the tag counts: **2/4** means the second of four loops. One
launch line before the action, the clip that comes next blinks yellow, as a launched clip does. So even a random pick
shows before it plays. A narrow slot shows the icon alone.

**You stay in charge.** Launching a clip yourself always wins over a next action. To hold everything where it is,
turn off **Next actions** in the launch quantize menu. The tags fade, and every clip keeps looping until you turn it
back on.

Next actions work in the launcher. A track that plays the timeline doesn't use them, and **Record into timeline**
writes the clips they launch onto the timeline as it would your own launches.

## Scenes

- **Click a scene's ▶** to launch it.
- **Double-click a scene's name** to rename it.
- Right-click a scene's header for: **Launch**, **Rename**, **Colour**, **Tempo** (a tempo the song jumps to when the
  scene launches), **Insert scene above / below**, and **Delete**.
- Click **+** after the last scene to add one. A song has up to 64 scenes.

### Scenes from the panel

The Roll panel can launch scenes without the editor: **PREV** and **NEXT** pick a scene, **LAUNCH** starts it,
**STOP ALL** stops all clips. The **SCENE** and **LAUNCH** inputs do the same from CV, so a sequencer or a MIDI
keyboard can switch your song's parts. The picked scene shows on the display and is outlined in the editor.

## Launching clips from a MIDI controller

**Roll ▾ → Clip control** in the editor (or right-click the Roll panel → **Clip control**) sets up a MIDI controller
to launch clips. There are three ways, and
you can use them together.

**A pad grid.** Pick your controller under **Controller**: **Launchpad X**, **Launchpad Mini MK3**, **APC mini MK2**,
or **Any 8x8 pads (notes)** for other pad controllers. Then pick it under **Controller input**, and for the first
three also under **Controller lights (its MIDI out)** (on a Launchpad, its **MIDI** port, not its DAW port). The pads
show 8 tracks by 8 scenes of the launcher, outlined in the editor:

| On the controller | What it does |
|---|---|
| A pad | Launches that slot's clip. A pad with no clip stops its track (as an empty slot's ■ does). |
| The right column (Launchpad), the scene buttons (APC mini) | Launch that row's scene. |
| The track buttons (APC mini) | Stop that track. |
| The arrows (Launchpad), Shift + the last four track buttons (APC mini) | Move the 8x8 window a track or a scene. |
| The top row's last button (Launchpad) | Stops all clips. |

The pads light up as the launcher does: a clip in its own colour (dim while it waits), pulsing while it plays,
flashing while it waits to start or stop, red while it records. Clips start on the launch quantize, as when you
click them. For **Any 8x8 pads**, set the note of the **Bottom-left pad**; those controllers get no lights.

**Learned controls.** Right-click a slot or a scene → **Learn MIDI**, then press any pad, key, button or pedal on
the controller: it now launches that slot or scene. A slot with a learned control shows a small dot in its corner;
the menu names the control (**Note C3, ch 1**) and has **Forget MIDI**. A learned control wins over the grid, and
**Clip control → Forget learned controls** clears them all.

**Program changes.** With **Program changes launch scenes** on, program change 1 launches the first scene, 2 the
second, and so on: handy for foot controllers and set lists. **Channel** limits learned controls, the note pads
and program changes to one MIDI channel.

The controller settings are saved with the patch (not in project files: the devices belong to your setup).

## What plays: clips or timeline

The **Plays** switch in the transport bar (and **PLAYS** on the panel) decides what the tracks play:

- **Clips**: each track plays the clip you launched. The timeline is silent. Switching to Clips with no clip
  launched starts the scene picked on the panel (on the launch line while playing).
- **Timeline**: each track plays the timeline from left to right.

The section that plays is framed in green while the transport runs. The other one is dimmed, but you can still edit
it.

**Launching over the timeline.** While the timeline plays, you can still launch a clip. That track then leaves the
timeline and plays the clip. Its timeline lane is dimmed.

**Back to the timeline.** A track can go back to playing the timeline in either Plays mode. Like a launch, it waits
for the next launch line (at once while stopped), and its ↩ blinks yellow until then.

- **One track:** click the ↩ at the right end of its row in the clips panel. Each track has one there, in a column
  that stays put while you scroll the scenes. It is faint when the track already plays the timeline. While the clips
  play, a track you send back plays the timeline on its own: its timeline row lights up while the rest stay dimmed,
  and launching a clip on it takes it off the timeline again.
- **Every track:** click the ↩ at the top of that column. While the timeline plays, **Timeline** on the Plays
  switch does the same: it shows a ↩ instead of its ▶ while some tracks play launched clips. On the panel,
  **TIMELINE** is only outlined then, not filled: click it to do the same.
- **By itself:** give a clip the next action **Back to timeline**. See
  [Next actions](#next-actions-clips-that-move-on-by-themselves).

Switching the Plays switch starts afresh: on Timeline every track plays the timeline, on Clips none does.
