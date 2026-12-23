# 16. Problems and answers

## I press play but hear nothing

Check these in order:

1. **Is there an output module?** A track with notes but no output module shows an amber jack in its header. Add a
   **Track Out** (or **Drum Out** for drums) and make sure its screen shows the right track.
2. **Is the voice patched?** Track Out's **V/OCT** and **GATE** must go to your oscillator and envelope, and the
   sound must reach Rack's **Audio** module.
3. **Does the track play something?** With **Plays** set to **Clips**, a track only plays a launched clip: look for
   the play ring in its slot, or click the clip's ▶. With **Plays** set to **Timeline**, the timeline needs clips at
   the playhead.
4. **Is the track muted, or another track soloed?** Look at **M** and **S** in the track headers.
5. **Is a note muted?** Muted notes are hatched. Right-click them and choose **Mute / unmute**.
6. **Is Roll bypassed?** A bypassed Roll sends no gates.
7. **An audio track?** Audio comes out of **MAIN L** and **MAIN R** on the Roll panel: patch them into the Audio
   module (right-click Roll: **Connect MAIN to Audio module**). An amber dot beside MAIN, and **MAIN not patched**
   in the mixer, mean nothing is patched there. A clip marked **Missing file** has lost its file: right-click it,
   **Find in a folder…**.

## The output module says "No source", "Track deleted" or "Roll bypassed"

- **No source**: it can't find its Roll. Right-click it and pick one under **Source**. This happens when the
  Roll was deleted, or after pasting the output module alone into another patch.
- **Track deleted**: its track was deleted. Undo the delete, or pick another track with the arrows or the **Track**
  menu. Output modules never switch tracks by themselves.
- **Roll bypassed**: its Roll is bypassed (Ctrl+E on it, or its menu). Turn it on again.

## A key does nothing (or does something else)

- Keys go to the pane **under the mouse**. Move the mouse over the notes for note keys, over the song pane for track
  and clip keys.
- In the panel editor, keys only reach Roll while the mouse is over the panel.
- While **keyboard play** (Ctrl+K) is on, letter keys play notes instead of switching tools. Press Ctrl+K to stop.
- While typing in a field (a name, a value), keys go to the field.

## Chords play only one note

Look at the track's **Voices** (inspector or track menu). With a fixed number like 1, only one note plays at a time.
Choose **Auto**. Also check that your oscillator and envelope are polyphonic.

## Notes play at the wrong pitch

- Check that Track Out's **V/OCT** goes to the oscillator's V/OCT input, not FM.
- Tune the oscillator: Roll sends 0 V for C4.
- A **Transpose** device, a timeline clip's **Transpose**, or a **pitch bend** on the notes also change the pitch.

## The music doesn't follow my external clock

- Patch the clock into **CLOCK** on the top input row. The display should say **EXT CLOCK**.
- Set the right pulses per quarter note in the module menu: **CLOCK input** (24 PPQN for MIDI clock).
- Starting the transport starts the song on the next pulse. Send a trigger to **RESET** to restart the count.
- While a clock is patched, the tempo can't be dragged: it follows the clock.

## A clip doesn't start when I click it

While the transport plays, clips wait for the next **launch line** (by default the next bar), blinking yellow. Choose
**None** in launch quantize (the clock above the track names) to start clips at once.

## I recorded but got nothing

- Is the track **armed** (red ring)?
- Does **Record from** match your source (Any, REC CV inputs, MIDI) and the **MIDI channel** your keyboard sends on?
- Is the MIDI device chosen in **MIDI input (for recording)**?
- For CV: the gate must rise above 1 V to start a note.
- If you played nothing while recording, no clip is made. Try **Capture** (Ctrl+Shift+R) to keep what you played
  before pressing record.

## A control I moved wasn't recorded

