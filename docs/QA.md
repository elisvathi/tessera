# Manual QA checklist

Run before each milestone commit. Items marked *(later)* become testable in the milestone named.

## Transport and timing
- [ ] Play/stop from the button and from RUN (toggle and gate modes). Gates drop on stop; no hanging notes.
- [ ] RESET button and input return to the start (to the loop start when LOOP is on).
- [ ] Tap tempo: four taps set the tempo; a pause of more than 2 s starts a new measurement.
- [ ] CLOCK, BAR and CLICK line up with notes on a scope (same sample).
- [ ] LOOP on: EOC fires each wrap; no hanging notes at the wrap.
- [ ] Sample rate change while playing: tempo stays correct.

## Output routing
- [ ] A new Track Out follows the last clicked Tessera, on its first track that has no output yet.
- [ ] Prev/next buttons step through instrument tracks; each step can be undone.
- [ ] Source and Track menus work; each change can be undone.
- [ ] Two Track Outs on the same track output the same thing.
- [ ] Delete Tessera: Track Outs show "No source", gates go low, nothing crashes. Undo restores the binding.
- [ ] Bypass Tessera: all gates go low on every Track Out.
- [ ] Two Tesseras in one patch, readers bound to each, both play.
- [ ] Rename a Tessera: Track Out displays follow the new name.
- [ ] Save and reload the patch: bindings and instance names survive.
- [ ] Copy/paste Tessera + Track Out together: the pasted Track Out follows the pasted Tessera ("Main 2").
- [ ] Paste a Track Out on its own: it keeps following the original Tessera.

## Song, undo and saving
- [ ] Tracks menu: mute and solo each track; Ctrl/Cmd+Z and redo restore exactly.
- [ ] Muting while playing silences the track at once; unmuting brings it back on the next note.
- [ ] With automation lanes playing, muting the track (or soloing another) stops the AUTO outputs following their
      lanes: each channel holds its last value, pitch bend and pressure rest at 0. Unmuting resumes the lanes.
- [ ] Muting the source track of a listener still feeds the listener (like a MIDI send).
- [ ] Save, quit, reopen: the song (tracks, mute/solo, notes) is unchanged.
- [ ] Rename Tessera, then undo past the rename: earlier song edits still undo correctly.
- [ ] Initialize (Ctrl+I) resets the song; undo brings it back.
- [ ] Load a patch saved by milestone 1 (no song in it): the default song plays.

## Editor shell
- [ ] EDITOR button and "Open editor" menu item open the overlay; Esc (or ✕) closes it.
- [ ] With Leviathan's Deepcache in the patch (it replaces Rack's module browser): Esc closes the editor without
      crashing, Esc with a dropdown open closes only the dropdown, and the module browser still opens afterwards.
- [ ] While open, nothing behind it reacts: wheel, clicks, Delete/Backspace, Ctrl+C/V/D. Ctrl+S still saves.
- [ ] Delete the Tessera while its editor is open (from another window or undo): the editor closes cleanly.
- [ ] Wheel scrolls, Shift+wheel scrolls sideways, Ctrl+wheel zooms at the mouse, Alt+wheel zooms rows.
- [ ] Middle-drag and Space+drag pan; tapping Space still plays/stops.
- [ ] Ruler: click moves the playhead, double-click plays from there, vertical drag zooms around the click.
- [ ] Loop strip: draw, move, resize edges, double-click toggles loop; each is one undo step; readout shows.
- [ ] Markers: double-click adds, drag moves, click jumps; all undoable.
- [ ] Overview: drag window scrolls, edges zoom, click jumps, double-click fits.
- [ ] Hold Z: drag a rectangle to zoom; click zooms in, Alt+click out. Ctrl+[ / ] walk zoom history.
- [ ] Follow: Page and Scroll modes; following pauses while dragging or after scrolling, resumes after 2 s.
- [ ] Track headers: select, M/S (S toggles and keeps other solos, Shift+click S toggles and un-soloes the rest), drag bottom edge to resize (Alt: all),
      double-click edge toggles compact/expanded. Output dot shows bound Track Out modules.
- [ ] Piano roll shows the selected track's clip; switching tracks scrolls to the new clip's notes.
- [ ] Splitter drag and double-click; Tab switches pane; Shift+Tab maximizes; I toggles the inspector.
- [ ] Close and reopen the editor, and reload the patch: layout, zoom and track heights are restored.
- [ ] Editor size 75–200% from the module menu.

## In-panel editor
- [ ] Drag Tessera's right edge: the panel widens in HP steps, neighbours are pushed aside; narrow it below
      ~40 HP and it folds back to 30 HP. Ctrl/Cmd+Z restores width and neighbour positions in one step.
- [ ] Module menu > Panel editor: Off / 48 / 80 / 120 HP do the same.
- [ ] The panel shows the arranger above the piano roll; Arranger / Both / Piano roll switch the view, and
      the splitter, Tab and Shift+Tab work as in the overlay.
- [ ] Track headers in the panel: select, mute, solo and resize, as in the overlay.
- [ ] The panel piano roll shows the selected track; the arrows change track (the overlay follows).
- [ ] Wheel, Ctrl+wheel, Alt+wheel, Space+drag, Z-hold zoom work while hovering the panel editor; the rack
      still scrolls when the mouse is elsewhere.
- [ ] Delete/Backspace over the panel editor never deletes the module; Ctrl+Shift+D (not ours) still works.
- [ ] "Full editor" opens the overlay; panel and overlay keep separate zoom.
- [ ] Lower Rack's room brightness: the panel editor stays lit.
- [ ] Save/reload, duplicate and copy/paste a widened Tessera: the width comes along and nothing overlaps.

## Piano roll editing
- [ ] Every tool from the toolbar and its key: S, D, P, E, C, T, Y. Tooltips show the keys.
- [ ] Pointer: click selects, Shift adds, Ctrl/Cmd toggles, drag on empty space rubber-bands (touching notes).
- [ ] Move snaps the note start to the grid (an off-grid note lands on it too), Alt free, Shift locks the axis,
      Ctrl/Cmd copies.
- [ ] Resize from either edge (all selected notes); Alt+Shift on an edge stretches the selection.
- [ ] Draw: click places last-used length/velocity; drag right sets length, up/down pitch; right-drag erases.
- [ ] Paint, Erase, Mute, Slice (click, line, Shift+click equal parts), Velocity tool and Alt+drag on a note.
- [ ] Transform box (2+ notes, Pointer): sides stretch time, top/bottom scale pitch, corners both. Ctrl+Shift+T hides it.
- [ ] Overlap rule: dropping a note on another of the same pitch trims it, or replaces it if fully covered.
- [ ] Keys: Delete, Ctrl+A / Ctrl+Shift+A / Ctrl+I, Ctrl+C / X / V, Ctrl+Shift+V at mouse, Ctrl+D,
      arrows transpose and nudge (Shift = octave / bar, Ctrl+Alt = fine), Shift+Alt+←/→ length,
      Ctrl+Alt+↑/↓ velocity, Alt+arrows cycle the selection, Ctrl+1..4 grid.
- [ ] Velocity lane: drag a stem, drag a selected group, Shift freehand, Alt ramp; unselected notes are locked
      while something is selected.
- [ ] Keyboard: click to hear, drag for a glissando, Ctrl/Cmd+click selects the pitch.
- [ ] Hear notes on the track's outputs while stopped; Alt+A silences editing previews.
- [ ] Every edit is one undo step and undo restores the selection. Esc cancels a drag, then clears the selection.
- [ ] Small editor's top-right corner: play, stop, record (right-click: its menu) and loop work as in the full editor;
      the window-and-arrow icon opens the full editor. With either pane maximized they stay in view.
- [ ] Timeline Slice tool: hovering a clip shows a line where a click would cut (snapped; Alt free).
- [ ] Ghosts (All tracks) with a 1-bar looping clip on another track: from the clips panel its ghost repeats every bar;
      from a timeline clip the ghosts are exactly what the other tracks play under it on the timeline.
- [ ] Ctrl/Cmd+drag a note, an arranger clip, a slot clip and a device, letting go of Ctrl before the mouse: each
      is still a copy and the original stays. Pressing Ctrl mid-drag turns a move into a copy.
- [ ] A track without a clip: double-click the grid creates one.
- [ ] All of the above also in the panel editor.

## Tracks
- [ ] Ctrl/Cmd+T and Ctrl/Cmd+Shift+T (arranger) add a track after the selected one; "+" in the corner too.
- [ ] Below the last track: the "+ Add track" row offers instrument/drum; right-click empty space (headers or
      lanes) offers the same; double-click empty header space adds an instrument track.
      The 65th track is refused.
- [ ] Shift+click selects a range, Ctrl/Cmd+click toggles; M / S / colour / voices act on the whole selection.
- [ ] Drag a header to reorder (insertion line); drop on a group header's lower half to join; drag a group
      header to move the whole group. Each is one undo step.
- [ ] Ctrl/Cmd+G groups the selection; fold arrows hide and show members (no undo step); Ungroup from the menu.
- [ ] Double-click a name to rename (Enter commits, Esc cancels, clicking away commits); typing never
      triggers shortcuts.
- [ ] Delete (arranger focused) and Duplicate; the last track can't be deleted.
- [ ] A Track Out bound to a deleted track shows "Track deleted" in amber and goes silent; with a cable on IN its
  light is amber. Undo brings it back playing.
- [ ] Bypass Tessera: its Track Outs show "Tessera bypassed". Turn it on again: they play.
- [ ] Duplicate a track with a clip: editing the copy's notes leaves the original alone.
- [ ] All of the above in the panel editor's arranger.

## Clip launcher
- [ ] Double-click an empty slot: a one-bar clip appears, selected, and the piano roll shows it.
- [ ] Click a triangle while playing: it blinks yellow until the next bar line, then starts exactly on it.
      With launch quantize "None" it starts at once. A clip's own quantize (right-click menu) wins.
- [ ] Click a triangle while stopped: the clip starts at once and the transport starts.
- [ ] Click an empty slot's square or a header's square: the track stops at the quantize line, notes released.
- [ ] Scene triangle: every track switches; tracks with an empty slot in that scene stop. A scene tempo moves
      the BPM knob when the scene starts.
- [ ] Timeline playing, launch a scene with empty slots (launch quantize 1 bar): until the bar line the scene's stop
      squares blink yellow and the tracks' timeline lanes dim; then they stop and Timeline on
      the Plays switch shows ↩.
- [ ] Click a timeline clip that plays its 1-bar loop for 4 bars: the piano roll shows the loop's repeats faded up
      to bar 5, a yellow line there, a yellow bracket under the ruler's loop bar ending at bar 5, and "4 bars on the
      timeline" in the header. Drag the bracket's end: the timeline clip gets longer or shorter (one undo). Clicking a clip in the clips panel shows none of it.
- [ ] Clip menu (clips panel and timeline) → Length: ×2 longer, ×½ shorter, and a typed % (Enter). Notes, loop,
      clip automation and every timeline use stretch with it; one Ctrl/Cmd+Z restores all.
- [ ] Drag a clip to another slot (moves), with Alt or Ctrl/Cmd (copies); onto a taken slot (replaces). A
      playing clip keeps playing after it is moved, and after a scene is inserted above it.
- [ ] Clip menu: rename, duplicate, delete, loop off (plays once, then the slot stops), launch
      quantize, export / replace with a .tessera-clip file. Empty slot menu: create, import, stop track.
- [ ] Scene menu: rename, colour, tempo, insert above/below, delete (not the last). "+ Add scene" adds one.
- [ ] Delete / Ctrl/Cmd+D on a clicked clip; after clicking a header they act on tracks.
- [ ] Click a clip in the clips panel: it opens in the notes pane. A drag still moves or places it.
- [ ] Rename a clip three ways: the clips panel menu, the arranger clip menu, and Rename… in the clip chip that
      starts the notes pane header (the same chip on instrument and drum tracks). Every place shows the
      new name, a linked clip renames all its uses, and one Ctrl/Cmd+Z restores the old name.
- [ ] Fold a group: one column; its triangle launches the group's clips in that scene.
- [ ] Every edit is one undo step; undo after a move puts the clip back and it keeps playing.
- [ ] Panel: PREV / NEXT change the scene on the display; LAUNCH launches it (light on while queued);
      STOP ALL stops everything. SCENE input (0.1 V and semitone modes) and LAUNCH trigger do the same.
- [ ] The display's track strip shows a line under tracks playing a clip (blinking while queued).
- [ ] Save and reload: the same clips play. An old patch plays each track's first clip.
- [ ] Clips and timeline show side by side in the full and panel editors. F2 widens the clips and back. The
      maximize button in each pane's corner maximizes and restores it. The piano roll playhead shows only while
      its clip plays.
- [ ] Plays switch: Clips frames the clips and dims the timeline; Timeline frames the timeline and dims the
      clips, except a clip launched over the timeline, which stays lit. Undo restores the switch.
- [ ] Next actions (DECISIONS §184): right-click a clip → Next action → Play next. Its slot shows "→ 4"; launched,
      it counts 1/4 … 4/4, the clip to its right blinks yellow one bar before the end, then starts on the bar line.
      Round robin on every clip of a row goes round; Play random sometimes repeats a clip, Play other never does.
- [ ] Next action menu: After (loops / bars), How often 75% with Otherwise, Pick from This block (an empty slot
      splits the row in two groups that never mix). The inspector's Clip tab (Playback) sets the same and its sentence
      names the next clip. Each change is one undo step; save and reload keeps them.
- [ ] Launch ▾ → Next actions off: the tags fade, a waiting next action stops blinking, clips keep looping. On again:
      they move on at the end of a count. Launching a clip by hand always wins over a next action.
- [ ] A narrow slot shows the action's icon alone; a slot with its own devices or playheads keeps its marks beside
      the tag.
- [ ] Back to timeline (DECISIONS §185, §187): timeline playing, launch a clip on two tracks. Each row's ↩ at the
      clips panel's right edge lights up; it stays in place while the scenes scroll. Click one: it blinks yellow until
      the next bar, then only that track plays the timeline again. The Plays switch reads "↩ Timeline" (and the
      panel's TIMELINE is outlined) while any track is away; a click on it, or on the ↩ at the column's top, brings
      them all back on the next bar and the ▶ returns.
- [ ] Back to timeline while the clips play: Plays on Clips, clips playing; click one track's ↩. On the next bar its
      timeline row lights up and plays while the other rows stay dim and their clips play on. Launch a clip on it:
      it leaves the timeline. Switch Plays to Timeline and back: no track is on the timeline any more.
- [ ] The clips grid (DECISIONS §188): new tracks are 32 px; slots fill their rows with 1 px lines, one line each
      (▶, name, notes); make a track about twice as tall: its slots get a title bar over their notes; an automation lane
      makes a quiet band the column lines cross. A clip with its own devices shows the small device card; hover it
      for its tooltip.
- [ ] Panes (DECISIONS §190): the › handle on the clips' right edge (and F2) widens the clips (then ‹ narrows them;
      no handle when every scene already shows); with few scenes the timeline
      keeps the rest, with many it folds to a TIMELINE strip that brings it back on a click. Maximize the song pane:
      the lower pane folds to a bar with Notes · Devices · Mixer; each brings the panes back on that view. Maximize the
      lower pane: a Clips · Timeline bar at the top. F3 / F4 / F5 show notes / devices / mixer, restoring a folded
      pane first. Widened past the room, the timeline is one tab (⤢, in the 80 HP editor the full-editor button
      under it, then ‹ and TIMELINE) that brings it back on a click.
- [ ] Own devices emptied (DECISIONS §189): give a clip its own devices, delete them one by one on the strip
      (modulators too): with the last one the card leaves its slot, a toast says it plays the track's devices again,
      and one undo brings its own chain back.
