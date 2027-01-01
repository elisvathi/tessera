# Changelog

What is new in each version of Tessera. The
[user manual](https://github.com/elisvathi/tessera/blob/main/docs/manual/README.md) explains every feature in full.

## 2.1.5

### The editor

- **Ctrl+Enter opens and closes the full editor**, with the mouse anywhere on the panel.
- **Alt+F puts all tracks back to their usual height, and Alt+C closes the rows under all tracks.** Press the same key
  again to go back.
- **Zoom to fit (F) shows every note**, at the height of the pane you press it in.
- **Notes take their clip's colour**, and so do their curves and the lit keys.

### Fixed

- **A bounced or soloed track that receives sends is no longer silent.** The tracks that feed it keep playing their
  notes.
- **A tied line pasted into another clip plays at once**, and no longer takes a note away from a held chord.

## 2.1.4

### The editor

- **A calmer device strip.** Each device is a row of small pictures, with one row of icon controls under each picture. A
  modulator's settings open beside its device and take far less room.
- **The curve toolbox opens on top of the lane** you edit, as in the other curve editors.
- **The top bar's icons are smaller**, like the rest of the editor's, and the song's maximize button is there too.
- **+ Add automation** stands right under a track's lanes.
- Settings go by their usual names, such as Polarity: Bipolar or Unipolar.

### Fixed

- **Less CPU for note curves.** Songs with recorded or detailed note curves cost much less while they play.
- **Tied notes keep their pitch line whole** when you move one of them up or down. Spikes could appear at the joint.
- A part of a crowded curve can be picked again: drag sideways along it.

## 2.1.3

### Curves

- **One curve toolbox** in every curve editor: automation lanes, note curves, the Curve modulator and drum hits. Pick a
  part, then scale, stretch, tilt or move it, smooth it, simplify it, reverse it, or fade it.
- **Shapes** (wobble, ramp, swell, steps and jitter) with handles for depth and speed. You hear a shape before you keep
  it.
- **Note curves:** up to eight named curves inside each note, sent per voice from Auto Out.
- A tie's glide and the note's pitch curve are now one line.

### Automation

- **Clips have their own automation**, with a Record switch and knob mapping.
- **Modulators on lanes:** add an LFO or any other modulator to a lane, or start a lane from one.

### Timing

- **Tempo changes:** a Tempo lane on the timeline.
- **Time signature changes** anywhere on the timeline.
- **Quintuplets and septuplets** in the snap grid, the note devices and the modulators, and more playhead speeds.

### The editor

- **Find** (Ctrl+P) reaches any track, clip or command. Each view has a key, and the shortcuts have a new sheet.
- The Inspector has Note, Clip and Track tabs, menus have icons, and devices take less room.
- **Notes paste at their original time** on another track.
- A tie stays on the note it was made with.
- More drum kits.

### Fixed

- **Windows: files with letters like ö in their name or folder** now open, and takes, renders and exports are written
  there too.
- **Level sliders no longer jump to 0 dB** from far away, so small levels can be set on the short sliders in the track
  headers.
- A synced LFO on Restart Free no longer jumps back when the song loops.
- A device setting that an old song didn't have loads at its default.

## 2.1.2

- **Fixed a crash when a DAW reopens a project** with a Roll in it, while Rack runs as a plugin. Projects saved with
  2.1.0 or 2.1.1 are not damaged: they open again with this version.

## 2.1.0

The biggest release so far. Tessera now plays audio as well as notes, mixes every track, and can read one clip with
many playheads at once.

### Audio tracks

- **Drop a sound file** (WAV, AIFF, FLAC or MP3) on the panel or into the editor to make an audio clip. Tessera
  guesses its tempo and whether it is a loop or a one-shot, and keeps it in time with the song.
- **Stretch and pitch** clips independently. Clips follow the TEMPO knob and stay in tune.
- **The audio editor** in the lower pane: cut, move, trim, fade and crossfade parts of a clip, reverse, normalise,
  quantize, and render to a new file. The file itself is never changed.
- **Hits and warp markers:** find the hits in a file, split at them, turn them into drum triggers, or pin them to
  the beat.
- **Record audio** from a track's input, keeping every pass as a take. Comp the best parts by dragging across the
  takes. A metronome and a recording offset you can measure help it line up.
- **Bounce** a track's sound (effects included) to a new audio track, or its notes to a new note track.
- **Export** the master, or the master and every track as stems, to WAV or FLAC.
- Audio goes out of the Roll's new **MAIN L/R** jacks, with a meter on the panel.

### The mixer

- **A strip for every track that makes sound**, plus the master, with fader, pan, mute, solo and meters. It opens in
  the lower pane, beside the notes and the devices.
- **Sends** from any track to any other track, for shared reverbs and delays.
- **Effect loops:** patch a Track Out's OUT through any Rack effect and back into its IN, then set the dry-wet Mix.
  Works on the master too.
- **Group strips** that sum a set of tracks, **drum lane strips** with a level and pan per lane, and **input strips**
  for each source patched into a track.
- **Automate** faders, pans, sends and parts with lanes, or record your moves while the track is armed.
- The track headers show each track's level and live meters. One arrow opens a track's lanes, parts and sends right
  under it.

### Playheads

- The **Playheads** device reads one clip with up to 16 playheads at once. Each has its own speed, direction,
  segment, repeats, offset and note order. One melody becomes a canon, a bass line or a texture that keeps shifting.
- Each playhead can have **its own devices and its own output channel**, so it can play a different sound.
- **Bend a playhead's speed** with a Speed curve, and space its repeats with ready-made shapes.
- The piano roll shows every playhead's path, and lights each note in the colour of the playhead playing it.

### Motion, curves and modulators

- The **Motion** device makes chosen notes drift while the clip loops: rise a step each pass, slide later, swell in
  velocity. The written notes stay as they are, and the piano roll shows where each note really plays.
- **Curve** modulators draw how any setting changes over time, or by one value for each pass of the clip.
- Modulators live in three places: **song**, **track** and **clip**. **Macro** faders turn many settings at once.
  Drag modulators between places, or copy and paste them.
- **One dice for randomness:** random devices can keep their numbers or roll new ones every play.

### Devices

- **A clip can have its own devices** instead of its track's, so two clips on one track can sound different.
- **Arpeggiator:** an editable **Pattern** grid with velocity, gate, octave and pitch per step, and many new orders
  (Converge, Diverge, Walk, Thumb, Pinky, Shuffle and more).
- A new **Note Repeat** device.
- Device cards show their settings as **small pictures with tags you drag**. Cards fold to a thin rail.
- A Note Filter can keep a set of channels, not just one.

### Notes and playing

- **Ties and glides:** tie notes so they play without a new gate, and glide across the joint.
- **Voice allocation** you choose per track, including **Channel**: note channel N always plays on poly channel N.
- **Next actions:** a clip can launch the next one by itself after a number of loops or bars, with a chance.
- **Launch clips from a MIDI controller.**
- Bring tracks back to the timeline one by one, all at once, or as a next action.

### Files

- **Import DAWproject files** as a new song, with their audio, mixer, scenes and note curves.
- Export audio tracks, note curves, pitch bend and pressure to DAWproject, and note curves to MIDI.
- Save a project with its audio in one file. Missing files are found all at once.

### Faster

- An idle Roll costs next to nothing: stopped tracks sleep and silent tracks rest.
- A busy patch costs less: the mix does less work for each sample.

### Updating from 2.0

- **Your patches and songs open as before** and play the same notes. This was checked by playing songs saved with
  2.0 versions in both versions, and by opening and saving 2.0 patches in Rack.
- **The Roll is wider** (30 HP, was 24) to make room for the new jacks. Rack moves the module to its right out of the
  way once.
- **Timeline tiles no longer have a velocity scale.** A song that used one has the scale written into the notes when
  it loads, so it sounds the same. A clip used at several scales gets a copy for each.
- **Draw a curve is gone.** Use a setting's **Modulate, automate…** menu: a new Curve modulator does the same.
- **Humanize rolls different random numbers** than 2.0 did. Its amounts are the same.
- **Going back to 2.0:** it opens a patch saved by 2.1.0 but drops everything that is new. Keep a copy of your patch
  before you try 2.1.0.

## Earlier versions

See the [releases page](https://github.com/elisvathi/tessera/releases).