- Did it really move? A value sent only once (a sound change, a fader's position) makes no lane, and nor does bank
  select.
- Is **MIDI controls with no lane** (the ▾ next to the record button) set to **Leave out**? Then only lanes you added
  record. The message after the take has an **Add lane** button.
- Are all 8 AUTO channels of the track in use? A message after the take says so. Delete a lane you don't need.
- Did it go to the track? A control the track has its own lane for records into that lane, under the track, not
  into the clip.

## Recording over the timeline deleted or doubled my notes

**Recording over timeline clips** (the ▾ next to the record button) decides: **Merge** adds to the clip that is
there, **Stack** puts a new clip on top and keeps the old one, **Replace** cuts the old clip where you recorded. Press
**Ctrl+Z** to undo the take. See [Where the recording goes](11-recording.md#where-the-recording-goes).

## My edit went wrong

Press **Ctrl+Z**. Every change in Tessera can be undone, including track deletes, recordings and opening a project.
While dragging, **Esc** cancels the drag.

## The panel editor is too small

Rack modules are always the same height. Zoom the rack in to make the panel editor bigger, maximize one pane with its
corner button, or open the **Full editor**.

## The editor is too small or too big

Open the full editor, click the **Roll ▾** menu at the top left and pick **Editor size**.

## Several Rolls: which one does an output module follow?

Give each Roll its own **Instance name** (module menu). Output modules show the name on their screen, and the
**Source** menu lists the names.

## Where is…

| Looking for | Find it in |
|---|---|
| Anything by its name | **Ctrl+P**, or the magnifier in the top bar (see [Find](03-editor.md#find)) |
| Swing | After the time signature in the top bar: **Off**, or a percentage |
| Time signature | The **4 / 4** numbers in the transport bar: drag, scroll or double-click to type |
| A time signature change later in the song | Right-click the song ruler → **Time signature from bar…**, then type it |
| Tempo changes | Right-click the BPM field → **Draw tempo changes (tempo lane)** |
| The key | The key chip in the notes header, or the song's key (♯) in the top bar |
| The timeline's grid | The magnet in the top bar |
| Count-in | The ▾ next to the record button |
| Devices for one clip only | **CLIP** on the upright switch at the left of the device strip, or a clip's menu › **Devices** |
| Ghost notes | **View** (the eye) in the notes header |
| Flats instead of sharps | **View → Name notes with flats** |
| Colour scheme | **Roll ▾ → Colour scheme** |
| Quantize | **Change notes** (the wand) → **Quantize…**, or **Q** |
| Clip length | The clip chip at the left of the notes header |
| Launch quantize | The clock above the track names (**1 bar**) |
| A clip that plays the next one by itself | A clip's menu › **Next action**, or the inspector's **Clip** tab |
| Holding every clip where it is | Launch quantize (the clock) → **Next actions** off |
| Back to the timeline after launching a clip | One track: the ↩ at the end of its row in the clips panel. All: the ↩ at the top of that column, or the timeline half of the Plays switch, which shows ↩ |
| Ripple, Stack, Automation follows clips | The ▾ next to Select and Draw in the song pane |
| MPE input | The ▾ next to the record button |
| Merge, Stack or Replace when recording on the timeline | The ▾ next to the record button: **Recording over timeline clips** |
| Whether moved MIDI controls get a lane | The ▾ next to the record button: **MIDI controls with no lane** |
| Recording a lane (the old lane arm) | Arm the track; the lane menu's **Recording ▸ Records from** picks the source |
| Automating a rack knob | Right-click the track: **Add automation lane ▸ Automate a knob: touch it in the rack** |
| A sustain, mod wheel or other CC lane | Right-click the track: **Add automation lane ▸ MIDI control** |
| The row of icons under a track's lanes | Right-click the track: **Add automation lane ▸**, or **Add automation** on the inspector's **Track** tab |
| An LFO (or Steps, Random, Curve, Ramp) moving a rack knob | **Add automation lane → Modulator**, then **Mapped knobs ▸ Map a knob** in the lane's menu |
| The clip tools (launch quantize, stop all, snap) while a lane is edited | In the song pane's corner, as always: the curve toolbox now sits on the lane itself |
| Stamp a shape and Randomize on a lane | The curve toolbox's shapes: Wobble, Ramp, Swell, Steps, and Jitter for random |
| Smooth, Invert, Copy shape and the other curve tools | Click a lane: the curve toolbox opens on top of it |
| A curve inside each note, besides timbre and pressure | Press **N** in the piano roll, then the curve's name → **Add note curve**, or the lower lane's **⋯** menu |
| A clip that moves a knob, the volume or the pan | Open the clip, press **A** (see [Clip automation](12-automation.md#clip-automation)) |
| The timbre or pressure strip above the selected notes | Gone: press **N** in the piano roll to edit the curve on every note, with the curve toolbox |
| Notes that look pale and can't be moved | You are editing their curves. Press **N** or **Esc** to go back to the notes |
| The **Curves** button after Snap | It is now a switch beside the clip's name: notes or curves (**N**) |
| Bending notes by picking Pitch in the lower lane | **N**, then **Pitch** (picking Pitch in the lower lane still does it); **N** or **Esc** to move notes again |
| A lane's modulator settings | Click its chip (**~ LFO**) in the lane header |
| A playhead coming in and dropping out | A chip's right-click menu → **On** → **Modulate, automate…** (a Curve modulator) |
| A curve, a modulation or a lane on a device setting | Click its tag: **Modulate, automate…** in its panel |
| How far a lane or modulator moves a setting | The thin bar under its tag; hover the tag for the values |
| A playhead's rarer settings (Notes, Invert, Length, Path…) | Right-click its chip on the Playheads card |
| Devices in the small editor | The devices icon at the left of the lower pane's header, as in the full editor |
| A playhead's segment moving as the song plays | Right-click the segment on the piano roll's ruler |
| What a Curve moves, its CV out | **Moves ▾** in the curve pane's top row |
| Every shortcut | Press **?** in the editor |
| The mixer | The mixer icon at the left of the lower pane's header (once a track makes sound), or **F5** |
| Where audio comes out | **MAIN L** and **MAIN R** on the Roll panel |
| Launching clips from a MIDI controller | **Roll ▾ → Clip control**, or right-click the Roll panel → **Clip control** |
| A clip's tempo, follow tempo, sound type | Right-click the audio clip, or the inspector's **Clip** tab |