- [ ] Clips with nothing launched (DECISIONS §186): from Timeline, switch to Clips: the panel's picked scene starts on
      the next launch line. Stopped in Clips with every track stopped, press Play (panel, editor, RUN): the picked
      scene starts with the transport. With clips launched, Play starts just those.
- [ ] Next action Back to timeline: timeline playing, a launched clip hands its track back after its count; with
      Plays on Clips it stops its track instead.

## Arranger
- [ ] ARRANGE (panel) / the transport Plays switch: the timeline plays; notes start on time. In Launcher
      mode the timeline is silent. The display shows ARRANGER.
- [ ] A note crossing the song loop end stops there; seeking cuts sounding notes; stop leaves no gate high.
- [ ] Ruler jump while playing (Launch quantize 1 bar): on beat 2, click beat 4 of bar 6. The target blinks, the
      song plays on to beat 4, then jumps there; a launched clip stays on the beat. A second click replaces the
      target; Stop lands on it. With Launch quantize None, or stopped, the jump is at once. A playing clip's ruler
      in the piano roll waits the same way and its slot blinks.
- [ ] Launch a clip in Arranger mode: that track leaves the timeline (lane dimmed), "Back to arr." appears;
      clicking it brings the track back. Stopping a track also takes it over.
- [ ] Drag a clip: snaps to the grid and to nearby clip edges, markers, loop and playhead; Alt is free; Shift
      locks an axis; dragging up/down moves it to other tracks (readout shows the track).
- [ ] Ctrl/Cmd+drag: independent copy. Ctrl/Cmd+Alt+drag: linked copy (link badge on both).
- [ ] Right edge: a looping clip repeats (seam notches); Alt+right edge stretches (×factor shown). Left edge
      trims, content stays put. Alt+drag body slips the content.
- [ ] Header strip: drag down/up changes velocity scale (percentage shown on the clip).
- [ ] Draw tool (D): drag in empty space makes an empty clip; a click makes a one-bar clip. Erase and Mute tools
      sweep over clips. Slice tool click splits.
- [ ] Double-click a clip: the piano roll shows it (its playhead follows the arranger); again: maximized.
      Double-click an empty lane: a one-bar clip.
- [ ] Ctrl/Cmd+D, Ctrl/Cmd+E (at the mouse, else the playhead), Ctrl/Cmd+J, Ctrl/Cmd+U, Delete, copy/cut/paste,
      arrows nudge, Shift+Alt+arrows change length, Up/Down transpose. Each one undo step.
- [ ] Rubber band from empty space selects touched clips; Shift adds, Ctrl/Cmd toggles.
- [ ] Clip menu: transpose, velocity, reset stretch, mute, loop, export. Lane menu: create, paste,
      place a launcher clip.
- [ ] Launcher "To arrangement": launch clips while playing, stop: the clips appear on the timeline where they
      played; with the song loop on, the last pass wins. One undo step.
- [ ] A folded group's row shows its tracks' clips.
- [ ] Save and reload in Arranger mode with a taken-over track: same state after loading.
- [ ] All of the above in the panel editor (Arranger strip button).

## Drum tracks
- [ ] Select a drum track: the drum editor opens (the piano roll with lane headers, lanes in their own order,
      Kit where the key chip is).
- [ ] Lanes | Keys (and G): Keys shows the same notes on the keys as plain notes (lane names on their keys); zoom
      and selection carry over; the choice comes back after save and reload.
- [ ] Every lane step is a cell (beats shaded in turn, bar lines between cells); a lane at 1/8T shows triplet
      cells; zoomed far out the cells become beat bands.
- [ ] Zoom and scroll as in the piano roll: Ctrl/Cmd+wheel, = and -, F fits all lanes from the top. Zoom out past
      the clip's end and scroll on.
- [ ] Draw tool: click an empty step adds a hit (one lane step long, last velocity), click a hit removes it, drag
      paints (fast drags fill every step), drag from a hit removes along the path, right-drag removes. One undo
      each. Alt+drag a hit sets velocity. Double-click with Draw adds nothing extra.
- [ ] Draw past the clip's end (a looping 1-bar clip): it grows to the bar that holds the hit, in the same undo.
- [ ] Snap Adaptive: hits land on the lane's rate at any zoom (set a lane to 1/8T and draw). Snap 1/32 draws finer.
- [ ] Select tool: hits select, move across lanes and in time, copy with Ctrl/Cmd, resize by their edges.
- [ ] Right-click a hit: the note menu has Velocity, Chance, Repeats, Only when…, Every … passes, and "Select all
      hits of this lane". With hits selected, the inspector shows them.
- [ ] Velocity lane: with nothing selected it edits the lane last clicked (header or grid); the others are faded.
- [ ] A note on a pitch no lane plays gets a "(no lane)" row under the lanes.
- [ ] Mute or solo a lane: its row dims. A lane with its own steps (12 against 16): a line at its loop end,
      dimmed row and faded repeats after it.
- [ ] Lane menu, Output length: Note length holds the gate for the note (long and short notes in one lane sound
      different); the lane header shows T / G / N. Fixed gates and triggers are unchanged.
- [ ] Drum Out: the PITCH, TIMBRE and PRESS rows (and poly jacks) follow a hit's value or curve and hold until the
      lane's next hit; PITCH is 0 V for a hit with no pitch and +1 V for +12 semitones.
- [ ] Drum Out: each strip's chip has its lane's colour and number; recolouring a lane or moving it to another
      output updates the chip; hovering a jack names the lane ("Snare pitch").
- [ ] A drum track on a Track Out still sends the lane's note on V/OCT.
- [ ] Drum lanes, lower pane on Pitch: one stem per hit; dragging snaps to semitones (Shift: tenths); a click
      without moving changes nothing; Alt+drag ramps; the cells show +3 (corner mark when narrow). Timbre and
      Pressure show bars on the cells. The ±window button changes the stems and the zoomed curve together.
- [ ] Double-click a stem: the lane zooms onto that hit with ← Back; add, move, arch and delete points; Esc and Back
      return. Deleting the hit or switching clip returns too. A shaped hit shows a wave and "~"; dragging its stem
      keeps the shape. Right-click a stem: Shape curve…, Flatten to one value, Clear (each one undo step).
- [ ] Inspector with drum hits selected: Note, Pitch, Timbre, Pressure rows; "+7 st, curve" on a shaped hit; the
      chart, typing (=+5) and double-click reset work.
- [ ] Scale device: Root and Scale knobs hide unless Key from is Fixed; the card shrinks and grows back when the
      Key from knob is turned.
- [ ] File menu: with a changed song, New song and Open project… ask in a dialog first (Cancel keeps the song);
      with the untouched default song they act at once. Undo brings a replaced song back.
- [ ] In-panel editor: rows shrink to 16 px and the lanes clip inside the pane; the header fits.
- [ ] Lane header: click the name to hear it, M / S work, double-click renames, right-click menu.
- [ ] Lane menu: note, output, steps (12 against 16: faded repeats; it drifts against the bar while playing),
      rate, choke group, output length; Euclidean, rotate, reverse, fill, randomize, clear, copy / paste lane;
      add / delete lane. Kit button: load presets.
- [ ] Euclidean → 5 steps → 3 hits: the lane becomes 5 steps (header "5"), its old hits are gone, one undo step
      brings both back. Fill every 3: 3 steps, one hit. Both play with no seam across the clip's loop.
- [ ] A lane at 3 steps in a clip that doesn't loop: on the timeline it repeats for the whole timeline clip
      (stretch it to 8 bars); from the clips panel it repeats to the clip's length. The clip chip shows that length
      and offers 1-16 bars (one undo each); the inspector shows the same length. Faded repeats are drawn to there
      (to the timeline clip's end when opened from the timeline).
- [ ] Drum Out: binds to the first drum track without an output; jacks 1-8 trigger (1 ms) with lights; TRIGS
      and VEL poly carry all outputs; a gate length lane holds its gate; closed hat chokes open hat.
- [ ] Drum Out V1-V8: each holds its lane's last velocity (0-10 V). A patch saved before these jacks existed
      keeps its TRIGS / VEL / AUTO cables on the same jacks.
- [ ] Playing in the launcher and in the arranger: polymetric lanes sound the same in both.
- [ ] Save and reload: lanes, kits and Drum Out binding come back.

## Scales
- [ ] A new Tessera shows "No key"; nothing is dimmed or flagged. An old patch opens with "No key" too.
- [ ] Key picker (transport key, piano roll key button): click a root, then a scale; the piano roll previews each
      click (rows, snap, fold). Esc puts the old key back; Enter or a click outside applies it as one undo step.
      "Notes: Move with the key / Keep pitches" decides what happens to notes and is remembered with the patch.
      Drum clips never move.
- [ ] Piano roll key button: Song | This clip. On This clip, give the clip its own key ("(clip)" shows in the
      header), reopen (it opens on This clip), then "Same as song". The inspector's Key row follows. "Custom
      scales…" applies the key and opens the custom scale menu.
- [ ] Highlight: key rows light, roots tinted, keyboard dims other keys; notes outside the key get an amber
      corner. Turning it off brings back plain black/white rows.
- [ ] Snap: Draw, Paint and double-click land on the key; dragging notes and Up/Down move by key steps; Alt
      drags chromatically. Transform box pitch handles stay in key.
- [ ] Fold (button or Ctrl+Shift+F): only key rows plus rows with notes; the view stays centred; dragging moves
      by rows. A drum track shows its lanes whatever Fold says.
- [ ] Custom scales: new scale from this key, rename, toggle keys (grid updates at once, each toggle undoes),
      delete (key falls back to no key; undo restores it). Saved with the patch.
- [ ] Chord stamp: triad / 7th / 9th in key change quality with the degree; fixed shapes, inversions, Open and
      Drop 2 voicings; the readout names the chord; one undo step per chord.
- [ ] Note menu "Fit to key" moves only notes outside the key.
- [ ] Save and reload: song key, clip keys, custom scales, and the Highlight / Snap / Fold / chord settings.

## Clip length
- [ ] Drum step grid and piano roll: the Length button sets 1-16 bars; Double copies the steps into the new half;
      Halve; each undoes in one step.

## Recording
- [ ] Panel: REC button (red light, blinking during count-in), REC V/OCT, GATE, VEL jacks. An old patch keeps its
      cables on RESET / RUN / SCENE / LAUNCH.
- [ ] Arm a track (header dot or launcher column dot; Ctrl+click arms several). Notes on REC GATE play through the
      armed track's Track Out (monitor), quantized to the key when that option is on.
- [ ] Legato on REC CV (mono MIDI->CV): hold one key, press a second, let go of the second. Three notes record
      (first, second, first again) and the monitor retriggers on each. A V/OCT held above +6 V records one note.
- [ ] MIDI: pick a device in the module menu; a track set to MIDI channel 2 only takes channel 2.
- [ ] Count-in 1 bar: 4 clicks on CLICK OUT, then playback and recording start together.
- [ ] Launcher mode, empty track: record, play, stop recording: a clip of whole bars appears in the selected scene's
      slot (red "Recording" while it records) and keeps looping in time. Undo removes it in one step.
- [ ] Fixed length 1 bar: the clip appears after one bar and the next passes overdub it (each pass undoes alone).
- [ ] Record on a track playing a clip: new notes appear in red in the piano roll and merge at each loop end.
- [ ] Arranger mode, Stack: a red region grows with the notes; on stop a clip from exactly punch-in to punch-out
      appears over the old one, which keeps its notes. Replace cuts the old one only over that stretch: punch in
      mid-bar and the notes earlier in that bar stay; while recording, the old clip is silent and the red region
      starts exactly at punch-in. With the loop on, each pass is its own undo step.
- [ ] Arranger mode, Merge (the default): record notes, then record again over them moving only the mod wheel (the
      track has a Mod wheel lane): no new clip appears; the clip gets a mod wheel lane and keeps its notes. Notes
      played past the clip's end make a new clip just there. One Ctrl+Z undoes the take.
- [ ] Input quantize 1/16: the take lands on the grid; one Ctrl+Z brings back the played timing.
- [ ] Play a few notes while stopped, press Capture (Ctrl+Shift+R): a clip with them appears on the selected track.
- [ ] Stop while recording: no hanging notes; save and reload keeps the record settings and the MIDI device.
- [ ] Record while moving the mod wheel: the take's clip gets a Mod wheel lane, the track gets none; you hear it on
      a free AUTO channel while playing. Changing the keyboard's sound (bank select) adds no lane. Overdub and
      timeline Merge add the lane to the clip they record into.
- [ ] Record menu → MIDI controls with no lane → Leave out: the mod wheel is not recorded and a toast offers
      **Add lane**; after clicking it the next take records the wheel.
- [ ] Import a General MIDI file: each clip gets lanes only for controllers that move (no CC 0, 32, or one-value
      volume, pan, reverb lanes).

## Automation
- [ ] A track's arrow shows its lanes; its menu's **Add automation lane ▸ Empty lane** adds Auto 1, 2, … on free AUTO channels. Drag a
      lane's bottom edge to resize it. A Track Out's AUTO jack sends the lanes (one channel each, in volts).
- [ ] Click adds points, drag moves (Alt free, Shift one axis), double-click deletes, the middle handle bends,
      Ctrl+drag a segment, right-click a point (curve, value in volts, delete). Draw freehand and Alt+line, Paint
      steps, Erase. Box-select 2+ points: scale, stretch and tilt with the box handles. Every edit undoes in one step.
- [ ] Lane menu: range presets change the header's volts; slew smooths a square; thin, quantize, invert, reverse,
      randomize, clear; stamp a sine across two bars.
- [ ] Piano roll lower pane: press A, pick a name, draw on it; it loops with the clip and overrides (or modulates)
      the track lane on the same channel.
- [ ] Map a knob: the banner appears, touch a VCO's FREQ, the editor comes back, the header says "→ VCO ·
      Frequency"; playing turns the knob. A knob mapped by MIDI-Map asks before being taken over. Reload the patch:
      the mapping is back.
- [ ] Arm a lane, record from its knob in Touch mode: only the stretch you moved is replaced. Latch and Write too.
      AUTO REC input with an LFO in Write mode records the LFO. Each pass undoes in one step.
- [ ] Alt+drag a range over two tracks: Delete empties it (clips cut at its edges, automation outside unchanged);
      Ctrl+Shift+Delete closes the gap; Ctrl+Shift+I opens one; Ctrl+D copies it after itself.
- [ ] Ripple on: deleting a clip pulls the later clips on its track left. Automation follows clips: moving a clip
      takes the curve under it along; turning it off leaves the curve.

## Piano roll v2
- [ ] Select notes: the inspector shows NOTE sliders. Drag Velocity sideways: all move; Alt+drag spreads; click and
      type *0.5 halves; double-click resets Release to 50%. Dice and ramp change every note in one undo step.
- [ ] Operators: Chance on → 50% and "50%" on the notes; off → back to 100%. Repeats on → 2 ticks inside notes and
      you hear ratchets. Recurrence on → passes 1 plays, 2 skips (loop the clip to hear it); click grey bar 4 → a
      4-pass cycle. Occurrence "Fill" plays only while F1 or the FILL button is held.
- [ ] Lane tabs: Chance, Repeats and Micro show stems; drag one, Shift-drag draws, Alt-drag ramps. Pitch tab: click
      inside a note to add a bend, drag it; V/OCT bends while it plays.
- [ ] ⋯ menu: Strum a chord (preview moves, Enter applies, Ctrl+Z undoes); Arpeggiate; Humanize then Esc changes
      nothing; Q quantizes to the grid.
- [ ] Ctrl+K then A, D, G: notes sound on the selected track; Z/X shifts the octave in the banner. Arm the track and
      record: the keys are recorded. Ctrl+R: each key press writes a note at the red cursor, a chord held together
      is one step, → rests, Backspace removes the last step, Esc stops.
- [ ] Ghost notes: pick Track 1 while editing Track 2: Track 1's notes show as outlines; Alt+Shift+click opens it.
- [ ] Launcher clip menu "Edit this scene's clips together": the other clips show dimmed with a chip strip; click a
      dimmed note to edit its clip; × ends.

## MIDI export
- [ ] Place a clip on the timeline, File → Export MIDI… (or Ctrl+Shift+E), Export…: the file opens in a DAW with the
      tempo, the track names, notes where they play, drums on channel 10. The toast names the file.
- [ ] Range "Loop": only the loop is written, starting at 0. "One file per track" writes "<name> - <track>.mid".
- [ ] Automation "As CC": a lane appears as its CC in the DAW; 14-bit gives MSB + LSB. Notes with chance and
      "Rendered" differ from "As written". Timing "As played" with swing moves off-beat 1/16s.
- [ ] MPE with a pitch curve: the DAW (MPE mode) bends that note only. Flatten: CC74 and poly aftertouch.
- [ ] Launcher clip menu → Export as MIDI…: one track named after the clip. Two clips selected in the arranger →
      one file per clip or one file with two tracks.
- [ ] A track with an Arpeggiator and a Chord: Export with Devices "Applied": the DAW shows the arpeggio's notes;
      "Bypassed": the clip's notes as written.
- [ ] Swing at 100%: off-beat 1/16s play later (listen or watch the gate); the notes stay on the grid in the editor.

## Audio editor: parts (docs/design/AUDIO_EDITING.md)
- [ ] A clip with no cuts looks as before: the rest of the file dim on both sides. Dragging its body slips the audio,
      edges trim it, beat lines set the tempo.
- [ ] C, click: a cut. Playing it sounds the same as before the cut, with no click at the cut.
- [ ] Drag a part: it moves on the grid, leaving a gap that is silent. Alt+drag slips the audio inside it.
- [ ] Drag a part's edge back out: the hidden audio returns. It stops at the file's end.
- [ ] Del leaves a gap. Shift+Del closes it, and a timeline copy that played the whole clip gets shorter.
- [ ] Drag one part over another: an X and a crossfade. Drag the handle at a seam: the crossfade gets longer.
- [ ] Top strip sets a part's level; corners set fades; the fade's dot bends it; the waveform shows each.
- [ ] Right-click: Reverse plays that part backwards; Mute silences it.
- [ ] Ctrl+Alt+drag a clip to make a linked copy: cut one and the other shows the cut; the editor says "∞ 2 copies".
      Ctrl+drag makes an independent copy, and a cut in it changes only it. Make unique breaks the link.
- [ ] Every edit is one undo step. Save and reload keep the parts. Tempo changes keep each part on its audio.

## Audio editor: utilities
- [ ] The header shows tempo, Stretch, sound, pitch, gain, ◀, Warp, Takes (with takes) and ∞ copies. Each works. A narrow panel editor folds them into Clip.
- [ ] Drag along the ruler's top: a range. Delete empties it, Shift+Delete closes it up. Ctrl+C, Ctrl+V, Ctrl+D work on it and on selected parts.
- [ ] Right-click ▸ Crop to selection keeps only that stretch, from the clip's start.
- [ ] Render to new file: the clip sounds the same, with a new "Rendered" take. Undo brings the edits back.
- [ ] Stopped: Alt+click the ruler plays the clip alone, with a green line. Click again stops it. Starting the song stops it.
- [ ] A short line under each hit shows drift, amber when far. Q moves hits, Shift+Q opens the settings; Q on selected timeline audio clips works.

## Takes and comping (docs/design/AUDIO_EDITING.md §4)
- [ ] Loop-record over an audio clip in Merge, Stack and Replace: every pass becomes a take, and the clip plays the newest.
- [ ] Alt+T shows the rows, newest first. Drag across a row: that stretch plays that take, in its colour, one undo step.
- [ ] Hear plays that take in time with the song; clicking it again goes back; the song is unchanged. Closing the editor stops it.
- [ ] A pass that stopped early shows hatching, and dragging only there says it has no audio.
- [ ] A comp plays the same on a linked copy. Right-click a clip ▸ Take makes the whole clip play one take.
- [ ] Open a patch from before 9 Nov that had takes picked per copy: each copy still plays its take.

## Project files and DAWproject (docs/DECISIONS.md §39)
- [ ] The editor's File button and the module's right-click File submenu show the same items: Open project…,
      Save project (the file's name once it has one), Save project as…, Export MIDI…, Export DAWproject….
- [ ] Save project as… writes a .tessera file. Change the song, then Open project… that file: the song, the BPM
      knob, loop on/off, Plays, scenes, devices, automation, instance name and editor layout come back (a file
      saved before 13 Oct 2026 has no BPM and leaves it as it is); the panel's width doesn't
      change. One Ctrl+Z brings back the song from before opening. Save project writes the same file again.
- [ ] Opening a file that isn't a project says so and changes nothing (in the toast, or a message box when the
      editor is closed).
- [ ] Output modules keep their tracks when a project saved from this patch is reopened.
- [ ] A song with audio: Save project as… makes one file, with no "<name> audio" folder. Rename it, move it to another
      folder, add a new Roll in a new patch and Open project…: the clips play.
- [ ] A song with no audio saves as plain text you can read.
- [ ] A project made before 9 Nov with a "<name> audio" folder opens and plays. Saving it says the folder is no longer
      needed, makes one file, and leaves the folder alone.
- [ ] While a big project saves, the editor keeps working and the message counts up.
- [ ] Load a preset of a Roll with audio into another patch: "Missing file". Find… on a folder holding the WAVs brings
      them all back with one dialog, even a renamed one. A same-named file with other audio asks first, and undo
      points the clip back.
- [ ] Export DAWproject…: open the file in a DAW that reads DAWproject: one track per Tessera track with its name
      and colour; arranger clips where they are, with their notes; launcher clips as scenes (looping); tempo, time
      signature, markers. Devices "Applied": the arpeggio is in the notes. Automation "As CC": the lanes appear as
      CC automation. Muted tracks only with "Include muted".

## Milestone 14
- [ ] Patch an LFO square (48 Hz = 120 BPM at 24 PPQN) into CLOCK: the panel says EXT CLOCK, the editor "EXT 120.0";
      play starts on the next pulse and stays in time; change the LFO rate: the tempo follows; stop the LFO: the
      song holds; RESET restarts it. Change PPQN in the module menu.
- [ ] Track Out → Track → Follow the track selected in the editor: select another track in the editor; the Track
      Out shows it and outputs it. The arrows turn following off.
- [ ] Press ? in the editor: every shortcut, grouped; any key closes it.
- [ ] Playing notes glow as they start; mute a note (T): it is hatched; hover the grid: a faint row/column band;
      drag a note: an orange tick on the ruler shows where it snaps.
- [ ] Rack's CPU meter with 16 busy tracks stays near 1 %.

## Stacked clips
- [ ] Ctrl+drag a clip so the copy overlaps it: both show, stacked, the track grows, and both play (voices add up).
- [ ] Turn Stack off (corner): dragging a clip over another trims it, as before.

## Launcher beside the arranger
- [ ] Show the arranger: the launcher panel sits left of the timeline, rows lined up with the tracks. Launch a
      slot with its triangle, stop with an empty slot's square, launch a scene from its header.
- [ ] Drag a slot's clip onto the timeline: a preview follows, it lands snapped, one Ctrl+Z removes it. Drag a
      timeline clip onto an empty slot: the slot shows it (linked). Drag between slots; Ctrl copies.
- [ ] Drag the panel's right edge; hide it with the corner button; it stays hidden after reopening the editor.

## Inspector chart
- [ ] Select several notes: click Velocity, its chart opens (bars per value, a mean marker). Drag Mean: all move.
      Drag Spread left: they gather toward the mean; right: they spread. Drag Chaos: they scatter; each drag is one
      Ctrl+Z. Spread and Chaos show their amount while dragging and spring back after.
- [ ] Click Pitch: its chart opens and Velocity's closes. One note selected: no chart, no ramp or dice buttons.

## Device strip (docs/DEVICES.md)
- [ ] F3 and the Devices button open and close the strip above the notes, in the piano roll and the drum editor.
      Closed, a track with devices shows the chain in a thin bar; clicking it opens the strip.
- [ ] + Add device, the + between cards and the Add device tile open the browser: type "delay" (Echo), "arp",
      "humanize" (Random); ↑ ↓ and Enter add it; Esc closes. The footer says where it goes.
- [ ] Each device changes what you hear (Note Repeat: see the 9 Nov section): Transpose, Scale (in and out of key), Velocity, Note
      Length (fixed, legato), Chord (on a one-note melody: a chord, with Voices on Auto), Arpeggiator (on the
      grid, patterns, Hold), Echo (repeats fade), Random (different each pass, the same on the same pass), Note
      Filter (range, every Nth). Bypass (power button): the notes pass unchanged.
- [ ] Knobs: drag (heard while dragging, one Ctrl+Z on release), Shift for fine, double-click resets, click the
      value to type it, right-click: Reset, Type, Modulate with, Remove modulation. Choices open a menu; switches
      flip on a click.
- [ ] Drag a card by its header to reorder (an orange line shows where); Ctrl+drag copies. Click a card, then
      Delete removes it and Ctrl+D duplicates it (only right after clicking in the strip; otherwise they edit notes).
- [ ] Modulators: + Add with each chip (whole song, the track, a device); each type moves (LFO, Envelope on each
      note, Steps drawn in the popover, Random, Ramp over bars, Macro, Note). The row's little graph moves.
- [ ] Mapping: click ↗, only reachable knobs light (a device modulator lights only its device), the message shows
      under the strip; drag a lit knob up / down: a ring in the modulator's colour; a click adds +50%; Esc ends.
- [ ] Popover: settings in two columns (an LFO shows one Rate), Moves with amount bars and ×, Map to settings,
      CV out → a lane of the track (its AUTO jack moves), → New lane, and → A knob in the rack, through a new lane
      (touch a knob: a lane appears with the modulator's chip and the knob moves).
- [ ] Stop, loop and mute while an arpeggiator or legato plays: no hanging notes. Remove a device while a note is
      held: it ends.
- [ ] Save, reload the patch: devices, knob values, modulators and their routes come back; Rack knobs follow again.
- [ ] Live notes (MIDI or keyboard, track armed) go through the chain, also while stopped.
- [ ] In-panel editor: the strip starts closed; open it and drag the divider down: the strip shrinks, then
      becomes a bar saying there is no room; nothing is ever drawn over the rack. Open a modulator: the popover
      fits beside the list and scrolls. The header never overlaps the Devices button.
- [ ] Curves: add a Transpose on a track, click **Key steps**. The curve pane opens under the notes, rows labelled
      in key steps in the keys' column, ±7 rows shown; the wheel scrolls to +14 and −14, Alt+wheel zooms the rows,
      Ctrl+wheel zooms across without moving the piano roll. Click a point on +12: the bass plays 12 steps up.
- [ ] Right-click a point: Step (square, holds) and Ramp (circle, glides; dotted stairs under it on Key steps). A
      new point takes the kind of the one before. Every change is one undo step. On a picked point, Step and Ramp
      act on every picked point.
- [ ] Click a point: it is picked (brighter, light outline). Shift+click picks one more; Shift+click a picked one
      unpicks it. Drag from an empty spot: a box picks the points it touches (Shift adds them). The header counts
      the picked points and lights **Step**/**Ramp** when all picked are that kind; clicking one makes every picked
      point that kind, one undo step. Drag a picked point: all picked move together, staying between their
      neighbours and on the rows.
- [ ] Drag the pane's top edge: it grows or shrinks and keeps the height (saved with the view). Double-click the
      edge: back to the default height. The **×** beside **Delete modulator** closes the pane back to the note lane. Right-click
      the drawing ▸ Clear the drawing: the points go, the Curve stays with what it moves (one undo step).
- [ ] Length → 16 bars, drag the segment to bars 5 to 8 (grips and bar): launched, the clip's first bar plays the
      curve's bar 5, and the curve's playhead runs from bar 5 and wraps at 8. On the timeline, each timeline clip
      starts the curve from the segment's start. A step drawn on a note's start changes that very note.
- [ ] Length shorter than the segment: the segment slides back inside; points past the end stay dim and come back
      when lengthened. Double-click the curve's ruler: the whole drawing shows.
- [ ] Drag the segment's grip or the bar past the drawing's end: **Length** grows with it, so the segment never
      sticks at the end.
- [ ] The modulator's Moves row for the drawn setting says "as drawn" and has no amount bar. A song with curves
      saved before 31 Oct plays the same; one with a Passes curve shows a Per pass Steps modulator instead.

## Knob automation (docs/DEVICES.md §1.3)
- [ ] Right-click a knob: "Automate in the arranger" opens the arranger with a lane under the track ("Arpeggiator
      · Gate", "knob · 80%"); "Automate in this clip" opens it as the piano roll's lower lane. Adding a lane
      changes nothing until you draw. Once a knob has a lane, its menu says "Show its lane" instead.
- [ ] The knob wears an "A" and draws its value in the lane's colour. Playing, it follows the lane (modulation
      rings still move on top); stopped, it is free and shows its saved value.
- [ ] The lane's scale and readouts are in the knob's units (5%–200%, 1/16...). Clicked or drawn points on a
      choice or whole-number knob hold until the next point; the point menu lists the choices by name.
- [ ] A clip lane overrides the track lane on the same knob, or with "Modulate" moves around it.
- [ ] Turning an automated knob while it plays: you hear it while you hold it, then the lane takes it back.
- [ ] Recording: arm the lane, record, turn the knob: the lane is written (Touch, Latch, Write as for Rack knob
      lanes); the knob's saved value doesn't change. Undo removes the take.
- [ ] The lane menu has no AUTO output, voltage range, slew or Rack mapping. AUTO lanes still get channels 1–8:
      a knob lane takes none, and the Track Out / AUTO module labels ignore knob lanes.
- [ ] Delete the device: the lane stays with "Target missing" in red; undo brings both back.
- [ ] MIDI export with devices applied follows the lanes (an arpeggiator's rate change shows in the file);
      knob lanes never become CC lanes.
- [ ] Save and reload: the lanes and their knobs come back.

## Later milestones
- [ ] Undo after every editor operation *(3, 4)*
- [ ] Patch reload fidelity for param mappings *(11)*
- [ ] 64 tracks *(5)*, 16-voice chords *(5)*, drum choke groups *(8)*
- [ ] External clock jitter *(14)*

## Bug fixes after milestone 8

- [ ] Close the full editor with the mouse resting on the close button (tooltip showing): no crash.
- [ ] Panel editor: select a note and press Delete / Backspace / Ctrl+D: only notes change, the module stays.
- [ ] Arrow keys transpose and nudge (Shift+Up/Down = octave) in the panel and full editor; the rack never
      scrolls while the editor has the keys.
- [ ] While a song plays, open a clip that isn't playing (or a new 1-bar clip): the piano roll draws normally.
- [ ] Voices "Auto": a track with 3-note chords sends 3 channels; an old patch's 8-voice tracks load as Auto.
- [ ] Snap 1/8 or 1/8T: grid lines follow the snap.
- [ ] Erase button with a selection deletes it (piano roll and arranger).
- [ ] Ctrl+drag from empty space draws a selection box with any tool; Ctrl+drag on a note or clip copies it.
- [ ] Panel arranger: clips show their notes under the name bar; stepping tracks with the piano roll arrows
      scrolls the launcher / arranger to the track and opens its timeline clip.
- [ ] Panel piano roll: a rubber band near the grid's edge doesn't scroll the notes away.

## Bug fixes after milestone 9

- [ ] Drag a note that starts off the grid, left and right: its start lands on grid lines and never jumps
      against the drag. Arranger clips the same.
- [ ] Open a short (1-bar) clip, drag its loop end past the right edge of the piano roll: the view scrolls
      and the loop grows.
- [ ] Arranger mode, launch a clip: that track's header says "Launcher clip playing", the transport shows
      "Back to arr."; clicking it brings the track back to the timeline and the note goes away.
- [ ] Drum step grid: the velocity lane under it shows the lane last clicked (its header is tinted); drag across
      it to set velocities (one undo step); the step fills follow. Works in the panel editor too.

## Bug fixes after milestone 11
- [ ] C major, fold on, chord stamp Major: every chord is two rows and two more, on any degree.
- [ ] Drum track: "Steps | Piano roll" in both views, the current one lit; either button switches.

## Bug fixes after milestone 12

- [ ] Launcher mode (ARRANGE off): draw a track lane with points, map a knob, press play: the knob moves and the
      lane's AUTO channel moves.
- [ ] Add Auto Out: it binds to a track, shows "1 Auto 1" beside the first jack with a moving bar; arrows
      and the Track menu switch tracks (drum tracks too). A lane on AUTO 3 shows beside jack 3.

## Bug fixes, 19 Oct

- [ ] Full editor: launch a clip from its slot, move the mouse over the piano roll, press Ctrl+A then Ctrl+D: the
      notes are selected and copied, no tracks are added, and the focus ring is on the notes. Over the song pane the
      same keys act on the song. Same in the panel editor.
- [ ] Two notes touching on one row: just left of the seam a drag resizes the first note's end; just right of it,
      the second note's start. Both ways, both directions. Two touching arranger clips the same.

## User feedback 2
- [ ] Transport 4/4 ▾: Beats per bar and Beat unit change the time signature on their own (7/8, 11/16, 5/2); the
      chip, ruler and bar lines follow; one undo step each.
- [ ] Right-click a clip (slot or timeline) › Colour: a colour shows on its slot and every timeline copy; Track
      colour goes back to following the track; recolouring the track leaves coloured clips alone; several selected
      timeline clips change together in one undo step; an old song shows no stray clip colours.
- [ ] Right-click an empty slot › Stop button off: the square goes, clicking it does nothing, and its scene leaves
      that track playing; on again restores it; undo works; it survives saving.
- [ ] Overlapping timeline clips: right-click › Move up a row / Move down a row swaps them (greyed out with nothing
      to swap with); undo restores; a moved clip dragged away from the others goes back to the top row; with two
      clips on the same AUTO channel, the one on the lower row is heard.
- [ ] 4/4 menu swing: typed 58 and the picks set the swing (chip shows "swing 58%"), Swing grid 1/8 swings 1/8s; an
      old song keeps its feel. A Groove device swings its track alone; at 50% that track stays straight under song swing.
- [ ] Swing on a song of 1/8s: turning it on picks the 1/8 grid and it is heard; notes it moves show a tick where they
      start, the piano roll's in-between grid lines swing; a Groove added to a 1/8 track starts on 1/8.
- [ ] Swing menu › Show swing in the editor off: no ticks, straight grid, swing still heard; it stays off after saving.

## Playheads feedback fixes
- [ ] Ghost notes appear only for notes a Motion device moves; a playhead's own pitch or a Transpose draws none.
- [ ] While playing, the keyboard on the left lights the key a note really plays (moved by its Motion, or by the
      shown playhead's pitch), not the written one.
- [ ] A note with a pitch curve read by a ½× playhead bends across the whole time the playhead is on it (and twice
      as fast at 2×); the same for timbre and pressure, and for drum hits.
- [ ] A Curve or LFO on a playhead's Rate: its line in the piano roll speeds up and slows down with the sound, and
      the keys it lights follow it.
- [ ] Two Motion devices, one in the chain and one in a playhead's own devices: both show ghosts for their notes.
- [ ] Playheads card reads MOVE (On, Rate, Direction), REPEAT (Piece × Times, Curve), More; Notes is in More. Click
      Direction's, Piece's or Times' underlined name: the lower pane opens a curve for it; a point in
      bar 2 turns the playhead backward / starts repeating there, heard and drawn; the name takes the playhead's
      colour once it has a curve.
- [ ] REPEAT block: Piece Off shows "Off: pick a piece to play again", Times and Curve faint. Piece 1/16, Times 4:
      four even bars on the block's top. Curve list shows a picture beside each name; Ease in: the bars bunch up at
      the end with dots where they were, heard on a long note (four retriggers speeding up each beat); Ease out the
      other way. Each name opens its curve. Each change is one undo step.
- [ ] A curve stepping a playhead's Rate and Times at bar 4: playing past bar 4, the Rate knob reads the new rate,
      Times and the hits change with what is heard, and the moved boxes are outlined in the playhead's colour.
      MIDI export plays the same notes after the step as the engine (no jump back to the clip's start).

## Playheads: On, finer choices, their own look (5 Nov)
- [ ] Two playheads on long notes, one with an Echo in its own devices. While a note sounds, click its chip's dot (or
      Shift+M): its gate drops at once, no echo follows, the other playhead's note goes on. Turn it on again: it
      plays from the next note it reaches. Undo puts it back as one step ("Turn Bass on").
- [ ] Click the card's On name: a curve with two rows opens; a step down at bar 2 and up at bar 3 silences that
      playhead for bar 2 only (the dot and the On switch go hollow / off while it is off, and its line in the piano
      roll disappears). A knob lane on On (right-click the name → automate) does the same. MIDI export (Devices:
      Applied) leaves bar 2 out and ends the long note where it turns off.
- [ ] A song saved before this build with a muted playhead opens with it off (dot hollow).
- [ ] Rate offers 1/32x … 32x in order (1/12x, 3/8x, 4/5x, 5/4x, 6x, 12x among them); Piece Off, 1/64 … 4 bars with
      T and D sizes; Direction's step sizes 1/32 … 2 bars; More › Length › Fixed length 1/64 … 2 bars; Path cycle
      1/4 bar … 64 bars. A song saved before keeps its Rate, Piece, lanes and curves on them (a curve two choices up
      from 2x still reaches 4x).
- [ ] More › each setting's list (On's too) ends with Modulate, automate…; with a new Curve modulator on it the curve
      opens in the lower pane, and the item reads "~" once a curve moves it.
- [ ] Right-click the shown playhead's segment on the ruler: Modulate, automate its start… / its length… open the
      knob menu for Region start and length; Follow the clip's loop puts the segment back on the loop.
- [ ] Click a Curve modulator's row: its settings open right beside it and its drawing in the lower pane; click again: both
      close and the note lane comes back. The pane's top row shows Moves ▾ with what it moves; its menu sets a further
      setting's amount (one undo step), removes a setting, starts mapping (Map to settings), and opens CV out….
- [ ] On a device with two modulators, click one, then the other: the settings stand between the rows and the device's
      pictures, never after them. In a narrow pane the row you clicked stays in view (§250).
- [ ] Timeline on a track with playheads: each clip shows one band per playhead, with a block wherever it
      is over a note; too short for bands, the paths show instead (1x forward: a ramp per pass; backward falls;
      ping-pong zigzags). An off playhead is faint. A stretched or offset clip draws them as it plays them. Launcher slots show the
      same over one pass. Bypassing the Playheads device brings the notes back.

## Audio, Phase 1a (docs/design/AUDIO_MIXER.md)

- [ ] Drop a WAV loop on the Tessera panel of an empty song: a new audio track; with Plays = Timeline the clip is at
      bar 1, and the song tempo takes the loop's (the toast offers Keep 120 BPM, which puts it back).
- [ ] Drop several files on an audio track in the timeline: they go end to end at the drop point. One Ctrl+Z removes all.
- [ ] Drop a file on a launcher slot of an audio track: it goes there; several fill the slots below.
- [ ] Drop on a note track: a new audio track just below it. Drop a text file named .wav: a toast says it can't be read.
- [ ] MAIN L/R: the meter beside MAIN moves while audio plays; the amber dot shows while MAIN has no cable.
- [ ] With an Audio module in the patch, right-click Tessera → Connect MAIN to Audio module: two cables; one Ctrl+Z
      removes both. With its inputs 1 and 2 taken, it says so and changes nothing.
- [ ] Turn TEMPO while a Stretch loop plays: it follows like tape, then the clean version takes over without a click.
- [ ] Set Follow tempo Off on a one-shot, change the tempo: it plays at its own speed; its clip on the timeline gets
      longer or shorter.
- [ ] Drag an audio clip's title bar up and down: the waveform scales live; the readout says the gain; 0 dB catches.
- [ ] Drag a fade handle (top corner of the body): the fade shades the waveform and is heard.
- [ ] Alt+drag an audio clip's right edge: the readout says "112 → 56 BPM"; every linked copy follows.
- [ ] The lower pane's "Notes | Mixer" switch appears only once something makes sound. Mixer shows the mixer in the
      same pane (no pane under the notes); Notes and F4 switch back.
- [ ] Mixer: drag a fader (no jump on click), Shift for fine, double-click for 0 dB, scroll ±0.5 dB, right-click to
      type. With several audio tracks selected, one fader moves them all by the same dB.
- [ ] Track header of an audio track: the level line shows the live level; drag it sideways; double-click resets.
- [ ] Under "+ Add track", the Master row shows the master's live level and dB once there is an audio track. Drag
      its bar sideways, double-click for 0 dB, scroll ±0.5 dB; click "Master" to open the mixer.
- [ ] Drop a loop on the timeline: its title bar reads "92 BPM · 2 bars · Stretch ▾" until you click elsewhere.
- [ ] Reverse an audio clip from its menu: it plays back to front, the waveform mirrors, ◀ shows; turn it off again.
      Reverse a Stretch clip at another song tempo: the stretched version also plays back to front.
- [ ] Normalise a quiet clip: its gain rises so the loudest sample hits full scale; a second Normalise says "Already
      normalised".
- [ ] Pitch +7 st on a Stretch loop: it sounds a fifth higher at the same speed.
- [ ] Drag an audio clip so it overlaps another: both stay on one row and crossfade; with Stack on or off alike.
      Drop a short clip inside a long one: the long one splits around it. Make three overlap: the earliest stops.
- [ ] Overlapping audio clips show an X with a diamond on top and a dot in the middle. Drag the diamond: the crossfade
      grows or shrinks evenly ("Crossfade 1/8 · 163 ms"). Drag the dot: "Curve +40%"; it is heard. Fades get a
      curve dot too.
- [ ] Drag the right edge of a one-shot audio clip past its file: it stops, "End of file".
- [ ] Split an audio clip (Ctrl+E), select both halves, Ctrl+J: one clip again, playing the same. Ctrl+J on two
      unrelated audio clips: a message, nothing changes.
- [ ] Track Out (6 HP): note jacks on top, AUDIO section below. Bind it to an audio track (Track menu): the note
      jacks dim, AUTO stays live. Patch OUT L into an effect and back into IN L: the track gets the effect, the IN
      light goes green, the mixer meter shows it. Bind it to Master: "M" on the screen, OUT is the mix. Bind to a note
      track and patch a synth into IN: the track gets a mixer strip and a level line. Bypass Track Out: what came
      back drops out, nothing feeds back.
- [ ] Open a patch saved before: every Track Out keeps its place, its track and its cables.
- [ ] A track with notes and no output: click the amber jack in its row. A Track Out (Drum Out for a drum track)
      appears in the first free space right of Tessera, bound to that track, its screen flashing; the jack goes.
      Ctrl+Z removes it. The track menu's "Add a Track Out for this track" does the same for any track.
- [ ] Mixer source chip: "IN · Track Out" on a note track fed by IN, "Bypassed" in amber while that Track Out is
      bypassed (the menu says which). Click the chip: Add a Track Out for this track; Show Track Out in the rack
      scrolls the rack to it (same zoom) and flashes its screen.
- [ ] Two Track Outs on one track, each with its own synth on IN: patching the second toasts "… has 2 sources now.
      Both play"; "Use only the new one" turns the first off. The chip reads "2 sources" and each input has a strip beside the track's;
      its arrow folds them. A fader drag is heard at once and is one undo step; the Track
      Out screen shows "IN -6.0 dB" / "IN OFF". The same cable into a third Track Out's IN: "counted once", no
      louder. Save and reload: levels stay. The Track Out's right-click menu has the same Use and Level.
- [ ] Sends: a Reverb track with its Track Out OUT → reverb → IN. On Lead's strip click "+" ▸ Reverb: the faders
      show sends to Reverb (band, hollow caps, "send -inf dB"). Drag Lead's fader up: the reverb is heard, Reverb's
      OUT meter moves; release is one undo step. Esc goes back; Lead shows a "Re" knob. Reverb reads "← 1". Unpatch
      Reverb's OUT: its chip reads "No OUT cable" in amber. Mute Lead: the reverb stops getting it. Solo Lead: Lead
      and the reverb are heard. Solo Reverb: only the wet sound. Reverb can't send back to Lead ("Would feed back").
      Delete Reverb: Lead's send goes; undo brings both back.
- [ ] Right-click Lead's send knob ▸ Automate in the timeline: a "Send to Reverb" lane opens; draw a dip and play: the
      knob follows (with a ring) and the reverb dips. In Show sends the strip meters show the send levels. The
      inspector's Track tab has Lead's send as a bar (click: the same menu), "Add send", and on Reverb "Gets sends from: Lead".
- [ ] Record ▾ Metronome While recording: record with a count-in: clicks on MAIN during the count-in and the take,
      higher on the bar; Track Out OUT has none. Always: clicks whenever playing.
- [ ] Arm an audio track with a synth on its Track Out IN; record 4 bars and stop: a red box grows with the waveform,
      then a clip "<track> take N" lies where recording started and plays back at the same level. Undo removes it.
      Loop on: each pass is a clip. Playing clips: the take lands in the first empty slot. Two armed tracks: two
      clips, one undo step.
- [ ] Bounce: select a note track's clips (voice on its Track Out IN, through an effect), Ctrl+B: the dialog lists
      Selected clips and Until silent; Bounce plays from a bar before with "Bouncing … · bar n of m" and Stop. The
      "… (bounce)" track appears at once with the take growing on it, in time with the original, which is muted at
      the end. Undo removes both changes. Stop partway keeps what was played. Until silent on a reverb tail: it stops a second after quiet.
- [ ] Export audio (Ctrl+Alt+E), master and stems, 24-bit: pick a file; it plays from the start with "Exporting ·
      bar n of m"; at the end the master file and a stem per sounding track are there, as long as the song (or
      the loop), no metronome. A muted track has no stem. Clips mode: it records until Stop. Stop early on the
      timeline: no files.
- [ ] Record ▾ Recording offset ▸ Measure it with CLICK → sound card out → loop back → armed audio track's Track Out
      IN: a message gives the offset; takes recorded afterwards line up with the click. Type 0: None.
- [ ] Mixer: right-click a strip name ▸ Latency 480: a bounce of that track lands 480 samples earlier.
- [ ] File ▸ Audio files…: every file with length, format, size and clip count; a missing one first with Find file….
- [ ] Select an audio take and a loop clip from another file on one track, Ctrl+J: "Gluing…", then one clip "<track>
      glued" in their place, sounding the same. Undo brings both back.
- [ ] A drum loop in the audio editor shows a small mark under each hit. Its clip menu ▸ Split at transients: one
      clip per hit, same sound. Make triggers from audio: a "<track> triggers" drum track under it, notes on its Hits
      lane at each hit, louder hits louder; through a rack drum it plays in time with the loop.
- [ ] Group two sounding tracks (Ctrl+G): a group strip after the last one, the tracks say "→ <group>". Its fader
      and pan move both together; M silences both; undo works. Ungroup: the strip goes, they go to the Master.
- [ ] Audio editor: double-click a hit: a marker (line + ruler handle) pins it to the nearest 1/16; drag it: the ruler's
      beats bend, the clip plays the hit later or earlier, in time, same pitch once the render is ready. Right-click:
      remove. Clip menu ▸ Pin every hit to the nearest 1/16 on a loose loop: it plays tight. Save and reload: kept.
- [ ] Recording in Stack mode, loop over an audio clip, three passes: one clip whose title says "take 4", playing the
      last pass. Split it, pick take 2 for one part (right-click ▸ Take): the waveform and sound change; undo works.
      Glue the parts: one new file that sounds the same. Save and reload: the takes and picks are kept.
- [ ] In the in-panel editor, show the mixer and maximize the pane: the transport and Full editor sit at the right of
      its header, as for the notes, clear of the peak readout.
- [ ] Drum Out: patch a drum module's output into lane 1's IN: the drum track gets a mixer strip ("IN") and a level
      line; the kick plays through MAIN. Kit OUT carries the lane INs; patch it through an effect into kit IN: the
      effect is heard, the light goes green, and there is no feedback (kit IN never reaches OUT). Hover lane 1's IN:
      it is named after the lane ("Kick audio input").
- [ ] With lane INs patched, the mixer shows a narrow strip per lane after the drum strip (lane colour and name). Drag
      a lane fader: its meter and the kit's sound follow at once, one undo step on release; double-click resets;
      pan moves the lane left and right. Save and reload: the levels stay.
- [ ] Right-click an audio track's fader (mixer) or level bar (track row): Automate in the timeline adds a Volume lane
      at the current level and opens it; the scale reads +6.0 dB to -inf dB. Draw a lower point and play: the fader,
      the level bar and the dB follow, with a ring in the lane colour. Same for Pan. Muting the lane gives the
      control back.
- [ ] Right-click the Master level bar: Automate in the timeline. A Volume lane opens under the Master row (which sits
      above "+ Add track"). Draw a fade and play: the Master bar and the mixer's Master fader follow, with a ring.
      The arrow beside "Master" folds the lane. Mute the lane: the fader is free again. Save and reload: it stays.
- [ ] Arm a track with a Volume lane and record: drag its fader up and down. On stop, the lane holds the move (one
      undo step) and plays it back. Dragging the pan meanwhile leaves the Volume lane playing.
- [ ] Select an audio clip: the notes pane becomes the audio editor under the same header. Drag the window (Start in
      file), its edges (they catch beat lines; Alt frees), and a beat line in the ruler ("112 → 103 BPM"). Ctrl+scroll
      zooms, double-click fits. Maximize and restore the pane: the waveform stays in view. Click the ruler between
      beat lines: the song plays from there and a green line moves through the file. Launch the clip from its slot
      in the launcher instead: the green line moves through it too, wrapping at its loop.
- [ ] With the mixer showing, the lower pane keeps its maximize button, splitter and focus ring; Tab goes song ↔
      lower pane; Shift+Tab maximizes it; F4 switches notes/mixer and keeps it maximized. Note keys (Delete,
      Ctrl+A) do nothing while the mixer shows.
- [ ] Ctrl+drop a file on an audio clip (timeline and slot): the clip keeps place, length, gain and fades, and plays
      the new file. Replace file… in the menu does the same.
- [ ] Save the patch, reload: the audio plays. Copy and paste the Tessera: the copy plays its audio too.
- [ ] Delete the stored file from patch storage (autosave/modules/<id>/audio) and reload: the clip shows stripes and
      "Missing file", a toast says so; Find file… puts it back.
- [ ] Save project as …: a "<name> audio" folder appears beside it; open the project in a new Tessera: it plays.
- [ ] File → Remove unused audio after deleting an audio track: one undo step; undo brings the clips back.
- [ ] In the in-panel editor (80 HP), the mixer shows in the lower pane and plays the same.
- [ ] A song without audio: no Notes | Mixer switch, no change in Rack's CPU meter against the previous version.

## Bug batch, 9 Nov

- [ ] New Roll: the timeline opens on bar 1. Octaves on Transpose snaps while dragged.
- [ ] Mixer open, click a MIDI clip and an audio clip: each brings its editor back. The tab reads Audio with an audio track selected.
- [ ] Ctrl+drag, Ctrl+D, paste: independent copies. Ctrl+Alt+drag: linked. Link identical clips links matching timeline clips.
- [ ] A note clip won't move, paste or drag onto an audio track, or the other way round. An audio track's menu has no Input, MIDI channel, Create clip or Import MIDI.
- [ ] Split an audio clip, change one piece's gain: the other stays. Same settings: Glue rejoins them.
- [ ] Bounce audio: the new track shows at once; Stop on the message keeps what played; only that track plays; solo buttons and the loop are as they were afterwards. With Selected clips, an unselected overlapping clip stays out.
- [ ] Bounce a track that only receives sends (a reverb fed by a note track's synth): the new track holds the effect's sound, also when the sender or the receiver is muted. Soloing the receiver by hand plays the same.
- [ ] Ctrl+Enter with the mouse on the panel, and on the in-panel editor, opens the full editor; the same there closes it. Holding it doesn't flicker.
- [ ] Alt+F and Alt+C on a scrolled song with lanes open and tracks resized: the top track stays at the top; the same key again brings all back. The song pane's tool menu has both, greyed out when there is nothing to do.
- [ ] Bounce notes: instant, one clip, a new track with no devices; all playheads on their channels or one alone; As written; CV lanes come across; a panel clip lands in the same scene. A knob lane is baked into the notes.
- [ ] Bounce notes matches playback: a Motion device before Playheads with a Curve on Pitch: the new track plays the same notes as the original. Note bend curves, a curve sent to an AUTO jack and a pitch bend lane all come across.
- [ ] Curve pane: pick points, press Delete: only the points go, one undo step; notes stay. Click a note, press Delete: the note goes. Select another track: the curve closes.
- [ ] Open the devices in the panel editor, open the full editor: the devices are open there too. The same for the lower pane, the mixer and the drum view. Maximize a pane, zoom, scroll, resize a track and open its automation lanes in one editor: the other shows the same when you switch. Check the panel still fits with the devices open.
- [ ] Mixer pane heights: over 200 px faders; 80 to 200 px knobs stacked, no big gap, the dB shown when tall enough; under 80 px knobs side by side; under 62 px no M and S. Level and pan drag at each size.
- [ ] A playhead segment dragged to the clip's full length stays there while playing.
- [ ] 30 HP panel: IN L and R in RECORD; meter clear of MAIN. Record from Roll IN, from another track and from Master mix each make a take.
- [ ] Audio track with OUT → effect → IN: Clips and IN strips show; muting Clips leaves the effect playing; S on an input solos it and its track, one undo step; pan moves live.
- [ ] Lower pane under 200 px: knob strips, level knob drags, M and S work.
- [ ] Note Repeat on a held chord: the whole chord repeats at Rate; Gate shortens hits; Decay fades them; a live-played chord stops when released.

## Playhead Offset, 12 Nov

- [ ] Two playheads on one segment, the second at Offset +1/4: a round, the second line trailing a beat behind its notes. Double-click Offset: back to 0.
- [ ] Offset -1/16: the first note of the first pass is skipped; on the next pass it plays just before the loop.
- [ ] On the timeline, Offset +1/8 on a clip with a note in its last 1/8: that note doesn't play; nothing sounds after the clip ends.
- [ ] Right-click Offset, automate it with a lane stepping from 0 to +1/4 mid-bar: the playhead pauses a beat, no note plays twice. MIDI export with devices applied matches what you hear.
- [ ] The card fits the panel editor with the divider moved; MOVE shows On, Rate, Direction, Offset.

## Arpeggiator patterns, 12 Nov

- [ ] Hold C E G on an Arpeggiator: Up & down plays C E G G E C; Converge C G E; Diverge E C G; Converge & diverge C G E G; Thumb up C E C G; Pinky up C G E G; Random other never the same note twice in a row; Random once each note once per round, the same order every round; Shuffle a new order each round; Down & up G E C C E G; Walk wanders from C, the same path each time you hold the chord; Pattern a 16-step line that changes when you change the notes.
- [ ] Two chords back to back (or with Hold): the second starts from its lowest note. Move one inner voice: the pattern carries on.
- [ ] A song saved by 2.0.9 with an Arpeggiator on Random, Chord or As played opens with the same pattern.

## Effect loops and the chain, 13 Nov (docs/DECISIONS.md §153)

- [ ] An audio track's Track Out: OUT into a delay, the delay back into IN. The mixer shows **Clips** and a strip named
      after the delay, at 100%: only the delay is heard. Drag it to 50%: the dry loop and the delay both in full, never
      hollow. 0%: only the dry loop. Double-click: 100%. Each drag is one undo step.
- [ ] **M** on the loop strip: the dry sound passes untouched. The Track Out's screen says **FX OFF**, then **FX MIX 50%**.
- [ ] A Track Out bound to the Master, OUT through a filter, back into IN: the Master shows **Mix** and the filter left of
      its strip; the arrow on **MAIN** folds them. The Master's Mix strip has no pan or solo.
- [ ] Two loops on one track: drag the second strip's name left of the first (a marker shows where it lands); the
      order swaps and you hear it. Undo swaps back. Right-click a name: **Move left** / **Move right**.
- [ ] A note track with a synth on Track Out 1 IN and a reverb loop on Track Out 2: the reverb hears the synth. Move the
      reverb before the synth: the synth plays dry.
- [ ] Patching a loop never shows the "has 2 sources now" message.
- [ ] Drum Out Kit OUT through an effect into Kit IN: a Mix strip after the lane strips.
- [ ] A track that receives sends, with no effect patched: you hear what it is sent. Patch a reverb loop at 100%: only
      the reverb.
- [ ] Open a patch saved by 2.0.9 with a loop on an audio track: it sounds the same (loop at 50%). One whose Clips were
      off: Clips come back at 0 dB and the loop opens at 100%.
- [ ] The mixer under 200 px tall: loop strips show a Mix knob with its percentage.

## A clip's own devices, 14 Nov (docs/DECISIONS.md §157)

- [ ] A track with an Arpeggiator and an Echo, two clips. Show one, click **Own** on the card at the strip's left: the
      cards turn the clip's colour, sound the same, and the slot shows a light dot, the timeline tiles a light device
      card. Change its
      Arpeggiator: only that clip changes. Undo goes back step by step.
- [ ] Click **Track** while it plays: the next notes go through the track's devices; the dot becomes a ring and the
      card dark with an outline. Both read on a light clip colour (yellow) and a dark one. **Own**
      again: its own settings are still there.
- [ ] On the clip's own chain, click **Edit them** on the dashed block: the track's devices show, the line under the
      switch says the clip doesn't play through them. Click the block again: back to the clip's.
- [ ] Launch the two clips in turn: each plays through its own choice; no note hangs when switching or stopping.
- [ ] Timeline: the clip with its own devices plays through them where its tiles are, the other through the track's.
- [ ] Play a key on the armed track while the clip with its own devices plays: the key goes through the track's chain.
- [ ] Put a Curve modulator on the clip's own Arpeggiator Gate: the curve is listed as the clip's ("clip"). Copy the clip to
      another track: its devices and curve come along and still play.
- [ ] A clip's menu › **Devices** › **Use its devices for the whole track**: the track's devices become the clip's; the
      clip switches to the track's. **Delete its own devices**: the mark goes.
- [ ] Save, reload: everything as it was. MIDI export with Devices: Applied plays each clip through its chain.

## The own-devices mark and the cached device strip, 15 Nov (docs/DECISIONS.md §158)

- [ ] A playhead clip in a launcher slot: its bands, no diagonal lines under them. A clip with its own Playheads: the
      slot's stripes count its own playheads, and its Own dot sits left of them.
- [ ] Device strip, stopped: hover a tag, an Insert +, the Track | Own switch, a card's power button: each lights up at
      once and goes back when the mouse leaves. Drag a tag, open its panel, map a modulator, change the scheme: the
      strip shows each change at once.
- [ ] Play with an LFO on the Arpeggiator's Gate: the Gate tag and its picture move smoothly, and the tags beside it
      hold still. Stop: the picture settles on the last value.
- [ ] Switch tracks and clips, scroll the strip sideways and resize it: nothing is left over from before.
- [ ] A tag › **Modulate, automate…** › **Modulate with** › **A new modulator…** › LFO: the LFO is made and moves the
      tag at +50% (a dot on the tag, the depth bar under it). One undo removes both. The browser's chips name each
      device ("Arpeggiator", not an empty chip) and offer only places that can reach the tag.

## Tile velocity and transpose with playheads, the level line, 15 Nov (docs/DECISIONS.md §159)

- [ ] A track with playheads, one clip on the timeline twice. Select the second tile and press Up five times: it plays
      a fourth higher than the first; MIDI export with devices applied matches.
- [ ] Note tiles have no level line: their title bar and body only move them (and Alt slips). An audio clip: hover it,
      a faint line under its title; drag the line down to −6 dB: the line stays, shaded above. Hover it: "Gain −6.0 dB
      · double-click for 0 dB". Double-click: 0 dB, the line goes. Its title bar still only moves it.


## Ties, glides and voice allocation, 17 Nov (docs/DECISIONS.md §176)

- [ ] A bass track on 1 voice into a VCO, ADSR and VCA. Draw two touching notes, select the second, press **J**: a dot
      on the joint. Play: one attack, the pitch jumps at the joint. Drag the dot sideways: a glide opens both ways;
      the VCO slides across the joint and the envelope never starts again.
- [ ] Select the tie: two end handles and a hollow middle one. Drag the start into the first note and the end into
      the second (on the grid; Alt free): the readout says "Glide 1/16 before · 1/8 after". Drag the middle handle up
      and down: it bends. Each drag is one undo step.
- [ ] Transpose the second note: the line stays joined. Move it away by a bar: an open dot, and it plays with its own
      attack. Move it back: tied again.
- [ ] **J** on the tied note: untied, the glide now drawn as the notes' own bend, and a new attack at the joint.
      Right-click a tie → **Untie, remove the glide**: both notes plain.
- [ ] A chord C-E-G touching D-F-A, select all six, **J**: three lines; on 3 voices each voice glides to its nearest
      note with no new attack.
- [ ] A tie from the clip's last note to its first, clip looping: no new attack at the loop. Stop: the gate drops.
      A song loop over a tied joint: the gate drops at the wrap.
- [ ] Arm the 1-voice track, play legato on a MIDI keyboard: no new attacks while you play, and the take shows ties;
      play detached: separate notes. On a 4-voice track the same playing records chords.
- [ ] Voices ▸ Allocation ▸ Reuse on a 4-voice track: a repeated pitch always comes out on the same Track Out
      channel. Reset: a strummed chord puts its lowest note on channel 1. Rotate: each new note on the next channel.
- [ ] Export MIDI with a tie: the first note ends a 1/128 after the second starts. Expressions MPE and Ties as **One
      note with bend**: one note, its glide as bend. Import that overlapping file again: the notes come back tied.
- [ ] DAWproject: a note with a drawn bend, timbre and pressure, a tie with a glide, and a recorded bend-wheel lane.
      Export (Automation As CC) and open it in a program that reads DAWproject files with note expressions: the
      note shows its pitch, timbre and pressure
      expressions where they were, the tie plays legato with its glide, and the track has the pitch bend lane.
      MIDI export of the same: the bend wheel moves, and a synth set to ±2 bends as Tessera did.

## DAWproject import, 17 Nov (docs/DECISIONS.md §178)

- [ ] Roll ▾ → Import DAWproject… on a project from another program with note tracks, an audio track, an effect
      track with sends, a group and scenes: Roll asks first; the tracks, mixer levels, sends, group, clips, scenes,
      markers and tempo come across, Plays shows Timeline, and the audio plays in time at the song tempo.
- [ ] The message lists the project's instruments by track and anything else left out. Ctrl+Z brings the old song
      back; Ctrl+Shift+Z the imported one.
- [ ] Save the patch, reload it: the imported audio plays (its files are in the patch).
- [ ] Export DAWproject from Roll and import it again: the same song, ties and note curves included.
- [ ] A project whose audio file is missing: the clip shows it missing, and Find in a folder brings it back.

## Clip control, 17 Nov (docs/DECISIONS.md §179)

- [ ] Launchpad X or Mini MK3: Clip control → Controller → it; input and lights → its MIDI port. The pads light in
      the clips' colours; a pad launches on the launch quantize (flashing, then pulsing); an empty pad stops its
      track; the right column launches scenes; the arrows move the window and its outline in the launcher; the top
      right button stops all. Remove the Roll: the Launchpad goes back to its own mode.
- [ ] APC mini MK2: the same with its scene buttons and track (stop) buttons; Shift + the last four track buttons
      move the window; the track buttons light while their track plays.
- [ ] Any 8x8 pads with Bottom-left pad C1: a pad controller launches; no lights are sent.
- [ ] Right-click a slot → Learn MIDI, press a key: the slot shows a dot, its menu names the key; the key launches it.
      Learn the same key for a scene: the slot loses it. Forget MIDI, then Forget learned controls. Undo each.
- [ ] Program changes launch scenes on: program change 2 launches scene 2. Channel 5: messages on other channels
      do nothing.
- [ ] Save and reopen the patch: the controller, its ports and the learned controls come back.

## Input lights and follow, 17 Nov (docs/DECISIONS.md §180)

- [ ] Play a MIDI keyboard into Roll with no track armed: each held key lights on the piano roll keyboard with an
      outline, its grid row gets a faint band, and both go out on release. The same with REC CV (gate + V/OCT) and
      keyboard play (Ctrl+K). With the song's key and live input following it, the snapped key lights.
- [ ] A drum track: hitting a pad lights its lane name.
- [ ] Turn on playheads on a clip and follow (Ctrl+F, Page by page and Scroll smoothly): the notes view stays put
      while it plays. Turn the playheads off: following works again.

## Pane restore freeze, 17 Nov (docs/DECISIONS.md §181)

- [ ] In-panel editor: maximize the notes pane, open Devices, drag the splitter so the song pane is as small as it
      gets, then press the top-right restore button. Both panes show at once and Rack stays responsive. The same
      in the full editor, and with the song pane maximized instead.

## Paste modulators anywhere, 17 Nov (docs/DECISIONS.md §182)

- [ ] Copy a track LFO that moves two devices. Right-click a card → Paste LFO into <card>: it lands in the card's
      DEVICE section and keeps only the move on that card; the message says one move was left behind. Undo.
- [ ] Right-click the SONG section → Paste LFO into the song: both moves stay. Copy that song LFO, select the
      TRACK section, Ctrl+V: it lands on the track as "LFO 2".
- [ ] Copy a card with its track envelope and paste after another card: the envelope still goes to the track.

## Input names, 17 Nov (docs/DECISIONS.md §183)

- [ ] Two Track Outs on one track, both with IN patched. Mixer: right-click IN 1's name → Rename… → "Synth": the
      strip, the FROM row of a send from it and the sources list say Synth. Undo brings back IN 1. Right-click the
      other Track Out module → Input name → "Mic": the mixer follows. Clear it: back to IN 2. Save and reopen.
- [ ] Mixer with tracks filling the width and a note-only track: "1 track plays notes only" never overlaps Master.

## Tempo and time signature changes, the song pane's grid and key, 27 Nov (docs/DECISIONS.md §205)

- [ ] Right-click the BPM field → Draw tempo changes: the Master row shows (also in a song with no audio), with a flat
      Tempo lane at the knob's tempo. Draw a ramp from 120 to 140 over 4 bars and a held step down at bar 8. Plays =
      Timeline, play: the BPM field climbs, holds, steps down; the metronome follows. Turn TEMPO up 10: every part of
      the lane plays 10 faster. Plays = Clips: the knob's tempo. Patch CLOCK: the clock's tempo; the lane waits.
- [ ] Lane menu → Range ±10: the points keep their tempo, the scale is finer. Mute: the knob's tempo.
- [ ] An audio loop on the timeline: steady stretches sound clean after half a second; the ramp plays like tape.
- [ ] Right-click the ruler at bar 5 → Time signature from bar 5 → 7/8: a 7/8 chip at bar 5 and a 4/4 chip at bar 1;
      bar lines and numbers follow; Snap Bar moves clips to the new bar lines; the metronome accents bar 5's start.
      Drag the chip to bar 7; click it → Remove this change. Each is one undo step.
- [ ] The top bar shows Key ▾ and Snap ▾ after 4/4 (the in-panel editor: grid and ♯ icons after its tools,
      with the setting in the tooltip). Set the song pane to Bar and the notes to
      1/16: clips move by bars, notes by sixteenths. Ctrl+1 over each pane changes only that pane's grid. The key chip
      sets the song key: the piano roll's key chip follows (unless the clip has its own).
- [ ] Export MIDI and DAWproject from a song with both kinds of change; open them in another program: the tempo and
      the bars line up. Import them back: the Tempo lane and the chips come back.

## Modulators on automation lanes, 20 Dec (docs/DECISIONS.md §211)

- [ ] Demo song, Chords' menu: Add automation lane → Modulator → LFO. A lane called LFO appears on the next free AUTO
      channel and the device strip opens on the LFO's settings; nothing asks for a knob. Auto Out shows "LFO" with a
      moving bar while playing, and no "~ LFO" line (rename the lane to Wobble: "~ LFO" shows under it). One Ctrl+Z removes both the lane and the LFO.
- [ ] Its lane menu says Map a knob… (Map another knob once one is mapped). Touch a VCF's
      cutoff: the knob gets the mapping mark, the lane keeps the name LFO, and the header shows "→ VCF · Cutoff".
      Play: the knob sweeps its whole range, once a bar.
- [ ] The lane header shows a "~ LFO" chip before "AUTO n · volts": click it, the strip opens on that LFO. Change
      its Rate to 4 bars: the wave drawn across the lane follows. No "Click to add a point" hint over the wave.
- [ ] A Pan lane with a wobble around the centre: pick a part, drag Scale and the box's top and bottom: both sides move and
      the centre stays. The same on a lane of Transpose's Semitones, and on a lane from -5 to 5 V (§255).
- [ ] Scroll the timeline until a long clip starts left of it, then drag the clips pane's edge, the header's edge and the
      divider between the panes: no clip or note shows outside its own pane during the drag (§255).
- [ ] Change notes ▸ Pitch ▸ Fill gaps… on two notes with a gap: notes step from one to the other in the key. Undo is one
      step, named after it (§260).
- [ ] A chord (C4, E4), then G4 right after it. Select C4 and G4, J: the line goes from C4 to G4, and one voice glides
      while E4's gate ends. Move G4 up and down: the tie stays on C4, also during the drag. Select E4 and G4, J: the tie
      moves to E4. J again unties. Save, load: the same (§259).
- [ ] A lane, a part of 16 bars, Wobble: drag the speed chip up. It passes 64 and stops at 1024; the number fits its chip.
      Ctrl+drag changes it one by one. Drag the box down to one bar: the chip says 64. Keep: the drawing doesn't change
      (§258).
- [ ] With a part picked, press 1, 2, 3, 4, 5: the shape changes, one at a time, with the same part and depth. Enter keeps
      it; 6 fades it; 7, 8, 9 and 0 smooth, simplify, reverse and invert. The same in a track's lane, a clip's lane, the
      curves on notes, a Curve modulator and a zoomed drum hit. With no curve open the keys do nothing (§258).
- [ ] Copy a few notes from the middle of a timeline clip, click an empty track, Ctrl+V with the mouse over the song pane,
      then again over the piano roll on another empty track: a clip like the first one appears at the same place, with
      the notes at the same time. Undo removes it in one step (§256).
- [ ] The same onto a track with a clip there: the notes go into that clip. Ctrl+V on the first track says the notes are
      already there. Copy a clip next: Ctrl+V in the song pane pastes the clip again (§256).
- [ ] Copy a timeline clip, click another track's name, Ctrl+V: the clip lands on that track at the playhead (§256).
- [ ] Copy notes from a slot and paste on an empty slot of another track (§256).
- [ ] With the timeline playing, select a track with no clip: a click in the piano roll's time row moves the song's playhead.
      Double-click the notes area: a 4-bar clip appears on the timeline at that bar, and its playhead moves too (§257).
- [ ] Turn that empty clip's Loop off: its playhead still shows and moves (§257).
- [ ] With the timeline playing, open a clip that is only in a slot and click the time row: a message offers Place on
      timeline, and the button puts it there without cutting another clip (§257).
- [ ] Click the LFO lane's name, then its wave: the LFO's settings open, no toolbox, no point, and no row moves.
      Right-click both: the menu starts with LFO settings and Draw points, and the rows stay where they are, as on a
      lane with a drawing. The inspector's Track tab has Settings for it, Edit curve for the others (§251).
- [ ] A new lane's row shows its name, chip and value whole. Drag its bottom edge up: they are never cut, then they hide.
- [ ] Choose Draw points and draw two points on that lane: the wave rides on top of the line. LFO Bipolar on: it swings around the line.
- [ ] Modulator → Curve: its drawing opens in the lower pane; the lane rests in the middle and the knob follows the
      drawing's heights.
- [ ] Lane menu → Modulators on this lane: the LFO's submenu (Open its settings, Delete modulator), Convert to
      points: the lane gets points along the wave, the chip and the LFO go; the knob moves as before. Undo brings
      the LFO back. Add a modulator → Random: a second chip; both add up.
- [ ] On a drawn lane, Modulators → Add a modulator → LFO: it starts Bipolar at 20%, the wave swings around the curve and
      the curve still shows; a click on the lane still opens the curve toolbox (§252). One Ctrl+Z removes it.
- [ ] A modulator that also moves a device setting: its lane submenu says Take it off this lane, which keeps the
      other move.
- [ ] Modulator → LFO with Restart: Each note: a chip but no drawn wave; Convert to points is greyed out.
- [ ] An old patch with a modulator sent straight to a rack knob: the knob still moves, and the route still shows
      in Moves; no lane is added.
- [ ] Add an LFO lane, Delete lane: the LFO goes from the TRACK section too. Add a Curve lane: only "~ Curve" shows
      on it, and its Moves list names only that lane. Undo three times: the LFO lane comes back with its chip.
- [ ] Lane menu → Output → AUTO channel 5 on a modulated lane: the chip stays, the modulator's Moves says AUTO 5 with
      the same amount; Auto Out shows it beside jack 5. One Ctrl+Z puts both back.
- [ ] A modulator that also moves a device setting: Delete lane keeps it and its device move.
- [ ] Click Chords' "~ LFO" lane chip, then open Lead's devices: Lead's strip shows only its own modulators, not
      the LFO. Back on Chords, the LFO's settings are open again.
- [ ] An LFO lane's menu: Simplify, Quantize, Invert, Reverse, Randomize and Clear are greyed out; Stamp a shape is
      not. Draw a point: they work. The menu says Rests in the middle and Learn what to record.
- [ ] Convert to points on a sine LFO lane: about two points a cycle, and the lane plays as before. The "10 V" and
      "0 V" labels stay readable over the wave.
- [ ] Lead's lower lane → Timbre (or a new note curve) with nothing drawn: the lane says "Drag from a note's line to
      draw its curve"; draw in one note and the line goes.
- [ ] + in the SONG section: each modulator has a short plain description; typing "sine" finds LFO.
- [ ] All 8 AUTO channels used: Modulator says "All 8 AUTO channels have a lane"; 8 track modulators: it says the
      track is full. The Master's add-lane menu has no Modulator item.

## Note curves, 20 Dec (docs/DECISIONS.md §212, issue #24)

- [ ] Demo song, Lead's Hook: lower lane menu → Add note curve. The lane shows Curve 1; the menu lists Curve 1 under
      Pressure, then a Curve 1 label with Rename…, Output (AUTO 1, per voice) and Delete note curve.
- [ ] Select all notes: each gets a strip labelled Curve 1. Drag up from a note's line: the curve rises in that note
      only. Undo takes it away.
- [ ] Auto Out on Lead: jack 1 says Curve 1, per voice. Play: a thin bar per voice moves; a poly cable to a scope
      shows one channel per voice. Lead with a chord: each voice has its own value.
- [ ] Rename… → Cutoff: the lane button, Auto Out and the strips say Cutoff. Output → AUTO channel 3: Auto Out moves
      it to jack 3; channels with an automation lane are greyed out. One Ctrl+Z each.
- [ ] Delete note curve, then Add note curve again: the new Curve 1 starts flat in every note. Undo twice brings the
      drawn curve back.
- [ ] Add automation lane after adding a note curve: the lane takes a different AUTO channel.
- [ ] Add 8 note curves on a track with no lanes: Add note curve greys out; the toast says 8 at most.
- [ ] Drums: lower lane menu → Add note curve. Each hit gets a stem; drag one up. The inspector shows a Curve 1 row
      for the selected hit. Auto Out sends one channel per drum output.
- [ ] Lead: add a Note modulator. Follows lists Velocity to Pressure, then Cutoff (only the track's own curves). Pick
      it: the cell says Cutoff and the modulator follows each note's starting value.
- [ ] An old patch with a Note modulator on Timbre still says Timbre.
- [ ] MIDI export with Expressions MPE: each note's curve is its AUTO channel's CC (Cutoff on AUTO 3 → CC 11) on the
      note's channel. With Flatten or Off there are no such CCs. DAWproject export leaves them out.
- [ ] Note modulator following Cutoff, mapped to a device setting: draw a rising Cutoff in one long note; the
      setting sweeps up while the note plays and holds at the end.
- [ ] Copy notes from a track with Cutoff (slot 1) into a track whose Curve 1 is "Pan" and Curve 2 is "Cutoff": the
      points land on Cutoff; Pan stays flat. Paste into a track with no Cutoff: no curve points.
- [ ] Delete the Auto Out that follows Lead: the note curve's menu says No Auto Out follows this track.

## Curves rest at 0 V, note curve ranges, 21 Dec (docs/DECISIONS.md §213)

- [ ] Demo song, Chords' Cutoff lane menu → Voltage range: the presets, Top and Bottom fields, and "Where nothing is
      drawn it sends 0 V". No "Rests in the middle" item.
- [ ] Type Top 8 and Bottom 2 (Enter after each): the submenu reads 2 to 8 V and says it sends 2 V, the end nearest
      0 V. Each typed value is one undo step. Typing a bottom above the top changes nothing.
- [ ] An empty lane on −5 to 5 V shows a thin 0 V line in its middle and sends 0 V on a scope.
- [ ] Open a patch saved before this change with an empty lane on 0 to 10 V and "Rests in the middle" on: it still
      sends 5 V, and the lane shows one point at 5 V.
- [ ] Lead's lower lane → Add note curve → Voltage range → −5 to 5 V: the line in every note moves to the middle.
      With Auto Out following Lead, a chord with no points sends 0 V on every voice.
- [ ] Drag up from a note's line: the readout says volts ("Curve 1 2.50 V"). Then press 7 px to the right of the
      note's first point and drag: the first point moves; no new point appears.
- [ ] A drum hit with a note curve on −5 to 5 V and nothing drawn sends 0 V on its Auto Out channel.
- [ ] Export MIDI with Expressions: MPE: a note with nothing drawn on a −5 to 5 V note curve sends CC 64.

## The curve toolbox on automation lanes, 21 Dec (docs/DECISIONS.md §214)

- [ ] Demo song: click the Cutoff lane's name. The toolbox opens on top of the lane: **Done**, then the icons in groups.
      Hover each icon: the tooltip says what it does, and Select, Draw, Erase and Quantize name their keys (S, D, E,
      Q). **Done** or Esc closes it.
- [ ] With Draw, draw a wiggle over bars 2 to 4. With Select, drag across bars 2 to 4: a blue box that hugs the curve,
      with a **Scale** chip; the points inside turn blue. A click in empty space lets go of it.
- [ ] Press each button once on the part: Smooth (the wave keeps its height, corners round off), Simplify, Quantize,
      Reverse, Invert, Hold, Straight, Curved, Clear. The curve outside bars 2 to 4 never moves. Each is one Ctrl+Z,
      and Ctrl+Shift+Z gives the same points back.
- [ ] Drag Scale up and down, then the inside of the box: the readout says "Scale N% toward 0 V" and "+x.xx V". One undo
      step each.
- [ ] Ctrl+C on the part (a toast says the shape is copied), pick bars 7 to 11, Ctrl+V: the wiggle fills the longer
      part. Paste it on a clip lane in the piano roll too.
- [ ] With no part picked, Smooth and Invert act on the whole lane.
- [ ] Line tool and Shift+Draw: straight lines.
- [ ] Right-click the lane: the same actions under "Curve: the picked part" (or "the whole lane"), with Q and Ctrl+C
      / Ctrl+V shown.
- [ ] Narrow the clips by dragging their right edge: groups fold into **⋯**, which lists them; nothing is clipped.
- [ ] Piano roll: press A, the jack icon, click in the lane. The note tools give way to the toolbox with the note blocks; the
      snap stays. Esc twice brings the note tools back.
- [ ] Plaster and Sand schemes: icons, the band and the handles are clear.

## Shapes with handles, 22 Dec (docs/DECISIONS.md §215)

- [ ] Demo song, Cutoff lane (make it taller): pick bars 3 to 7 with Select, click Wobble. An amber box with
      chips for depth, speed, **Keep** and **Discard**, and two round dots on its edge. The song hasn't changed: Ctrl+Z
      undoes whatever came before, not the wobble.
- [ ] Drag the left dot right: the wobble fades in. Drag the depth chip up and down (Shift: fine), below zero it turns
      over. Drag the speed chip sideways. Each readout says what it set.
- [ ] Keep: points appear, about two a cycle, matching what was shown. One Ctrl+Z removes them all; Ctrl+Shift+Z
      brings them back.
- [ ] Place a Ramp, press Esc: gone, nothing to undo. Place a Swell, click outside it: kept. Place Steps, press D:
      kept, Draw is on. Place Jitter, click Smooth: kept, then smoothed (two undo steps).
- [ ] With no part picked, click Ramp: a toast says to drag; drag across bars 8 to 10: the ramp shows with handles.
- [ ] A −5 to 5 V lane: Wobble swings both ways around the curve. A 0 to 10 V lane: up only.
- [ ] Clip lane in the piano roll: the same shapes and handles; Notes keeps a live shape.
- [ ] Lane menu → Shape → Wobble does what the button does. No Stamp a shape, no Randomize.
- [ ] Light schemes: the chips, their icons and the green Keep read clearly.

## Curves on the notes, 22 Dec (docs/DECISIONS.md §216)

- [ ] Demo song, Lead clip: the switch with note blocks and a wave sits after the clip's name. Wave, then pick
      Timbre: the tool strip becomes the curve toolbox with **Timbre ▾**. Esc twice (part, then toolbox) brings the notes
      back.
- [ ] Draw across bars 2 to 4: every note under the stroke gets it, resting on its own row. Hover a note: its range
      box and the grip on top; drag the grip: every curve gets taller or shorter, nothing to undo.
- [ ] Click one note, draw across the phrase: only that note changes. Shift-click a second: both change.
- [ ] Chords clip, Timbre: draw across a chord: every note of it gets the same curve. Click one chord note, Wobble on
      the picked note: only it wobbles.
- [ ] Select across bars 3 to 4, Wobble, Keep: one shape across the notes, each a slice; one undo step.
- [ ] Scale and a drag inside the box; Invert, Smooth, Hold. Ctrl+C on a note, click two others, Ctrl+V: the shape fits
      each one's length.
- [ ] Delete with a part picked clears the curves there; the notes stay.
- [ ] Curves → Pitch: a drag inside the box moves bends by whole semitones (Alt free). Dragging a bend point still snaps to rows.
- [ ] Back on the note tools, the timbre curves show faint. Press on a curve line above a note: the toolbox comes
      back, nothing changed (Ctrl+Z undoes the earlier edit, not a new one).
- [ ] Curves → Add note curve: a new curve, edited right away; its name's menu has Voltage range. At −5 to 5 V the
      note's row is the middle and the curve goes above and below.
- [ ] Play: each note's timbre moves the TIMB jack per voice; a note curve moves its Auto Out channel per voice; a
      Note modulator following the curve moves with it. Stop: no gate stays high.
- [ ] Export a project (DAWproject): a held timbre point stays flat until the next point.
- [ ] `dense-curves.vcv` (384 notes with curves): scroll and zoom stay smooth with Timbre shown; drag the pane
      divider: no stall (the GPU-memory guard, §168).
- [ ] Light schemes: the faint curves and the range box read clearly.

## The Curve modulator and drum hits, 22 Dec (docs/DECISIONS.md §217)

- [ ] `curve.vcv`, lower pane → Bass Key steps: the header shows Length, the toolbox, Moves, Delete modulator and ✕.
      No Step | Ramp, no ready shapes.
- [ ] Drag across bars 5.3 to 6.3: a box with Scale. Wobble: the depth chip reads "+4 steps", the speed chip and
      fades work, the line shows the wobble with its stairs; Keep makes one undo step called "Wobble curve".
- [ ] Draw a stroke: held steps on the rows. Erase a few points. Line tool: a straight line.
- [ ] Right-click a point: Hold, Straight, Curved, Delete point. Curved eases in and out.
- [ ] Click in the pane, then Q, Delete, Ctrl+C on a part and Ctrl+V on another part.
- [ ] Shift+drag still boxes points; a plain click still adds a point.
- [ ] Play: the Transpose follows the curve as before on the user's own patches (nothing about playback changed).
- [ ] Demo song, Drums, lower pane → Timbre, double-click a hat's stem: the header shows **Back**, the toolbox and
      the hit's name. Drag across the hit, Wobble, Keep. Esc lets go of the part, a second Esc goes back to the stems,
      where the hit's stem shows its wave.
- [ ] Zoomed on a Pitch hit: a drag inside the box reads semitones; a shape starts a quarter of the window shown.
- [ ] Place a shape on a zoomed hit, then press Esc: the shape goes, the zoom stays.
- [ ] Light schemes: the toolbox in both headers reads clearly.

## Curve words, 22 Dec (docs/DECISIONS.md §218)

- [ ] Right-click a lane point: Hold, Straight, Slow then fast, Curved. Each sets that kind.
- [ ] Scale on a lane part, on a part of the notes, on a Curve modulator part and on a zoomed hit: each readout says
      "Scale N% toward" and where that curve rests.

## One note of a chord, 22 Dec (docs/DECISIONS.md §219)

- [ ] Make a three-note chord, edit Timbre on the notes. Draw just above the middle note: only it gets the curve.
- [ ] Erase across the top note's curve: only its points go; the others keep theirs.
- [ ] Click the bottom note's body (its curve flat): the note is picked. Wobble: only that note gets it.
- [ ] Drag a flat line on a note: it still shapes the line.

## The toolbox on the lane, 22 Dec (docs/DECISIONS.md §220)

Do these in the full editor of a Tessera whose panel is wide enough to show the in-panel editor too.

- [ ] Click a track lane, then its name, then another lane: the toolbox opens on top of the lane and no row moves or
      changes height; **Done** or Esc closes it, and again nothing moves (§253). On a lane scrolled to the pane's top it opens
      under the lane (§268). A lane out of sight, opened with Edit curve on the inspector's Track tab, scrolls into view.
- [ ] Pick a part, click Wobble: the yellow box stays until you Keep. Drag depth, speed, both fades, both edges,
      and the shape itself. Esc drops it.
- [ ] Undo after Keep: the part stays picked, and only points inside it are blue.
- [ ] Scroll the lane half out of the top: the strip stays at the pane's top edge.
- [ ] The same in the in-panel editor: the lane comes up whole when you click it.
- [ ] Curves on notes, a chord: drag sideways starting on a note: a part is picked. Drag up on a note: its line gets a
      point. Click a note: it is picked.
- [ ] Pitch on notes: Wobble starts at 1 semitone and shows on every note before Keep.
- [ ] The same handles on a Curve modulator and a zoomed drum hit.

## Clip automation and curve tools on right-click, 22 Dec (docs/DECISIONS.md §221)

- [ ] Open a clip from the clips panel and press A: the lower lane shows its automation. A again: the note values.
- [ ] A track with a cable in its Track Out IN: Volume and Pan are listed, and the dashed line is at the fader. Draw on
      Volume: the name gets a dot. One undo removes the curve and the dot.
- [ ] Knob icon, then touch a knob on another module: its name joins the list and the editor is back. Open another clip
      of the track: the same name is there, with no dot. Cancel from the banner makes nothing.
- [ ] Draw on the knob in one clip only. Launch that clip: the knob moves. Launch the other: the knob stays put and
      turns by hand.
- [ ] Record dot: the clip plays, recording is on. Move the track's fader, then the mapped knob: both become curves in
      the clip. The dot again stops. On a clip that is only on the timeline the dot is grey and says why.
- [ ] A clip with a curve shows a thin line in its slot, under the name when the slot is narrow.
- [ ] Right-click a track lane, a clip lane, a note while Timbre is edited, the lower Timbre lane, a Curve modulator
      and a zoomed drum hit: the same shapes, Adjust ▸ and Point type ▸. Wobble lands on the bar, the note or the whole
      drawing, with handles. The next drag does what it always does.
- [ ] Right-click one note of a chord, Wobble: only that note.
- [ ] In-panel editor, short: the lane's name is the picker and lists the same. Maximize the notes: the bar shows.

## One style of menu, 22 Dec (docs/DECISIONS.md §222)

- [ ] Right-click a clip in a slot, a clip on the timeline, a track, a group, a scene, a marker, a note, empty grid, a
      lane, a point, a device and a mixer strip: the same look, icons lined up, a divider between groups, no two
      dividers in a row.
- [ ] Every button with a small arrow in the bars opens its menu right under it.
- [ ] Right-click a clip low in the window and one at the right edge: the menu and its submenus stay inside the window.
      Without moving the mouse, no row is picked and no submenu opens.
- [ ] Down, Down, Right, Left, Enter and Esc work in a menu. The song doesn't react to those keys.
- [ ] Move slowly from a row to its submenu across the rows below it: the submenu stays open.
- [ ] Colours: swatches everywhere, the current one marked. Plaster, Sand and Slate: text and icons are clear.
- [ ] The module's right-click menu in the rack still looks like Rack's.

## Inspector tabs, 22 Dec (docs/DECISIONS.md §223)

- [ ] Click a note: Note. Click empty grid: Clip. Click a clip in a slot and on the timeline: Clip. Click a track's
      name: Track.
- [ ] With Track showing, launch clips, change scene and let next actions run: the tab stays.
- [ ] Click a tab by hand, then edit in the piano roll without changing the selection: it stays.
- [ ] Fold Playback, save the patch, open it again: still folded.
- [ ] Track with sound: drag Volume and Pan, double-click each to reset, click to type. One undo each.
- [ ] Clip tab: Length, Key, Quantize and Next action open their list under the field. Click the name: rename.
- [ ] Note tab: Chance and Repeats switches, the Play list, Every … passes. Several notes: the range and the chart.
- [ ] A short lower pane: the tabs stay on top, the rest scrolls, nothing draws outside.

## Views, keys, Find and icon bars, 22 Dec (docs/DECISIONS.md §224–§227)

- [ ] F2, F6, F3, F4, F5: each shows its view with the blue frame on it; the same key again brings back the exact layout,
      also from a maximized pane. F5 in a song with no sound: a message, nothing else.
- [ ] Rest the mouse over the timeline, press F3, then Q: the notes are quantized. Nudge the mouse a little: the notes
      keep the keys. Move it across the timeline: the timeline has them.
- [ ] F2, arrows, Enter: the outlined clip launches. On an empty slot the track stops. Delete removes the clip, never the
      track. Scenes out of view scroll in.
- [ ] Over the timeline, Enter stops.
- [ ] Zoom one clip in, choose another lane, open another clip, go back: as it was. Save, close, open: still.
- [ ] F, Ctrl+[, Page Down, Home: the view glides. Click a note during a glide: that note is picked.
- [ ] Ctrl+P, type part of a clip, a track, a command, a device, a lane: Enter opens it in the right place. In the
      in-panel editor too, with the mouse over it.
- [ ] ? at 1600x1000 and on a wide screen: every group shows at once, the text is easy to read, nothing overlaps or is
      cut. In the in-panel editor and a small window: the wheel and arrows scroll it. Esc, ? or a click closes it; Ctrl+P
      opens Find from it (§249).
- [ ] Every icon in the top bar, the lower pane's bar, the folded bars and the row under the tracks has a tooltip.
- [ ] Narrow the window to 760 px: nothing in the top bar overlaps. Plaster: every icon is clear.
- [ ] An audio track's **Add automation lane ▸**: Volume and Pan add their lane; the knob waits for a touch only when
      clicked.

## Notes or curves, 22 Dec (docs/DECISIONS.md §228)

- [ ] N over the notes: they fade to pale boxes with no names, and each shows a line over its whole length, also on Pitch
      with nothing drawn. N again, the note blocks or Esc: the notes are back. The switch doesn't move.
- [ ] Try to drag a note in curve mode: it never moves. Press the pencil, draw a curve, press N: the note tool from
      before is on, not the pencil.
- [ ] Verse chords, N, click one note of a chord: the others fade. Wobble, drag Depth, then click the next note of the
      chord: the wobble is kept and that note is picked. Wobble again: its own handles; the first doesn't change.
- [ ] Then click a note in another chord and Wobble: it lands on that note, not on the part from before.
- [ ] While the handles show, drag from another note: the shape moves, nothing is picked.
- [ ] Drag the speed chip up, then to the right: both raise it.
- [ ] A drum clip and an audio clip have no switch, and N does nothing there.
- [ ] 760 px wide, the in-panel editor and Plaster: the switch shows, and lines and notes read clearly.

## The box around a part, 22 Dec (docs/DECISIONS.md §229)

- [ ] On a track lane, a clip lane, a Curve modulator and a zoomed drum hit: drag across the curve. The box hugs the
      curve. Top, bottom, both sides, all corners, Ctrl + a top corner and the inside each do what the manual says, and
      each is one undo step. Esc during a drag puts the curve and the box back.
- [ ] Move a part away: the curve runs on flat from where it was, with no piece left behind. Move it six times: points
      never pile up at its edges.
- [ ] Shift+drag over three points of a lane: the same box, and only those points change.
- [ ] A flat part: dragging its top lifts it.
- [ ] Drag one point inside the box: only that point moves.
- [ ] Notes, one note picked: the box stretches its curve and stops at the note's ends. Several notes: Scale and a drag
      inside change them all, and the points stay in time.
- [ ] Wobble over a chord: one box no taller than its notes. The depth chip changes every note.
- [ ] Zoom so the box touches the top of the pane: the chips go below it. On a low lane they go beside it. The fade dots
      are never cut off.
- [ ] Click one note, Wobble, Keep: the blue box is there. Drag its top: the wobble grows both ways and stays centred on
      the note. Click a longer note, Wobble: it covers that whole note.
- [ ] A note curve set to −5 to 5 V, shown in the lower lane: 5 V, 0 V and −5 V at the left, a line at 0 V, the colour
      above it for positive parts and below it for negative ones. The same in the in-panel editor (no room for 0 V).
      Save, reopen the patch, press N: the curve in the lane opens, not Pitch.

## Live shapes, points and tied pitch lines, 22 Dec (docs/DECISIONS.md §231)

- [ ] Play a clip, put Wobble on a lane, on one note of a chord, and on a Curve modulator: each is heard before Keep.
      Drag the depth: the sound follows. Discard: it stops. Keep: it goes on, not twice as strong. Save the
      patch with a shape not kept: the saved file has no shape.
- [ ] Keep a wobble: one point on each peak and dip. Rest on the line between two: one hollow handle; drag it.
- [ ] A lane and a note curve at 0 to 10 V with points at 0 V and 3 V: pick −5 to 5 V. The volts read the same.
- [ ] Notes view: a note with a curve has a line over its whole length, and its name can still be read.
- [ ] Draw or Line across a note, letting go a few pixels before its end: the curve holds to the end, with no drop.
- [ ] Two tied notes with a glide: one line over both. **N**: the same line, with points. Press **N** again without a
      change: the glide's handles are back. Wobble the second note, Keep: still one line, still tied, one attack.
- [ ] On those notes in the notes view, drag the dot on the joint wide, then narrow: the line follows, no jump.
- [ ] Notes with a pitch curve, a glide and a Timbre curve: edit Timbre. The pitch shows thin and grey behind it, and
      nothing on it can be grabbed. Switch to Pitch, then to the notes view: it is back at full strength.
- [ ] In-panel editor, notes, an audio clip and the mixer maximized: the header's tools reach the maximize button with no
      empty room, and play, stop, record, loop and Full editor stand in line in the thin bar above.
- [ ] In-panel editor, right after opening the patch, without clicking: rest the mouse on it and press F3, F4, F5, F2, F6.
      Each shows its view, and Rack's CPU meters and zoom don't change. Move the mouse off it: F3 shows the meters.
- [ ] Lower lane's bar: double-click a note curve's name and type a new one; right-click it for its menu. Velocity and the
      other built-in values have neither.
- [ ] Set a Wobble's depth, speed and both fades, then place another on a part twice as long, on the same lane: same
      depth and fades, twice the cycles. A Wobble on notes is untouched by it, and remembers its own. Restart Rack: still so. Jitter and the others keep their own settings.
- [ ] Hold Ctrl while dragging each chip, dot and side of a shape, on a lane, on notes and in the Curve modulator: it moves
      a tenth as far, and Speed shows tenths. Let go of Ctrl, then of the mouse: the value stays. No note gets selected.
- [ ] Double-click to add a point, and again on the point to delete it: on the notes (above a line, inside a box, one
      note of a chord, on Pitch), on a track lane, a clip lane, the Curve modulator and a hit's curve. Then a Draw click.
- [ ] Points on every curve: with the mouse away the curve is one clean line with small beads; near the mouse they open into
      rings, the one under it is filled, picked ones are in the accent colour. Crowded points don't cover each other.
- [ ] While a curve is edited on the notes, click **Velocity** in the lower lane's bar: the notes are back and the curve is
      gone. Click **Timbre**: its curve is edited on the notes again.
- [ ] Drums, nothing selected: drag a velocity stem, then a faded one of another lane (its lane comes forward). Click a lane
      without hits: every stem can still be dragged. Select two hits: only they change.
- [ ] Jitter: click the dice a few times. The movement changes, its depth and speed don't, and Keep keeps the one shown.
- [ ] Fade on a part with points, on a kept Wobble and on a live one (which is kept first), on a lane, on notes, on Pitch and
      in the Curve modulator: it starts and ends at rest, the dots set the lengths, one undo step.
- [ ] N, drag a box over a part of one chord note, click Jitter: only that note moves. Drag a box over the next note while the
      jitter is live: it is kept, and the next shape goes there. A tall box takes the chord; one between rows picks nothing.
- [ ] Click a curve's line: a point, on a flat line, in the middle of a segment, inside a box and between two close points; on
      the notes (Pitch and Timbre), a lane, a Curve modulator and a zoomed hit. Each is one undo step.
- [ ] Ramp on a lane at 0 V: click the flip button beside Depth: it starts high and falls to the line; Keep keeps that. The next
      Ramp falls too. The same with Steps, and on notes.
- [ ] Drag the height grip of Curve 2 on the notes: Curve 1, Timbre and other tracks keep theirs. Save, reopen: still there.
- [ ] Wobble and Jitter on a 0 to 10 V lane: on a line at 5 V they go above and below it, on a line at 0 V only up, at 10 V only
      down, and across a ramp from 0 V nothing is cut flat. The same on Timbre.
- [ ] Hover a note with a low Timbre curve: the box fits the curve, and dragging its grip makes the curve's top follow the
      mouse. A curve of −5 to 5 V that only dips has the grip below. With Draw: the whole range, with its values.
- [ ] While a shape shows its handles (lane, notes, drum hit, Curve modulator): Enter keeps it and playback goes on, Ctrl+Z
      drops it and changes nothing else, a second Ctrl+Z undoes the step before.
- [ ] With one note picked, draw on another note: that one gets picked and drawn. Erase the same way. A stroke that starts on
      the picked note and passes over others still changes only the picked one.
- [ ] Make a Timbre curve on the highest visible note very tall: its grip stays at the top of the pane.
- [ ] Drag the divider above the lower lane with Velocity, Timbre and clip automation shown: it follows the mouse, also where the
      bar comes and goes. Double-click: the default. Save, reopen: the same height. The same in the panel editor.
- [ ] Drums, lower lane on Pitch: double-click a stem of the bottom lane's hit. The lane grows smoothly and that hit's row is
      still in view. Esc: the height and the rows are back. Resize it, leave, open another hit: the same height.
- [ ] Clip automation: click its curve. The toolbox shows above the lane's bar, the note tools stay at the top, and nothing
      under the mouse moves.
- [ ] Lower lane on Timbre: a press on the lane brings the toolbox down, one on the notes takes it back up. In the lane:
      Draw, Line, Erase, drag to pick a part, Wobble with its chips, Enter, Ctrl+Z, a click on the line. On a chord, every note
      changes; with one note picked, only that one. The notes above show the same at every moment.
- [ ] On a track lane, a clip lane, Timbre on the notes and in the lower lane, a Curve modulator and a zoomed drum hit: click a point,
      hold the mouse over Hold: only the line after it lights up. Click: only that line holds. Shift+click the next point,
      Curved: only the line between them. Drag a part, Shift+click a point in it: that one goes out, the rest stay lit.
      Esc lets go. With nothing picked, the whole curve lights up.
- [ ] The same on one note of a chord: the other notes never change.
- [ ] Open a clip, press N (curves), then open another clip: it shows its notes, and Draw draws notes. Go back to the
      first clip: its curves are up again. Reload the patch: both open on their notes.

## Device blocks, 23 Dec (docs/DECISIONS.md §240)
- [ ] Every device type in one chain: the pictures, boxes and captions fit their block. Drag each setting to its longest
      value: no box or neighbour moves.
- [ ] Title row: power switches it off and on, the wave button shows and hides its modulators, ⋯ and a right-click open the
      same menu, whose Delete shows an Undo in the message. Undo there does nothing once something else was changed.
- [ ] Double-click a title: it folds to the title row, and again opens it. Save, reopen: still folded.
- [ ] Drag a title across the chain: a line shows where it lands; Ctrl+drag copies. Move left and right in the menu.
- [ ] Click a modulator in the song's, the track's and a device's own list: its settings open beside it, in columns, and
      the strip scrolls to them. Steps shows its bars. One that moves four settings: the wheel scrolls its list.
- [ ] Map an LFO: the settings it can reach light up, also steps of the Pattern grid; Esc ends it.
- [ ] Arpeggiator on Pattern with chords of 3, 5 and 8 notes: the strip grows a little, all rows show. Playing a bigger chord
      live doesn't change its height.
- [ ] Playheads: tabs, frame and "Melody only", the dashed slot. A playhead's own device folds, opens and deletes.
- [ ] The panel editor, a narrow and a low pane: nothing overlaps, the row scrolls sideways, words give way to icons
      together.
- [ ] Bind an Auto Out to a track with a note curve on AUTO 1, stop, and open the full editor over it on a clip with
      Playheads: no coloured dots on the notes (§241).
- [ ] Narrow slots at the usual height: notes under the name for a short and a long name, with automation, with playheads,
      with its own devices and a next action; an audio clip's waveform. Names along a row are on one line (§242).
- [ ] In-panel editor, devices open: drag the pane divider down slowly. The lower lane goes, then the ruler's extra rows,
      then the notes, and the devices sit in the middle of what is left. No large empty area at any height; the rows come
      back in reverse, and a playhead's segment and the loop can be dragged again once their row shows (§243).
- [ ] Two notes with a Motion, clip on the TRACK side: switch to CLIP, then TRACK. Motion says "2 notes" on both sides and
      they move; one undo per switch. Delete the clip's own devices: still "2 notes" (§244).
- [ ] A modulator's settings: the row of what it moves has a ⋯ with Remove modulation; Ctrl+Z brings it back (§244).
- [ ] A step of two points on a flat curve, in a lane, a Curve modulator, a drum hit and a note: box it and drag it along
      the line. The lines stretch, no points are added, and it stops at the next point. Drag it back: the point it met
      stays where it is (§245).
- [ ] The same curve, nothing picked, click Hold: each step is one square point, it sounds the same, and dragging the point
      moves the step. The Hold button is lit; pick a Straight point and that one lights (§245).
- [ ] An empty lane and a note with no curve: click Hold, then click a few times. The points are square and make steps
      (§245).
- [ ] Motion with Pitch −2: In key on, the moved note says "−2 key steps"; off, "−2 st". A short note shows the number alone,
      and the marker at the edge fits its text (§246).
- [ ] A track with no lanes, parts or sends shows a small curve before its name; the names line up. Click it, add a lane:
      the lane opens, the arrow comes, and **+ Add automation** stands under the lane. Fold the track and click **Edit
      curve** on the inspector's Track tab: the lane opens with its toolbox. Delete the lane: the curve is back (§248).

## Loading without a window, 22 Dec (issue 25)

Rack as a plugin loads the patch before it has a window. `Rack -h` does the same, so this needs no DAW.

- [ ] Before each release: from Rack's folder, run `./Rack -h -u <a test user folder with the new build> <patch>` on a
      patch with a Roll, a Track Out, a Drum Out and an Auto Out. It prints "Press enter to exit" and does not crash.
- [ ] In a DAW: a project with a Roll, saved, closed and opened again. Rack loads, and its window opens.

## Level sliders and file names, 30 Dec (docs/DECISIONS.md §262, §263)

- [ ] Open a drum track with inputs in the track headers: drag an input's short slider slowly past 0 dB. It catches for
      about a pixel, and -1 dB can be set. Shift: finer, with no long hold at 0 dB. The same on a mixer fader, a send
      row and the inspector's Volume.
- [ ] Windows: drop `Slöer.wav`, `.flac` and `.mp3` from a folder called `Zoë`. Save the project there, record a take,
      export MIDI, a DAWproject and audio there, and import a clip file and a MIDI file from there.

## Picking a part of a crowded curve, 31 Dec (docs/DECISIONS.md §264)

- [ ] A lane with a fast wobble kept as points, zoomed out until the points touch. With Select, drag sideways starting on
      the curve: a part is picked and no point moves. Drag up from the curve: one point moves. Click: one point is picked,
      and now drags every way. Inside a picked part, a sideways drag moves the box.
- [ ] The same on a curve on a note and on a Curve modulator. With Draw, a stroke can start on the crowd.

## Where "+ Add automation" stands, 31 Dec (docs/DECISIONS.md §265)

- [ ] Open a track with lanes, two inputs and a send: **+ Add automation** is right under the last lane, above the inputs.
      Add an empty lane: it appears just above the row. Open a track with a send and no lanes: the row comes first.

## The device strip's new look, 31 Dec (docs/DECISIONS.md §266)

- [ ] A track with one of each device: every picture stands over a row of cells as wide as it. Hover each cell: its name and
      value. Drag, scroll, click and double-click a wide cell, a square one and a switch.
- [ ] Click a device's wave button: its modulators open at its left end and the title moves with the device's own part. Pick
      a modulator, change each setting, click it again: its settings close and the list stays. The wave closes it all.
- [ ] Click **Map**, then two settings, one of which another modulator moves already: both appear under **Moves**. Drag a
      row there. Esc ends mapping and leaves the settings open; Esc again closes them.
- [ ] TRACK and SONG folded with one, two and three modulators: icons, icons, a number. A Macro's icon drags up and down.
- [ ] The seed button on Random, a Pattern line and a Random modulator: New each pass, Fixed, Randomize, Set seed.
- [ ] An LFO's polarity cell: the menu says **Polarity**, **Bipolar**, **Unipolar**.
- [ ] An Arpeggiator on Pattern with a chord of six notes: six note rows. Drag the icon of a value row; click it for a panel.
      Do the same on a Pattern never edited: the line is written and the row changes.
- [ ] A playhead with its own devices: one unbroken frame around them. Without: a slim dashed slot.
- [ ] Drag the pane low: the pictures get lower, and nothing is cut. At 3430×1356 and in a light scheme it reads the same.
- [ ] A track with five modulators, a Macro fourth: turn the wheel down the open list without moving the mouse. It scrolls
      to the end and the Macro keeps its value. Stop a moment and turn again over the Macro: its value changes.

## One icon size and the maximize button, 31 Dec (docs/DECISIONS.md §267)

- [ ] The top bar's icons look equally big. Undo and redo turn faint when there is nothing to undo.
- [ ] Maximize in the top bar: the song fills the editor and the button changes to restore; click it again and both panes come
      back. The same with the notes maximized. No button covers the ruler's numbers, in the in-panel editor either.

## Note curves' cost and tied notes that move, 31 Dec (docs/DECISIONS.md §269, §270)

- [ ] A chord clip with a recorded note curve on Auto Out: the module still follows it smoothly. Play with Rack's CPU meters on: Roll
      costs about the same with the curve as without it.
- [ ] Three tied notes with glides, with the pitch curve edited once so the glides are points. Drag the middle note up and down, also
      with the arrow keys and past the pitch of the others: the line stays whole at both joints, during the drag too. Undo restores it.

## Zoom to fit in a short pane, 31 Dec (docs/DECISIONS.md §271)

- [ ] In-panel editor, a clip with chords over two or three octaves: F shows the lowest and the highest note. The same with Fold to
      scale on, with a few notes selected, and with the notes maximized.
- [ ] Open the full editor and press F: rows are taller there. Close it and press F in the in-panel editor: every note shows again.

## Notes in their clip's colour, and a tied line pasted while playing, 1 Jan (docs/DECISIONS.md §272, §273)

- [ ] Give a clip its own colour: its notes, their curves and stems, the lit keys, the clip chip and the panel's display all take it.
      Set it back to Track colour and they follow the track. A drum lane with its own colour keeps it.
- [ ] Play a clip with held chords and a tied melody. Cut the melody, make a new clip over it on the same track and paste, without
      stopping: the melody is heard from its next note, and the chords keep all their notes.
