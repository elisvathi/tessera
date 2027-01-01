# Design decisions

Short records of choices that differ from, or add detail to, DESIGN.md. Newest last.

## 1. Transport state lives in module params, not in `Song`

Tempo, loop on/off (and later play mode) are Rack params on the Tessera module. `Song` holds musical
content only (tracks, clips, loop region, time signature, swing).

Why: params get Rack's undo, saving, MIDI mapping and CV mapping for free. That matters in a modular
patch, where people want to drive tempo from other modules. The editor's BPM field and loop strip will
set the same params.

Impact: MIDI export reads the tempo from the module, not from `Song`.

## 2. Output bus: stable slots and a track tag on each frame

DESIGN.md §6 sketches a `trackId -> slot` table that is swapped atomically. Instead:

- Each track gets a bus slot when it is created and keeps it for its whole life (`BusSlots`). Reordering
  tracks never moves a slot.
- Every `TrackFrame` carries the `trackId` that wrote it. A reader only uses a frame whose `trackId`
  matches its binding (`OutputBus::read`).

Why: no table to swap, no table lifetime to manage, and no window in which a reader can pick up the
wrong track. If a slot is freed and reused by a new track, old readers see a mismatch and stay silent.

## 3. Each buffer records which sample it holds

`OutputBus` stores, for each of its two buffers, the sample number last written into it. A reader at
sample n uses buffer (n − 1) & 1 only if that buffer holds exactly sample n − 1.

Why: comparing against a single "latest sample" counter would hand a reader a stale frame right after
Tessera comes back from bypass. This check also covers bypass, removal and stalls in one rule.

## 4. Bus lifetime: `AudioHandoff`

Output modules hold the source's bus through a `shared_ptr` on the UI thread and give `process()` a raw
pointer. When the binding changes, the old bus is kept alive until `process()` reports a later sample.
So a Tessera can be deleted at any moment without a reader touching freed memory.

## 5. Panels are drawn in code from `Theme`

Panels are NanoVG drawings driven by `ui/Theme.hpp` (cached in a `FramebufferWidget`), not SVG files.
`PanelBuilder` places a control and its label in one call, so labels can't drift from their jacks.
Panels use Rack's dark jacks and screws until the light theme exists.

## 6. Timing rule shared by notes and transport events

An event at tick t belongs to the sample whose window `[start, end)` contains t. Note-ons, note-offs,
bar/beat triggers and clock edges all follow this rule, so they line up to the sample. The tests use
93.75 BPM at 48 kHz (exactly 1/32 tick per sample) to check exact sample numbers.

## 7. Note IDs are saved, at the end of the compact note array

DESIGN.md §17 gives notes as `[start, length, pitch, vel, relVel, micro, flags]`. We append the note ID:
`[start, length, pitch, vel, relVel, micro, flags, id, {extras}?]`.

Why: Rack's own undo steps (rename, preset load, Initialize) restore the module from JSON. If IDs were
regenerated on load, any Tessera edit further back in the undo history would point at notes that no longer
exist. Saving IDs costs a few bytes per note and keeps every undo step valid.

## 8. Pasted output modules follow the pasted Tessera

Rack gives pasted modules new IDs but does not rewrite module data, so a pasted Track Out still names the
original Tessera. Tessera saves its own ID as `savedId`. When a Tessera is added with a different ID, it is
a copy, and it records "old ID → new ID" for the current UI frame (`PasteRemaps`). An output module added
from JSON in the same frame follows the copy. One paste adds all its modules in one frame; a Track Out
pasted on its own finds no record and keeps following the original.

## 9. Snapshot swaps keep sounding notes

DESIGN.md §7 asks that snapshot swaps release all gates. Instead, each track's voices carry over to the new
snapshot by `TrackId`. Voices store their own end tick, so no note can hang. Gates are still released when a
track is muted, silenced by a solo, deleted, or loses voices to a lower polyphony.

Why: edits happen while playing. Cutting every note on every edit would make live editing sound broken.

Snapshots share unchanged tracks (`shared_ptr<const TrackPlayback>`), so an edit rebuilds only the tracks it
touched. Old snapshots are freed on the UI thread once the engine has acknowledged a newer one
(`SnapshotExchange`).

## 10. Tests link jansson from the system

`model/Serialize` uses jansson, the JSON library Rack ships. Tests are a plain native build, so they link a
system copy of jansson (Arch `jansson`, Debian/Ubuntu `libjansson-dev`, Homebrew `jansson`).

## 11. Clip files wait for the launcher

`.tessera-clip` import/export (DESIGN.md §17) needs a clip to right-click, which arrives with the clip
launcher in milestone 6. `clipToJson` / `clipFromJson` already exist for it.

## 12. Keymap conflicts in EDITOR_UX resolved

EDITOR_UX §7 binds a few chords twice. The shortcut table (`ui/interaction/Shortcuts.cpp`) resolves them,
and a unit test fails if any chord ever does two things in the same pane:

- **Alt+Left/Right** was both "nudge fine" and "cycle selection". Alt+arrows now cycle the selection
  (all four directions); fine nudge moves to **Ctrl/Cmd+Alt+Left/Right**, next to
  Ctrl/Cmd+Alt+Up/Down for velocity.
- **Ctrl/Cmd+Shift+T** was both "add drum track" and "transform box". Bindings are now scoped by pane: in
  the arranger it adds a drum track, in the detail editor it toggles the transform box. Scale fold
  (Ctrl/Cmd+Shift+F) and fit-all-tracks (Shift+F) are scoped the same way.
- **Z** is tap = zoom to selection, hold = zoom tool, as the spec intends; the table marks the hold binding.

## 13. Ruler double-click and the zoom rectangle

- EDITOR_UX §3 gives "double-click the ruler" to both *zoom to fit* and *move and play*. The time ruler
  keeps *move and play*; **double-clicking the overview bar** zooms to fit.
- §2 gives Ctrl/Cmd+Alt+drag to rubber-band selection, §3 to zoom-to-rectangle. Selection keeps it (it is
  the editing escape hatch); zoom-to-rectangle is the **zoom tool: hold Z and drag** (Z+click zooms in,
  Z+Alt+click out), as §4.3 also describes.

## 14. The editor overlay draws at Rack's UI scale

"Auto" editor size means 100% of Rack's own UI scale (menus and the overlay match). The Tessera context
menu offers 75–200%. The setting is saved per Tessera in the patch.

## 15. An editor inside the panel, as well as the overlay

DESIGN.md §6 has a compact panel plus a full-window overlay. Tessera's panel can also be **widened** (drag
its right edge, or pick 48 / 80 / 120 HP from the menu) to show a compact editor beside the controls: the
arranger above the selected track's piano roll, like the overlay. A strip on top switches between
**Arranger**, **Both** and **Piano roll**, since the 380 px panel often suits one pane at a time. The overlay
stays for big work and opens from the strip's "Full editor" button.

- Both surfaces lay their panes out with the same `PaneStack` (splitter, maximize, Tab / Shift+Tab). The
  panel starts from compact defaults: narrower track headers and 32 px track rows.

- Both surfaces run the same views and editing code through `EditorHost`; only layout differs. Edits
  in one show up in the other at once. Each keeps its own zoom and scroll (`ViewState`); the selected
  track and follow mode are shared.
- Rack modules are always 380 px tall at 100% zoom, so the panel editor is compact; zooming the rack in
  is how you give it more room.
- Rack sends keys to whatever the mouse is over. While the mouse is on the panel editor, its shortcuts win
  over Rack's module shortcuts (Delete never deletes the module); keys it doesn't use still reach Rack. It
  takes the mouse wheel too, so the rack scrolls only when the pointer is elsewhere.
- Widening pushes neighbouring modules aside like a Rack module drag. The width change and the neighbour
  moves are one undo step. The width is saved under `ui.panelHp`.
- The panel editor draws on Rack's self-lit layer, so it stays readable when room brightness is lowered.

## 16. Piano roll editing details (milestone 4)

- **Selection is shared** by the overlay and the panel editor and lives in `EditorState` (not saved). Every
  edit records the selection before and after, and undo/redo restore it (EDITOR_UX §2).
- **A press on a note starts the move at once**; releasing without moving counts as a click (select just
  that note, or Ctrl/Cmd-toggle it). `ClickOrDrag` in `NoteGrid.cpp` does this for any gesture.
- **Draw tool clicks place notes on the grid line at or before the pointer**, not the nearest one, so a
  note never appears to the right of where you clicked.
- **Velocity line drawing** lives in the velocity lane (Alt+drag ramps, Shift+drag freehand). In the grid,
  the Velocity tool drags velocity up and down; EDITOR_UX §4.3's Shift+drag line there would be ambiguous
  (grid height is pitch, not velocity).
- **Slice, Shift+click** offers 2/3/4/6/8 equal parts from a small menu instead of a typed prompt.
- **Zoom to fit/selection** never zooms tighter than one bar and one octave.
- **Tap keys vs hold keys:** a key release only counts when that key's own press started the hold, so
  releasing Z after Ctrl+Z never triggers "zoom to selection".
- **Cursors** use the operating system's standard shapes (crosshair for drawing, I-beam for slicing,
  "not allowed" for erasing). Custom pencil/eraser/scissors cursors are part of the polish milestone.
- **Audition** goes through a lock-free queue to the engine and plays on the track's own voices, even while
  stopped. New and moved notes play for 0.25 s when the speaker toggle (Alt+A) is on; keyboard clicks always
  play while held.

## 17. Track management details (milestone 5)

- **Folding a group is a view setting** (`ViewState::foldedGroups`), not song data: folding never lands in
  undo, and the panel and overlay fold independently. The `collapsed` field left `TrackGroup`.
- **One layout command** (`ChangeTrackLayout`) covers reordering, grouping, ungrouping and moving tracks into
  or out of groups. It stores the track order and groups before and after (at most 64 IDs each).
- **Groups don't nest.** Dragging a group moves its tracks as a block; dropped inside another group, it lands
  just before it. A group's tracks always follow the track order.
- **Deleting a track** removes the clips only it uses; clips shared with other tracks stay. Undo restores the
  track with its ID, clips and group position, so output modules find it again. An emptied group stays
  (delete it with Ungroup).
- **Duplicating a track** copies its clips as independent clips (new IDs).
- **A song always keeps one track**, and holds at most 64.
- **Delete and Ctrl/Cmd+D act on tracks** while the arranger has focus. When arranger clips arrive (milestone
  7), they act on selected clips first.
- **Mute, solo, colour and voices apply to every selected track** when the clicked track is selected.

## 18. Clip launcher details (milestone 6)

- **Launch quantize follows the song position** (the bar numbers you see), not the time since play was
  pressed. Clips have their own setting that overrides the song's ("Song setting" by default).
- **Launching while stopped** starts the clip at once and starts the transport. Pressing play again later
  resumes whatever clips were playing.
- **Launching an empty slot stops the track**, also as part of a scene. A scene launch that starts no clip
  doesn't start the transport.
- **Pending launches happen at once when the transport stops or resets**, so a queued clip is never lost.
- **A scene's tempo** takes effect on the same quantize line as its clips and moves the BPM knob.
- **Switching clips releases the old clip's notes at the switch.** A clip that doesn't loop stops at its end.
- **The engine follows the playing clip by its ID**, so inserting a scene above it or dragging it to another
  slot never changes what plays. When the clip is deleted, the track stops.
- **Which clip each track plays is saved with the patch** (`"launcher": [[trackId, slot], ...]`). Patches from
  before the launcher play each track's first clip, as they did.
- ~~The top pane shows the launcher or the arranger~~ (replaced by §42: the clips and the timeline are always
  shown together). What *plays* is the play mode (§19), a separate choice.
- **The piano roll shows the selected clip** when it is on the selected track; otherwise the clip the
  launcher plays on that track, otherwise its first clip.
- **Delete and Ctrl/Cmd+D in the launcher** act on the last clicked clip; after clicking a track header they
  act on tracks, as in the arranger. Duplicate copies the clip into the slot below, inserting a scene when that
  slot is taken.
- **Dragging a clip onto a taken slot replaces that clip.** Alt or Ctrl/Cmd while dragging copies.
- **A folded group shows as one launcher column.** Its triangles launch every clip of the group in that scene
  and stop the group's other tracks.
- **The panel's scene controls** (PREV, NEXT, LAUNCH, STOP ALL) and the SCENE / LAUNCH inputs act on the
  "selected scene", which is also shown on the display and outlined in the editor's scene column. The SCENE
  input picks 0.1 V per scene, or one semitone per scene (menu).
- **"Record arrangement from launcher"** arrived with milestone 7 (§19).

## 19. Arranger details (milestone 7)

- **Play mode is a Rack param** (`MODE_PARAM`, the panel's ARRANGE switch and the transport's play-mode
  button), like tempo and loop. Launcher mode: tracks play launched clips and the arrangement is silent.
  Arranger mode: tracks play the timeline.
- **In Arranger mode the launcher takes tracks over.** Launching a clip, or stopping a track, takes
  that track off the arrangement until "Back to arrangement" (transport, or the arranger's corner). Its lane is
  dimmed meanwhile. Switching to Arranger mode brings every track back. "Stop all" only stops launched clips;
  tracks playing the arrangement carry on. DESIGN.md §7's per-track "launcher overrides arranger" option is
  not built: the override is always on.
- **How an instance plays** (`model/Arrangement`): it starts at `offset` in the clip, plays to the end of the
  clip's loop (or the clip's end when it doesn't loop), then repeats the loop until the instance ends. Notes are
  cut at loop seams and at the instance end. `stretch` scales time; transpose and velocity scale apply per
  instance. The engine, the drawing, glue and (later) MIDI export all use this one function.
- **Arrangement notes never sound past the song loop end** while looping, and seeking cuts sounding notes. A
  note that started before the playhead was moved there doesn't start mid-way (no note chasing).
- **Overlaps:** a moved, resized, pasted or recorded clip wins; clips under it are trimmed, removed, or split
  around it. Deleting the last use of a clip removes the clip from the pool (undo brings it back).
- **Linked by default:** Ctrl/Cmd+drag and Ctrl/Cmd+D make linked instances (same clip). Ctrl/Cmd+Alt+drag
  makes independent copies. Ctrl/Cmd+drag on an unselected clip copies only that clip.
- **Alt on a clip** follows EDITOR_UX §6.3, not the generic §2 rule: Alt+drag the body slips the content,
  Alt+drag the right edge time-stretches. Velocity scale is the header strip (drag up and down); a sideways
  drag there moves the clip. Rows shorter than 36 px have no header strip.
- **Magnetic snap:** clip edges, markers, the loop edges and the playhead pull within 8 px, before the grid.
  Alt turns all snapping off (except while stretching, where Alt is the gesture itself).
- **Delete, Ctrl/Cmd+D and Ctrl/Cmd+A act on clips** after a click in the lanes and on tracks after a click in
  the headers.
- **Right-click on a clip always opens the menu**, in every tool (the piano roll's Draw tool deletes on right-
  click instead).
- **Glue** bakes loops, offset, stretch, transpose and velocity scale into a new looping clip covering the glued
  span. **Make unique** gives each selected instance whose clip is used elsewhere its own copy.
- **Clips go from the launcher to the arranger** with "Place in arrangement at playhead" (launcher clip menu)
  or "Place launcher clip" (lane menu), because the launcher and arranger share the top pane and are not on
  screen together for a drag.
- **Record to arrangement** (launcher toolbar) writes what the launcher plays onto the timeline as one undo
  step when it is switched off or the transport stops. The engine reports each clip start and stop with its
  song position and clip phase; when the song loop wraps, the next pass is recorded over the previous one.
- **The transport bar collapses** on narrow windows: the instance name goes first, then the key placeholder,
  then undo and redo (Ctrl/Cmd+Z still works).
- Not in this milestone: the range tool, ripple mode and automation lanes (milestone 11), arm/monitor in the
  headers (milestone 10).

## 20. Drum tracks (milestone 8)

- **A lane is a note number.** A drum clip is an ordinary clip; each lane plays the notes of its pitch. The
  piano roll edits the same notes (G switches between the step grid and the piano roll). Drum tracks ignore
  the track transpose, so notes never move onto another lane.
- **Lane output:** a 1 ms trigger, or a gate of a fixed length in ms (the lane's "Output length"). A lane hit
  again while its output is high drops low for the 1 ms retrigger gap first. The note's length doesn't matter.
- **Outputs:** each lane has an output number (1-16). Drum Out has jacks for outputs 1-8 and poly TRIGS / VEL
  for all 16. Lanes sharing an output merge. On a Track Out, a drum track gives one channel per output with the
  lane's note as V/OCT.
- **Choke groups 1-8:** a hit cuts every other lane of its group at once (hats share group 1 in the kits).
- **Polymeter:** a lane's "Steps" sets its own loop length (in steps of its rate). Its pattern lives in the first
  steps of the clip loop and repeats on its own, across clip loops, in the launcher and the arranger alike. The
  step grid shows the repeats faded. "Follow the clip" goes back to the clip's loop.
- **Rate** is per lane (1/4 to 1/32, triplets too); a lane with its own loop keeps its step count when the rate
  changes.
- **Step grid gestures:** click or drag across steps paints them on (or off, when the first step was on), one
  undo step per drag; Alt+drag a step changes its velocity (Shift: fine); a click on a lane name plays it.
  New steps use the last velocity set.
- **Pattern tools** (lane menu): Euclidean (hits over the lane's steps; the first step always hits), rotate,
  reverse, fill every N, randomize (25/50/75% of steps), clear, copy and paste. Each is one undo step on the
  shown clip.
- **Kits:** new drum tracks get "Standard 8"; the Kit button loads "Standard 8" or "16 GM-ish" (lanes only;
  notes stay, so lanes with the same notes pick them up again).
- **Not yet:** the step menu's note operators (chance, repeats, occurrence…), per-lane swing and Alt+wheel
  repeats arrive with the note operators (milestone 12). The per-lane free-time grid editor (piano roll with lane
  rows) arrives with the row folding of scale fold (milestone 9); until then G opens the full piano roll.
  *(Done in milestone 9: fold in the piano roll of a drum track shows one row per lane, named.)*
- **Glue** on drum tracks bakes lanes with their own loop as they play, but the glued clip's lanes then loop
  inside it again; avoid gluing polymetric lanes until this is reworked.

## 21. Bug fixes after milestone 8

- **Auto voices (replaces "output channel count = track polyphony" in DESIGN.md §6):** a track's Voices setting
  is "Auto" by default. Auto sends as many poly channels as the track's clips ever play at once (unmuted notes
  inside the loop, at least 1), so a part with 3-note chords sends 3 channels, not 8. A fixed count (1-16) is
  still available in the Voices menu. Schema 2 turns tracks saved with the old default of 8 into Auto.
- **Keys reach the editor first:** Rack 2.6 runs some shortcuts before any widget's hover key handler (the
  scene pans the rack with the arrow keys; a module panel deletes or clones itself with Delete or Ctrl+D). The
  full editor therefore takes the keyboard as Rack's "selected widget" while it is open, and the panel editor
  does so while the mouse is over it (§232). Text fields keep the keys while typing.
- **Grid lines follow the snap:** with a fixed snap (1/8, 1/8T…), grid lines are drawn at that step, unless
  they would be closer than 4 px; then the zoom picks them as before.
- **Ctrl/Cmd+drag from empty space selects (replaces "Ctrl/Cmd+Alt+drag selects" in EDITOR_UX §2):** with any
  tool, in the piano roll and the arranger. Ctrl/Cmd+drag that starts on a note or clip still copies it, and
  Ctrl/Cmd+Alt+drag still selects from anywhere, except on an arranger clip (§41). A selection box replaces the selection; Shift+drag adds to it.
- **Erase button with a selection** deletes the selection and keeps the current tool; without one it picks
  the Erase tool. The arranger has the same tool buttons as the piano roll (Pointer, Draw, Erase, Slice, Mute).
- **Which clip the piano roll opens** for a track: the selected clip, else the launcher's playing clip, else
  (while the arranger shows) the timeline clip under the playhead or the earliest one, else the first launcher
  clip. Selecting a track scrolls the launcher and arranger to it.
- **Drum Out velocity per lane:** each of the 8 lane jacks has a velocity jack beside it ("V1"-"V8", 0-10 V, held
  from one hit to the next). The panel stays 10 HP so existing patches don't overlap, and the new jacks take the
  last output IDs so saved cables stay on their jacks. Lanes on outputs 9-16 (custom lanes added past 8) reach
  only the poly TRIGS and VEL jacks. Each lane row in the step grid shows its output ("→3", "→12 poly"); the
  lane menu's Output changes it.

## 22. Scales (milestone 9)

- **No key by default.** A new song's key is "Chromatic", shown as "No key": nothing is tinted, snapped or
  folded until a key is chosen in the transport (song key) or the piano roll (the clip's key). Before schema 3
  every song saved "C major" without anyone choosing it, so schema 3 drops that saved key.
- **Song key and clip key:** one key picker (Trello, 13 Oct): a Song | This clip switch (the transport's key
  button has Song only), the 12 roots, the scales, a one-octave keyboard of the key. Clicks preview in the piano
  roll; Enter or closing the picker applies, as one undo step; Esc cancels. "Notes: Move with the key" (same
  degrees, the root moves the short way round) or "Keep pitches" is a remembered editor setting, not a question
  per change. Drum clips never move.
- **Scale tools are editor settings** (saved with the editor, not undoable): Highlight (on by default), Snap and
  Fold, as three toggles beside the key button. They do nothing without a key, and nothing on drum tracks except
  Fold.
- **Highlight:** key rows are light, other rows darker, root rows tinted with a line under them; the keyboard
  dims keys outside the key and marks each root. Notes outside the key get an amber corner.
- **Snap:** Draw and Paint place notes on the nearest key note (ties go down); dragging notes moves them by key
  steps, each note on its own, so chords stay in key; Up/Down step through the key; the transform box's pitch
  handles land notes on the key. Alt allows any note while dragging, drawing or painting.
- **Fold:** only the key's rows are shown, plus rows of any pitch a note uses, so folding never hides a note.
  With fold on, a row is a step: dragging and Up/Down move through the shown rows. On a drum track Fold shows
  one row per lane, named, which is the drum "grid editor" (free-time editing per lane).
- **Custom scales:** "Custom scales" in either key menu. "New scale from this key" copies the current key's notes
  and makes the new scale the key; each custom scale has a name field, a 12-key toggle row (the root stays on)
  and Delete. Each toggle is one undo step. A key using a deleted scale acts as no key until undo restores it.
- **Chord stamp:** a toolbar menu. Shapes "in the key" (triad, 7th, 9th) stack every other key note from the
  clicked note, so the chord follows the degree; fixed shapes (major, minor, sus, 7ths, add 9, power, octave)
  don't. Inversions move bottom notes up an octave; Open raises the second note an octave, Drop 2 lowers the
  second from the top. Without a key, "in the key" chords use a major scale. Draw and double-click place the
  chord; dragging sets its length and root.
- **Fit to key** in the note menu moves selected notes outside the key to the nearest key note.
- **Not yet:** quantizing recorded notes to the key arrives with recording (milestone 10); scale-aware
  transforms (invert, connect) with the transforms (milestone 12).

## 23. Bug fixes after milestone 9

- **Moves snap absolutely (replaces "relative snap" in EDITOR_UX §4.3):** a dragged note's (or clip's) start
  lands on the grid even when it started off it. It never moves against the drag: an off-grid note stays put
  until the pointer is past the middle of the way to the next grid line.
- **Ruler drags scroll the view** at the edges like every other drag, so a clip's loop can be dragged longer
  than what is on screen.
- **Launcher takeover is explained:** in Arranger mode a track playing a launched clip says so in its header
  ("Launcher clip playing"), and the "Back to arr." tooltips say why the button is there.
- **Drum velocity lane:** a velocity strip under the step grid shows the steps of the lane last clicked. Dragging
  across it sets each step it crosses to the pointer's height; one undo step per drag.
  Alt+drag on a step still works.

## 24. Recording (milestone 10)

- **Inputs:** REC V/OCT, GATE and VEL on the panel (poly; a rising gate above 1 V starts a note at that moment's
  V/OCT, `round(v * 12) + 60`; it ends below 0.1 V; while the gate stays high, V/OCT moving to another semitone
  for 1 ms ends the note and starts one at the new pitch, as a mono keyboard plays legato (issue #12); the output
  retriggers between them, as touching notes do on playback, and a legato playback mode would be its own
  feature), and one
  MIDI input per Tessera (module menu or the record
  button's menu). Velocity is 0-10 V, or 0.8 without a cable. The new jack and button IDs come last, so saved
  cables stay on their jacks.
- **Per track:** an arm button (track headers and launcher column headers; exclusive, Ctrl/Cmd+click adds), the
  input (Any / REC CV / MIDI), a MIDI channel (or all) and "Monitor while armed" (on by default: armed tracks play
  what comes in through their outputs). Schema 4 turns monitoring on for older songs, where it did nothing.
- **Record button** (transport, panel REC, R): stopped, it counts in (Off / 1 / 2 bars, clicking on CLICK OUT and
  blinking) and then plays and records; playing, it punches in at once; recording, it punches out. Stop also
  punches out. Reset and jumping the playhead end the take and start a new one.
- **Where a take goes**, per armed track, by what the track does when its first note arrives:
  - a track playing a launcher clip overdubs it: every loop pass is merged when it ends (one undo step each), so
    the next pass plays it back;
  - Launcher mode otherwise: a new clip in an empty slot (the selected scene's slot, else the next empty one),
    starting at the bar recording started in. "New launcher clips" sets it to a fixed 1/2/4/8 bars (committed when
    full, then it loops and takes overdubs) or "as long as played" (rounded up to the bar at punch-out). The new
    clip keeps playing in time, unless the take ended with the transport stopping;
  - Arranger mode otherwise: a new clip on whole bars from punch-in to punch-out, one per loop pass. Overdub (the
    default) merges what the track played there; Replace drops it. Either way old clips are cut around the new one.
- **Nothing played, nothing made:** a take with no notes leaves no empty clip and no undo step.
- **Input quantize** (Off, 1/4-1/32, strength 50-100%) is applied as a second undo step, so Ctrl/Cmd+Z brings back
  the played timing. **Snap to the key** applies to monitoring and recording alike (the song key).
- **Capture** (launcher toolbar, record menu, Ctrl/Cmd+Shift+R): the last 64 bars of notes played while not
  recording are kept; Capture turns the last phrase (back to a silence of 4 bars) into a clip on the selected
  track. Played along with the song, it keeps the notes' place in the bar; played while stopped, it starts on the
  beat of the first note.
- **Seen live:** the target slot turns red ("Recording"); an overdubbed clip has a red outline and its new notes
  show in red in the piano roll; arranger takes show as a red region with their notes so far.
- **Not yet:** recording into a launcher slot doesn't wait for the launch quantize line (it starts at once and lines
  the clip up with the bar instead); step input and computer-keyboard play come with milestone 12.

## 25. Clip length buttons

- The piano roll and the drum step grid have a **Length** button ("2 bars") for the shown clip: 1, 2, 4, 8 or 16
  bars, **Double** (the loop doubles and its notes are copied into the new half) and
  **Halve**. Each is one undo step. Dragging the loop strip in the ruler still works; opening a clip now leaves a
  quarter of the view free after its end, so the loop end isn't stuck at the edge.

## 26. Automation (milestone 11)

- **Lanes:** a track's lanes open under it in the arranger (the "A" button on its header, or the track menu);
  "+ Add automation lane" adds one on the first free AUTO channel. A clip's lanes are in the piano roll's lower
  pane (the selector where "Velocity" was). Up to 8 per track or clip. Lane headers show name, AUTO channel, the
  value now in volts, mapped knobs, arm and mute; the lane menu has the rest (name, output, voltage range presets,
  bipolar, slew 0-100 ms, mute, for clip lanes Override / Modulate, functions, shape stamps, mapping, recording,
  delete).
- **Playback:** track lanes play while the track follows the arrangement; clip lanes while their clip plays (in the
  launcher or as an arranger instance, in clip time, looping with it). A clip lane on the same AUTO channel as a
  track lane overrides it, or with Modulate adds to it around the middle. Muted lanes are left out. A channel with
  nothing playing holds its last value. Slew is a one-pole smoother of that time.
- **Curves:** Hold, Linear, Exponential and S-curve, each bent by a tension -1..1 (positive rises early). Values
  are 0..1 in the model and become volts through the lane's range.
- **Editing (EDITOR_UX §6.6):** click adds a point (Alt: on the curve), drag moves (snapped; Alt free; Shift one
  axis, fine values), double-click deletes, drag a segment's middle handle to bend it, Ctrl/Cmd+drag a segment
  moves both its points, right-click a point for its curve, exact value (volts) and delete. Draw tool: freehand,
  thinned on release (Alt: a straight line); Paint: held steps on the grid; Erase: wipe points. Drag from empty
  space selects; 2+ selected points get a transform box (top/bottom scale toward the opposite edge, Alt around the
  middle; sides stretch time; top corners tilt). Keys: Delete, Ctrl/Cmd+A, C, X, V (at the playhead), Up/Down 1%
  (Shift 0.1%), Left/Right by the grid. Lane functions act on the selected points or all: thin, quantize to the
  beat, invert, reverse, randomize ±10%, clear. "Stamp a shape" arms one of nine shapes; the next drag across the
  lane stamps it, one cycle per grid step, the drag up and down setting its depth.
- **Mapping (DESIGN.md §6):** "Map a knob" in a track lane's menu; the editor shrinks to a banner ("click to
  cancel") and the next knob touched in the rack is mapped (up to 4 per lane, each with its own range: full, halves,
  middle, reversed). A knob already mapped elsewhere asks before taking it over. Mapped knobs follow the lane's
  channel (track and clip lanes combined) about every 16 samples, only when the value changes, so a lane holding
  still never fights the hand; nothing moves until the channel has points. Mappings live on track lanes only.
- **Recording:** arm a track lane (dot in its header). It records while the transport records, from its first
  mapped knob or its channel of the new AUTO REC input (poly, channel = AUTO channel), in Touch (while the source
  moves, 0.5 s release), Latch (from the first move) or Write (all the time) mode. While a mapped knob is being
  recorded its playback pauses so the hand wins. Each pass is drawn live in red, thinned and committed as one undo
  step when recording stops or the loop wraps.
- **Range (EDITOR_UX §6.4):** Alt+drag in empty track space, or the Range tool (corner button, Alt+R), selects time
  across tracks. Delete empties it (in Ripple mode it deletes time), Ctrl/Cmd+Shift+Delete deletes time,
  Ctrl/Cmd+Shift+I inserts silence, Ctrl/Cmd+D duplicates it after itself (the range moves onto the copy),
  Ctrl/Cmd+L loops it. Range edits act on clips and track automation together.
- **Ripple** (corner button or the arranger menu): deleting clips closes the gap on their track. Moving clips in
  ripple mode doesn't push later clips yet.
- **Automation follows clips** (on by default; arranger menu or corner): moving or copying a clip carries the track
  automation under it, to the lanes on the same AUTO channels of the track it lands on. Trims don't move anything.
- **Not yet:** the maximized automation view (A), "show used lanes" (Shift+A), the dashed line of the combined
  result over track lanes, the stamp popover (rate, phase, skew), copy/paste with "keep volts", "move clip
  automation to track", rubber band across several lanes, and recording into clip lanes.

## 27. Bug fixes after milestone 11

- **Chords follow the key's steps when the key shapes editing** (scale fold or scale snap on, with a key): a chord
  shape's intervals are read as steps of the key, so a major triad stacks two rows and two more on any degree, as
  the folded rows show it (D in C major gives D-F-A, not D-F#-A with F# on a hidden row). Without fold or snap the
  shapes stay exact.
- **Drum view switch:** the step grid and a drum track's piano roll both show "Steps | Piano roll" as a pair of
  buttons in the same place, the current one lit, so the way back is where you left (G still switches).

## 28. Piano roll v2 (milestone 12)

- **Operators are on/off switches.** The inspector has one switch per operator: Chance, Repeats, Spread (velocity
  and timing), Occurrence, Recurrence. Off means the note plays as written. Switching one on gives a value you hear
  at once (chance 50%, 2 repeats, ±20% velocity and ±10% timing, "first pass", every second pass) and shows only
  that operator's controls; switching it off puts its fields back to their defaults. A switch is half lit when only
  some selected notes have it. Recurrence is a row of 16 pass bars: click to play or skip a pass, click a grey bar
  to lengthen the cycle, right-click to end it there.
- **Inspector fields are sliders.** Each field fills to its value (from zero for values that can go negative); with
  several notes a band shows their range and a tick marks each note. Drag sideways or up and down to move all
  values together, Alt+drag to spread them, click to type a value or an edit (+10, -5%, *0.8, =64), double-click
  to reset. The dice and ramp buttons sit beside each field when several notes are selected.
- **Lower lanes are tabs**, one click each: Velocity, Release, Chance, Vel. spread, Repeats, Micro, Pitch, Timbre,
  Pressure, and Automation (a menu of the clip's lanes). One lane shows at a time; stacking is not built.
- **Expression curves** (pitch ±24 st, timbre, pressure) are edited in their lane, a curve per note across its
  span: click adds a point (the first one also adds a resting point at the note start), drag moves, the middle
  handle bends, double-click deletes, Shift snaps pitch to semitones. The pitch lane shows ±2, ±7, ±12 (default)
  or ±24 semitones. The active curve is also drawn small inside each note.
- **Badges:** repeat ticks inside the note, chance and occurrence text at its right end, recurrence dots along its
  bottom; on rows too small for them, a dot. A toolbar switch hides them.
- **Transforms** are in the toolbar's ⋯ menu and the notes' right-click menu (EDITOR_UX §4.8). Each with settings
  opens a small panel; the grid previews the result while settings change, Apply/Enter is one undo step, Cancel/Esc
  leaves the notes alone. Settings are remembered for the session. Glue, Reverse and Retrograde apply at once.
  Select by velocity, on/off the grid, every Nth, muted, with operators. Q quantizes to the snap grid with the last
  quantize settings, Shift+Q opens them. The velocity shaper uses preset shapes (ramps, sine, triangle, random)
  instead of a drawn curve.
- **Keyboard play (Ctrl+K)** uses a piano layout: A row white keys from C4, W row black keys, Z/X octave, C/V
  velocity. (EDITOR_UX §4.10 also mentions a Z-row octave, which would clash with Z/X/C/V; this layout wins.)
  Notes go through the engine as a third live source, like MIDI: armed tracks monitor and record them and the
  capture buffer keeps them; an unarmed selected track still sounds them.
- **Step input (Ctrl+R)** takes notes from MIDI, the REC CV inputs and keyboard play. Notes held together are one
  step; the step is the snap grid. Right arrow rests, Shift+Right ties, Backspace removes the last step, Left steps
  back; Esc or Ctrl+R stops. Each note is its own undo step.
- **Ghost notes** (toolbar): another track, all instrument tracks, or this track's other clips, as faint outlines in
  clip time. Alt+Shift+click one to open its clip.
- **Multi-clip editing** is a layered view, one clip editable at a time: "Edit this scene's clips together"
  (launcher clip menu) or "Edit together" (arranger, several clips selected). The others show dimmed in their
  colours; clicking one of their notes, or their chip in the strip at the bottom, edits that clip; × ends it. Notes
  are shown in clip time, also when opened from the arranger. Editing notes of several clips in one gesture is not
  built.
- **Not yet:** stacked lanes, the curved Alt+Shift ramp in stem lanes, swing at playback (the song's swing is
  stored but the engine doesn't apply it).

## 29. Bug fixes after milestone 12

- **Track automation plays in Launcher mode too.** Track lanes run along the song position in both modes. In Arranger mode they still stop while
  the launcher has taken the track over, until "Back to arrangement". Before, they only played in Arranger mode, so
  mapped knobs and AUTO outputs stood still in the default Launcher mode.
- **Auto Out** (8 HP): a track's automation lanes on eight mono jacks, each labelled on the panel with its
  lane's name and a live value bar. It binds like Track Out, to instrument or drum tracks, with the same source /
  track menus and arrows. The poly AUTO jacks on Track Out and Drum Out stay, so older patches keep working.
- A mapped knob also counts as active when its channel has points in a clip placed on the timeline.

## 30. MIDI export (milestone 13)

- **Where:** the transport bar's Export button or Ctrl/Cmd+Shift+E (the arrangement, or the tracks selected in the
  headers), and "Export as MIDI…" in the clip menus of the launcher and the arranger (one clip, or the selected
  clips: one file each, or one file with a track per clip, each track named after its clip). The old clip-file
  items are now "Save as Tessera clip file…" / "Load a Tessera clip file…" so the two exports can't be confused.
- **Dialog:** Range (whole song, loop, the arranger's range selection when there is one), Files (one, or one per
  track), Timing, Note operators, Automation, Expressions, Include muted, a CC number per AUTO channel in use, and
  a MIDI channel per track (listed when there are at most 12 tracks; longer songs keep the automatic channels).
  Settings are saved with the patch. A toast says what was written; an empty arrangement says so instead of
  writing an empty file.
- **File:** SMF format 1 at 960 PPQ. Track 0 has the instance name, the tempo (the module's BPM; scene tempo
  changes are not exported), the time signature, markers, and the song loop as "Loop start" / "Loop end" cue
  points. Then one track per Tessera track in display order, named after it, empty tracks included. "Whole song"
  ends at the last clip on the timeline. Instrument tracks take channels 1, 2, 3… skipping 10; drum tracks take
  10. Muted notes are never exported; muted tracks and clip instances only with "Include muted".
- **Timing "as played"** applies swing and micro-timing. Swing now also plays: the snapshot warps note times
  (every second 1/16 up to half a 1/16 later), so playback and export agree. The model stays unswung.
- **Rendered operators** run the engine's own operator code with the song's seed, clip and pass, so a loop with
  chance or recurrence exports its actual variations. Fill is taken as off.
- **Automation** samples each AUTO channel every 1/64 plus at every track-lane point, combining track and clip
  lanes like the engine (override / modulate), and writes a value only when it changes. 14-bit writes the MSB on
  the chosen CC and the LSB on CC+32 (for CCs below 32).
- **Expressions:** MPE uses a lower zone (channel 1 master, 2–16 members, zone and ±48 bend range set by RPN at the
  start); each note takes the free member channel used longest ago and sets its bend, CC74 and channel pressure
  at its start, then follows its curves. Flatten writes timbre as CC74 and pressure as polyphonic aftertouch on
  the track's channel; pitch curves are dropped.
- **Speed:** 64 tracks × 200 bars render and write in about 130 ms in an optimized build.

## 31. Polish, external clock and performance (milestone 14)

- **External clock:** a new CLOCK input (first jack of the input row). While patched, the tempo and the song
  position follow it: pulse k after the transport starts is tick k × 960 / PPQN, the time between pulses is filled
  at the averaged pulse rate (8 pulses, so jitter is smoothed), the song never runs past the next pulse's tick and
  jumps forward when a pulse comes early, so it can't drift. Starting the transport starts the song on the next
  pulse; RESET restarts the count. PPQN is in the module menu (1–96, default 24) and saved. The tempo shows
  "EXT 120.3" in the editor and "EXT CLOCK" on the panel, and can't be dragged while a clock is patched.
- **Follow selected track:** Track Out, Drum Out and Auto Out can follow the track selected in their Tessera's
  editor (Track menu, first item; saved with the module). A selected track of the wrong kind leaves the last one
  playing; picking a track or the arrows turns following off. The display shows "· follows editor".
- **Help (?, Shift+/):** a full-editor overlay generated from the shortcut table, grouped as in the table, plus the
  mouse modifiers. Any key or click closes it.
- **Piano roll polish (EDITOR_UX §8):** notes glow for 150 ms as they start playing; muted notes are hatched; a
  faint band marks the hovered row and grid column; a hovered note shows its velocity when it is at least 44 px
  wide and 12 px tall; the ruler marks where a dragged note snaps; empty states say "Draw with D, or press
  Ctrl/Cmd+R for step input" and "Drag a clip here from the launcher, or draw one with D".
- **Performance (DESIGN.md §18):** measured in an optimized build, 48 kHz, every track playing 4-note chords on
  every 1/16: 16 tracks ≈ 1.0–1.4 % of a core; 64 tracks ≈ 2.5 % without automation and ≈ 3.5–4.5 % with an
  automation ramp on every track (the budget is 1 % and 3 %). What made it fast: tracks with nothing due skip
  scheduling until their next note start or end, pending hit or queued launch (launcher clips; the arrangement is
  still scheduled every sample); a track's bus frame is rewritten only when its voices, drum lanes or automation
  changed (each bus buffer remembers which version it holds) or while a note plays an expression curve;
  automation and the activity lights run every 32 samples (0.67 ms at 48 kHz; slew is scaled to match); voice
  timers are timestamps instead of per-sample countdowns. What is left is a fixed ~8 ns per track per sample.
- **Not yet:** the hover band toggle, scene tempo changes under an external clock, and skipping quiet tracks in
  Arranger mode.

## 32. Stacked clips (roadmap: "multiple lanes in the same track playing in parallel")

- Clips on one track may overlap on the timeline: they stack and all play, into the track's voices and outputs.
  Each instance takes the lowest sub-row free at its start; the track's row is split between the sub-rows and
  grows (at least 28 px per sub-row, for as long as they overlap) without changing the height you set.
- **Stack** (corner button, on by default, saved): moving, copying, pasting, drawing and placing clips keep what
  they overlap. Off, the old rule applies: the changed clip trims or replaces what it covers. Recording in
  Replace mode, "record from launcher" and range duplicates still replace on purpose.
- Automatic voices add up the clips that overlap in time, so stacked chords don't steal each other's voices.
- Where stacked clips both have clip automation on the same AUTO channel, the earlier one plays it. (Changed by
  §91: the clip on the lowest row plays it, which is the later one unless the order was changed.)
- The corner tools wrap onto a second line when the header is too narrow for one (Automation follows clips was
  hidden before).

## 33. The launcher beside the arranger (roadmap: "Launcher should be on the left")

- The arranger shows the clip launcher between the track headers and the timeline:
  tracks are rows, lined up with the arranger's, scenes are columns (76 px each) with their launch buttons where
  the ruler is. It is on by default in the full editor and off in the panel editor; the corner button with three
  slots shows or hides it, its right edge resizes it (it never takes more than half the room), Shift+wheel
  scrolls the scenes and the wheel scrolls the tracks with the arranger.
- Slots work as in the launcher grid (the drawing is shared): the triangle launches, an empty slot's square
  stops the track, a click edits the clip, double-click creates one, right-click opens the clip, slot or scene
  menu.
- **Dragging:** a slot's clip dragged onto the timeline is placed where it lands (snapped, linked to the slot's
  clip, one undo step, previewed as you drag); onto another slot it moves, or copies with Ctrl/Cmd or Alt. A clip
  dragged from the timeline onto an empty slot is linked into that slot (the timeline keeps it).
- ~~The full launcher grid (F2) stays for performing~~ (§42: it is gone; F2 widens these clips instead).

## 34. Track colours and Alt+drag in the panel editor

- **Clips always show their track's colour** (launcher slots, arranger clips, notes, lanes, ghost notes, the
  clip strip). Changed by §89: a clip can have a colour of its own again, picked on purpose. The clip colour menus are gone; a recoloured track recolours its clips at once. The colour stored
  with a clip is kept in the patch but no longer used.
- **Alt+drag in the panel editor:** Rack scrolls the rack on Alt+drag, and its scroll view takes the press before
  modules see it. A small layer on top of Rack's scene hands Alt+clicks that land on a Tessera panel editor to the
  editor (Rack then drags the editor's view as usual), so velocity drags, free placement and Alt+spread work
  there. Alt+drag anywhere else still scrolls the rack.

## 35. The inspector's chart (Trello: "two velocity sliders", "make operators simpler")

- **What you see is what plays.** Velocity and micro-timing no longer vary each pass: the inspector's chart changes
  the notes themselves. The user found per-play variation complex and of little musical value, and it read as a
  second velocity slider. Its switch, its "Vel. spread" lane tab and its rows are gone from the editor; the model
  and engine still read it, so older songs that used it play as before.
- **A histogram for several notes.** Clicking a field opens its chart under it: how many notes sit at each
  value, a mean marker, and Mean, Spread and Chaos to drag. Spread works around the mean (not the middle of the
  range). Spread and Chaos spring back on release: they are tools applied to the notes, each drag
  one undo step. A short hint on the chart says what the control under the mouse does.
- **No dice or ramp buttons.** Chaos replaces the dice; ramps are the "Shape velocity…" transform. Alt+drag on a
  field no longer spreads (the chart does that visibly).

## 36. The device strip (docs/DEVICES.md §1.1)

- **Devices sit above the notes, not in a separate view.** Agreed with the user on a design canvas: a strip of
  fixed height above the piano roll (and the drum grid), opened and closed with the header's Devices button or
  F3, so notes and what shapes them are seen together and the pane never shows empty space. Closed, a thin bar
  names the chain. The in-panel editor starts with it closed.
- **One modulator list**, whatever the level: each row says where the modulator lives (song, track, or its
  device), and a device card shows a dot per modulator of its own. Settings open in a popover over the notes.
- **A searchable browser** adds devices and modulators: type to filter by name or purpose, arrows and Enter.

## 37. Selecting steps in the drum grid (Trello: "Drum select notes to add operators")

- **The step grid has the piano roll's tools**, the ones that make sense on steps: Pointer, Draw, Erase, Mute,
  Velocity, with the same keys and the same shared choice (Paint and Slice draw here). Asked for by the user
  ("toolbox as the simple piano roll").
- **Pointer selects; a click on an empty step still turns it on.** A step grid is for toggling steps, so a plain
  click keeps doing that (and selects the new step, as Draw does for notes in the piano roll). A drag from empty
  space draws a selection box; a drag on a selected step moves the selection by whole steps and lanes. Draw keeps
  the old click-and-drag painting.
- **One selection for both drum views and the inspector.** The inspector edits the selection of whichever note
  editor is showing (`NoteTarget`), so operators, charts and fields work on steps as on notes.
- **The step menu acts on the selection** and carries the operators, because the in-panel editor has no
  inspector.

## 38. Automating device knobs (docs/DEVICES.md §1.3, design canvas frame 7)

- **Entry point is the knob**: right-click → Automate in the arranger / in this clip, as agreed on the canvas.
  The lane appears where the user will draw it, next to the CV lanes or as the clip's lower lane.
- **Lanes act only while playing.** Stopped, the knob is free to turn and audition; otherwise every hand turn
  would snap back with no way to hear it.
- **Lane values set the base; modulation adds on top**, so an LFO keeps wobbling around an automated value.
- **Knob lanes are not CV lanes**: no AUTO channel, range or slew in their menu, their own limit (16), and they
  are never exported as CC; with devices applied, MIDI export already plays what they do.

## 39. Project files and DAWproject (Trello: "Project save and load in its own format")

- **The editor's Export button became a File menu** (Open, Save, Save as, Export MIDI, Export DAWproject), and the
  module's right-click menu has the same items, so a project can be saved without opening the editor.
- **A .tessera file is the module's own data** (the same JSON a patch stores for Tessera: song, settings, editor
  layout) marked `"format": "tessera-project"`, minus what belongs to the patch: the module ID, the MIDI device,
  the panel's width and editor size, and the project's own path. Opening it is one Rack undo step (module
  change), and track IDs are kept, so output modules of the same patch stay bound.
- **DAWproject over other DAW formats**: it is open (MIT), documented with an XML schema, and read by
  several major DAWs. Tessera writes it without libraries: the XML by hand and the zip uncompressed.
  Tests check it against the official schema.
- **One clip per arranger instance, with the notes as MIDI export plays them** (the same Timing, Note operators
  and Devices choices). Loops inside instances are written out, so what the DAW shows is what Tessera played.
  Launcher clips become scenes, one pass long and looping. AUTO lanes become CC automation. Per-note expressions
  and device chains themselves don't go across (DAWproject has no place for Tessera's MIDI devices).

## 40. Solo adds by default (Trello: "Multiple solo tracks")

- **A click on S toggles that track's solo and keeps the others**, like drum lanes and the panel's Tracks
  menu. EDITOR_UX §6.2 had it the other way (exclusive solo), and soloing a second track silently
  dropped the first.
- **Shift+click on S un-soloes every other track and toggles this one**: on if it was off, off if it was on (then
  nothing is soloed). It replaced Ctrl/Cmd+click, which only ever turned the track on; one modifier is enough.
- **Alt+S adds the selected tracks to the solo** the same way. Arm stays exclusive: recording usually goes to one
  track.

## 41. Ctrl/Cmd+Alt+drag on an arranger clip makes an independent copy (Trello QA)

- **§19 and §21 disagreed**: §19 gave Ctrl/Cmd+Alt+drag on a clip to independent copies, §21 to selection
  from anywhere, and the code followed §21, so no drag made an unlinked copy.
- **On a clip it copies (§19); from empty space it selects (§21).** Selecting already has Ctrl/Cmd+drag from
  empty space, so nothing is lost, and the modifier keeps one meaning per place: Ctrl/Cmd = copy, Alt = the
  independent / free variant (as Alt frees snapping and slips elsewhere).

## 42. One song view, a Plays switch, and maximize / restore (design review, docs/design/PROPOSAL.md §2)

- **Clips and timeline are always on screen together**: the clips (the launcher panel of §33) sit between the
  track headers and the timeline in the full editor and in the panel editor. The full launcher grid (tracks as
  columns), the "Show launcher / Show arranger" button and the panel editor's Launcher / Arranger / Both / Piano
  roll strip are gone. The corner button that hid the clips is gone too.
- **What plays is one clear switch: Plays [Clips | Timeline]** in the transport. It is the play mode of §19 (the
  panel's MODE_PARAM, with its undo and CV mapping), so nothing changes in the engine. The half that plays is lit,
  jade while the transport runs.
- **The playing section is framed in jade; the other steps back** (drawn at about half strength, still fully
  editable). While the timeline plays, a clip that took its track over (§19) stays lit among the dimmed clips.
  The transport's "Back to arr." button is gone; the arranger's own button reads "Back to timeline".
- **Layout changes are maximize / restore**: the song pane and the notes pane each have the button in their
  top-right corner (same as Shift+Tab or double-clicking the splitter). The panel editor's top-right corner,
  left of the top pane's maximize button, holds play, stop, record and loop and a "Full editor" icon (a window
  with an arrow leaving it, unlike maximize's corners), so they stay in view whichever pane is maximized (Trello,
  13 Oct). They are the same buttons as the full editor's transport bar.
- **F2 widens the clips** (performing): they take the width but a strip of timeline; again restores them. The
  clips' edge still resizes them up to half the room.
- **The clips' toolbar** (above their scene buttons): launch quantize, Stop all, Record into timeline and Capture,
  which used to live on the launcher grid. A "+" after the last scene adds one.
- Lost with the grid: a folded group's single column that launched every clip of the group in a scene.

## 43. Colour schemes (design review, docs/design/PROPOSAL.md §3.11)

- **Eight schemes in one menu** (the transport's instance menu and the module menu): Plaster and Sand (light),
  Slate (dark, soft grey), and Gruvbox, Nord, Catppuccin (Frappé), One Dark and Monokai, which take those editor
  themes' published palettes. Walnut was dropped on 13 Oct (Trello); a saved Walnut opens as Gruvbox. **Follow
  Rack** is the default: Plaster with light panels, Slate with dark ones. The choice is plugin-wide, saved in
  Rack's settings by name.
- **The panels follow the scheme too.** With Follow Rack they follow Rack's panel setting like every other module;
  a picked scheme colours every Tessera panel, with Rack's light or dark jacks and screws to match. Module screens
  stay dark in every scheme.
- Track colours are stored once; light schemes draw them deeper so tiles keep their contrast.

## 44. Renaming clips (Trello: "No clear way to rename a clip")

- **A clip is renamed from its right-click menu** in the clips panel and in the arranger (Rename), or by
  **double-clicking its name in the notes pane header**, which lights on hover. All three
  open the same name field; Enter or clicking away commits, as one undo step. A linked clip has one name, so every
  use changes.
- No keyboard shortcut yet: F2 widens the clips and Ctrl/Cmd+R is step input.

## 45. Arpeggiate follows the held notes (Trello: "Arpeggiate for these notes doesn't look ok")

- **Each step plays one of the notes held at that moment**, like an arpeggiator played live. A voice that moves
  inside a chord (F to E under a held A and D) joins the running arpeggio instead of starting a second one on top.
- **A new chord restarts the pattern** when most of the held notes have just begun; a moving inner voice doesn't.
  Notes up to a 1/128 late (strummed, humanized) count as starting on the step; after a rest the steps start
  again with the next note.

## 46. A new Tessera starts without clips (Trello: "Let's not initialize with a clip")

- A fresh module has its 3 instrument tracks and 1 drum track but no clips; the editors' empty-state hints say how
  to make one. The old demo clip is kept as `addDemoClip` for tests.

## 47. Clip Length ×2 / ×½ / custom (Trello: "Clip: Scale by 200%, 50%")

- **Length ▸** in the clip's right-click menu, in the clips panel and on the timeline: ×2 longer (half speed),
  ×½ shorter (double speed), or a typed percentage. It rewrites the clip itself: note positions and lengths, its
  loop and its automation, and every timeline clip that uses it grows or shrinks with it, so none is cut. One undo
  step. Per-instance stretch on the timeline (Alt+drag an edge) stays the way to change one timeline clip only.

## 48. The timeline clip's length in the piano roll (Trello, 13 Oct)

- Opened from a timeline clip (the arranger selection is that one clip), the piano roll draws the loop's repeats
  faded up to where that timeline clip stops, with a yellow line there and, in the ruler's loop strip, a thin
  yellow bracket under the loop bar for the span it plays, with a handle at its end (a text tag was rejected:
  brackets like the loop bar read better). Dragging the handle sets the timeline clip's length (snapped; Alt
  free), one undo step. The header adds
  "N bars on the timeline". Repeats are not editable: they are the same notes. A clip opened from the clips panel
  clears the timeline selection, so none of this shows.

## 49. Ghost notes follow how the other clips play (Trello, 13 Oct)

- **Opened from a timeline clip**, ghosts show what the ghosted tracks play on the timeline under it (their loops,
  stretch and transpose included), placed in this clip's time. "Other clips of this track" then means the
  track's other timeline clips under this one (stacked clips).
- **Otherwise** a looping ghost clip repeats its loop across the view, lined up as if launched together with the
  clip being edited (both start at their loop start). Clips opened together (layered editing) are shown as they
  are, since their notes are editable.

## 50. Humanize is its own device (Trello, 13 Oct)

- **Humanize** (Feel group) loosens timing (later only, up to half a 1/16), velocity ± and length ±, a little
  differently on each pass but repeatably (the song seed, the device, the pass). **Random** keeps pitch ± and the
  chance to drop. Each device does one job.
- Songs saved with Random's old velocity and timing knobs load as Random followed by a Humanize with the same
  values; automation lanes and modulations aimed at those knobs move to Humanize's (Serialize.cpp).

## 51. Calmer track rows, clips open on their notes (design review 13 Oct, step 1)

The review sorted every control by how often a producer uses it (artifact "Tessera Editor Overhaul"). Step 1:

- **Track rows lay out the name first.** A colour tile carries the track number; drum tracks add a small drum
  mark; the name gets the rest. Then arm, the lanes arrow, M and S at a fixed size, smaller below 180 px (the
  in-panel editor, where names used to vanish). The type icon, the green output dot and the "1 voice (auto) ·
  no output module" line are gone; voices and output stay in the inspector.
- **Nothing hides until hover** (the user rejected arm-on-hover as not intuitive). Arm is a dim ring until armed
  (then red); the lanes arrow is dim until the track has lanes. Each part has a tooltip.
- **A missing output module shows only when missing**: an amber jack left of arm, whose tooltip says to add a
  Track Out or Drum Out.
- **Opening a clip never shows empty rows.** A restored scroll (saved with the patch, or from another clip) that
  shows none of the clip's notes is replaced by zoom-to-fit.
- **The device strip stays closed on a track with no devices or modulators**, unless it was opened by hand
  (Devices, F3, the bar) while that track was selected. Adding a device opens it as before.
- **Empty clip slots are recessed wells** with a faint stop square, full strength while the track plays a clip.

## 52. The in-panel editor's layout and one tool switch per pane (design review 13 Oct, step 2)

- **One tool switch per pane** (the user's choice: a switch in each pane, not one in the transport). The song pane's
  two rows of tool and mode icons are now Select, Draw and a caret. The caret's menu holds Erase, Slice, Mute, Range
  and the timeline's settings (Ripple, Stack, Automation follows clips). While Erase, Slice, Mute or Range is on, the
  caret shows its icon, lit. A RIPPLE tag shows in the corner while ripple is on, where there is room.
- **The clips' toolbar is gone.** "Launch 1 bar ▾" and Stop all sit in the corner above the track names; the
  launch menu also holds "Record into timeline", and the chip is red while it records. Capture stays on the record
  button's right-click menu and Ctrl+Shift+R. Where the corner has no room (the in-panel editor), the tool caret's
  menu holds Launch quantize, Stop all clips and Record into timeline. The corner's "+" and track count are gone:
  "+ Add track" under the last track does that job. "Back to timeline" sits on the timeline's ruler.
- **In the in-panel editor**, the transport (play, stop, record, loop) sits top-left above the track names, beside
  the song pane's tool switch; Full editor and maximize stay top-right. With the notes maximized both move into the
  notes header as before. The ruler's strips are thinner there (27 px instead of 40), and new track rows start at
  24 px (the shortest a row gets).
- **A song pane narrower than 600 px folds the clips to a CLIPS tab while the timeline plays**; the tab opens and
  closes them. While the clips play they show as usual.
- **Timeline clips keep their full-colour title bar** in both editors. The review's option B (no bar, the name in
  8.5 px over the notes) was built and then rolled back at the user's request after trying it.

## 53. The notes header: chips with words (design review 13 Oct, step 3)

- **Left:** a clip chip ("BASS · Verse · 8 bars ▾", in the track colour) whose menu renames the clip, loops it, sets
  its length (lengths, Double, Halve), saves it as a Tessera clip file or exports it as MIDI; then Devices. The
  track arrows are gone (click a track; Ctrl+Up / Ctrl+Down still step). The selection count and "N bars on the
  timeline" follow as plain text where there is room.
- **Right:** the pane's Select / Draw / ▾ switch (Paint, Erase, Slice, Mute, Velocity, and "Draw chords" with the
  chord stamp's shapes), "Snap 1/4 ▾", the key chip, "Notes ▾" (the transforms), "View ▾" (ghost notes, chance
  and repeats on notes, hearing notes while editing, follow the playhead), maximize.
- **The key chip** opens the key picker with three switches under it: highlight the key's rows, snap notes to the
  key, fold to the key's rows. The chip is lit while snap or fold is on. The three icons are gone.
- **Narrow headers use short forms**: Notes and View merge into "⋯" (which also offers the key when its chip has no
  room), the key reads "F#m", snap drops its "Snap" word, and the clip chip shows the track's name only.
- **The lower lane's label is its picker** ("Velocity ▾" in the keyboard column); the row of nine tabs is gone.
- The drum editor's header loses its track arrows and its five tool icons and speaker for the same Select / Draw /
  ▾ switch (Erase, Mute, Velocity, and "Hear steps while editing").

## 54. The transport: the song's controls only (design review 13 Oct, step 4)

- **The key leaves the transport.** It was shown twice; the notes header's key chip edits the song's key or the
  clip's own (§53).
- **"4/4 ▾" holds the time signature and swing.** Swing finally has a control (Off, 10–100%); the chip reads
  "4/4 · swing 30%" while swing is on. Setting it is one undo step.
- **Follow is a small on/off icon.** Turning it back on restores the last mode; Page or Scroll is chosen in the
  notes header's View menu.
- **Record has a ▾** for its settings (count-in, snapping played notes, new clip length, MIDI input, Capture), which
  were only on its right-click menu. Undo and redo stay, as small icons (the user's choice).

## 55. The inspector: settings you can change (design review 13 Oct, step 5)

- It stays **open by default** in the full editor (the user's choice: people would miss it).
- With no notes selected, the TRACK section holds **Voices** and **Recording** (armed, input, MIDI channel,
  monitor) as chips that open their menus, which were only in the track's right-click menu. **Output** says
  "None" with a hint to add a Track Out or Drum Out when nothing plays the track.
- The read-only lines that repeated the headers (Type, State, Notes, Range, Used) are gone. The clip's name, length,
  loop and key stay as facts; the notes header's clip and key chips change them.

## 56. Nothing lost from the header rework (13 Oct, after review)

- **Hear notes while editing is a button again** (a speaker at the right of the notes and drum headers): the user
  switches it often. It left the View menu.
- **Erase from a tool menu with a selection deletes the selection** and keeps the tool, as the Erase button did.
- **The clip chip's menu has a Track submenu** (previous, next, every track), so tracks can be switched with the
  mouse even when the notes are maximized.
- **A narrow notes header's "⋯" holds whatever has no room** (Snap, Key) besides Notes and View, and it stays
  longest, so every control is reachable at any width.

## 57. A track can play another track's notes, or the external inputs, without arming (13 Oct)

- **Input** (inspector TRACK section and the track's right-click menu): what a track plays besides its clips, all
  the time: *Nothing* (the default), *External* (any input, the REC CV inputs, or MIDI on the Recording menu's
  channel), or *another track's notes*, either **after its devices** (what it plays: arpeggios, echoes) or
  **before its devices** (its clips as written). The notes go through this track's own devices, so one melody can
  drive a harmony track with its own chord or arp. Its own clips keep playing alongside (the user picked "no
  arming needed"; the other two choices took the recommended defaults: both after and before, and clips keep
  playing).
- **Arming is for recording.** An armed track still takes the external inputs and plays them while monitoring, as
  before; the computer keyboard still plays only armed tracks. Recording only records armed tracks.
- **A muted (or un-soloed) track still feeds the tracks that listen to it**: it runs its clips and devices but
  sounds nothing itself, like a MIDI send.
- **Loops can't happen**: the menu greys out tracks that already listen to this one, and the engine stops a note
  after four listening tracks in a row.
- Engine: a note entering a track (`deliver`) is copied to the tracks listening before its devices, a note leaving
  the chain (`sound`) to those listening after; open notes (held keys, legato) keep a forwarded ID so their end
  follows. Listening tracks wake at once when a note arrives. Nothing allocates.
- Saved as `listen` / `listenTrack` on the track, left out when nothing is listened to. A deleted source shows
  "Missing track" and plays nothing; undoing the delete brings it back.

## 58. Ctrl+L loops what is selected (13 Oct)

- Ctrl+L (Set loop to selection) now also works on **selected timeline clips** (the song's loop covers them) and on
  **selected notes or drum steps** (the clip's loop covers them, out to the grid or the beat). It turns the loop on.
  A time range keeps working as before.

## 59. Note names with flats, and "Fold: only the scale's rows" (13 Oct)

- **View ▾ → "Name notes with flats (Db, not C#)"**: every note, key and pitch name in Tessera uses flats. It is a
  display preference saved with the plugin's settings (like the colour scheme), not part of the song. The device
  knobs that list roots keep their sharp names for now.
- The key picker's fold switch reads "Fold: only the scale's rows".

## 60. MIDI file import (14 Oct, ahead of v1.1)

- **Three ways in**, each one undo step:
  - an empty launcher slot's menu → "Import MIDI file…": one clip in that slot;
  - empty timeline space's menu → "Import MIDI file here…": one clip placed where you clicked, over what is there;
  - Tessera ▾ (and the module menu's File items) → "Import MIDI file as tracks…": one new track per part, each with
    its clip on the timeline at bar 1 and in its first slot, and the file's time signature. The file's tempo is set
    too, as its own undo step (tempo is the module's knob, not part of the song).
- **Parts**: each MIDI track's channels are parts (a type 0 file splits by channel). A file with several parts asks
  which one to put in a slot or on the timeline, or all of them as one clip. Channel 10 becomes a drum track with a
  lane per note it uses (General MIDI names where known, at most 16 lanes).
- **Notes** keep their timing (converted to 960 PPQ), velocity and release velocity; notes still held at the end of
  a track stop there. Clips are whole bars long and loop. Files timed in SMPTE frames are refused, as is anything
  that isn't a MIDI file; a file without notes says so.
- `model/MidiImport` is pure and tested; `ui/editing/ImportMidi` reads the file on the UI thread.

## 61. Seeking from the piano roll and the drum editor (14 Oct)

- The notes pane's ruler seeks like the song's: a click moves the playhead there, a double-click plays from there
  (the drum editor's bar ruler too, on the 1/16s).
- **While the clip plays from its slot** (or the clips play and the clip is in a slot), the clip restarts from that
  point at once. The launch event carries the clip time and the audio thread works out the start, so it lands on the
  sample it is handled on.
- **While the timeline plays**, the song jumps to where the timeline plays that point of the clip: in the selected
  timeline clip, else the one under the playhead, else the first on the track; in the loop pass the playhead is in,
  else the first pass that plays it (`songTickAt`, the inverse of `clipTimeAt`).
- Nothing happens when the clip is in neither place for what plays.
- **While playing, both jumps wait for their beat** (§150 replaces "at once" above).

## 62. New song (14 Oct)

- Tessera ▾ and the module menu's File items start with **New song**: the song a new Tessera starts with, the knobs
  (tempo, loop, Plays) at their defaults, and no project file, as one undo step. It runs the module's reset through
  Rack's engine, as Rack's own Initialize does, so the audio thread is paused meanwhile.
- **It forgets the old song in the editor too** (also on Rack's Initialize): selections, the open clip, layered and
  ghost clips, the step cursor, and each view's zoom, scroll and per-track sizes. Tools, snap, scale switches,
  export settings, the layout and the panel's width stay. Track 1 is selected.
- **IDs keep counting up** from the old song's, so nothing that still points at it can match the new one (a
  re-imported file used to get the same note IDs, and the old selection showed on them again).

## 63. Bending notes on the piano roll (14 Oct)

- **Every note's pitch curve is drawn in the note grid at the pitch it plays.** A glide from C4 to E4 is a line that
  leaves the C4 note and ends on the E4 row, so you can see which note it heads for. Where the curve rests on the
  note's own pitch nothing extra is drawn; the note already says so. Folded rows are crossed smoothly.
- **A new Bend tool (N, in the tool menu) edits the curves there.** Drag a curve point, or press anywhere on a
  note's curve to add a point there (on the grid; Alt anywhere). A click without a drag adds a point that holds the
  pitch, so "hold, then glide" is a click and a drag. Right-click a point to delete it; when only the resting point
  is left, the curve goes and the note plays straight again. Empty space starts a rubber band.
- **Up and down snaps to whole semitones; with scale snap on, to steps of the key; Alt is free.** This is the other
  way round from the lane (Shift snaps there): in the grid the point of a bend is to land on a row.
- **Sideways moves the point in time** on the grid; a few pixels of wobble are ignored, and Shift keeps the time.
- **Bending a selected note bends the whole selection**, each at its point nearest the grabbed spot (a new one if it
  has none), by the same amount, or by the same number of key steps with scale snap. So C-E-G glides to D-F-A in
  C major. One undo step: "Bend 3 notes".
- The readout names the note the grabbed point lands on and the offset ("D4 +2 semitones").
- In the drum editor the Bend tool acts as Select: drum hits have no pitch to bend.
- **Arching a glide:** each glide has a hollow handle in its middle (as in the lower lane); drag it up or down to
  arch the glide from a straight line to a slow or fast start. Alt+drag anywhere on a glide does the same. A
  selected chord arches together. Shift is fine adjustment.
- **Curves stay in time when a note's length or start changes** (edge drags, typed lengths, slice, chop, legato,
  strum, glue, quantized ends, Length ×): a glide at beat 3 stays at beat 3. A part that now falls outside the note
  is cut off, with the value the curve had at the new edge, so what still plays inside the note sounds the same.
  Time-stretching (Alt+Shift drag, the transform box) still scales curves, because it scales everything.
  (`expr::keepInTime`.)

## 64. Timbre and pressure shaped on the notes (14 Oct)

- **The Bend tool edits three curves:** the tool menu lists them under "Curves on the notes": Bend pitch, Shape
  timbre, Shape pressure. N picks the tool; N again moves on to the next curve.
- **Timbre and pressure have no row to aim at, so they get a strip:** a panel four rows tall just above the selected
  notes (below them when there is no room above), as long as they are, 0% at the bottom and 100% at the top. Notes
  that overlap in time share one strip; the highest is the lead note, drawn bold, the others faint. Each note's
  curve is drawn over its own time span.
- **Editing in the strip works as bending does:** press to add a point (on the grid; Alt anywhere), drag a point,
  drag the hollow middle handle or Alt+drag a segment to arch it, right-click a point to delete it. The selection
  follows the grabbed note: every note gets its point at the same beat (not at the same fraction of its length,
  so notes of different lengths swell together). Up and down is free; there are no rows to snap to.
- **The strip shows while the Bend tool shapes timbre or pressure, or while the lower pane shows that curve**, with
  any tool, so what you see can be edited. With the Bend tool on timbre or pressure, a press on a note selects it,
  which opens its strip.
- **The lower pane stays a second way to edit,** and it follows the same choice: picking Pressure below makes the
  Bend tool and the strip work on pressure, and picking a curve in the tool menu switches the lower pane when it
  shows a curve. Whichever was picked last wins (`PianoRollView::syncCurveTool`).
- Mono values (channel pressure, mod wheel) need nothing new: they are clip automation lanes on the AUTO jacks.
- Chord bends also put the other notes' points at the grabbed beat now, instead of at the same fraction.

## 65. Picking curve points, and bending without switching tools (14 Oct)

- **Curve points can be picked and moved together.** With the Bend tool, a drag from empty space draws a box that
  picks the curve points inside it (and selects the notes it touches and the picked points' notes, so a chord can
  then be bent together). In a timbre or pressure strip, a drag away from the curves does the same within the
  strip. A click on a point picks just it; Shift+click adds or removes one. Picked points are drawn in the
  selection colour.
- **Dragging a picked point moves all of them** by the same time and the same amount (whole semitones, or key
  steps with scale snap, as one point would move). Delete deletes the picked points, not the notes; a curve left
  flat is dropped. Picked points are let go when the tool or clip changes, on Select all / none, and when Select
  clicks anything other than a point, so Delete is for notes again.
- **No tool switching for the common mix of edits:** with the Bend tool, a note's edges resize it as with Select
  (curve points and arch handles come first where they overlap). With Select, the bend points and arch handles of
  selected notes can be dragged, picked and deleted; adding new points still needs the Bend tool.
- In a strip, a press only adds a point near a curve now (it used to anywhere over the lead note), so the rest of
  the strip is free for picking.

## 66. No Bend tool: the lower pane's curve is the switch (14 Oct, replaces the tool in §63–65)

- The extra tool in the tool menu was confusing next to Select, so it is gone (and its N key). **What the lower
  pane shows decides what a press on a note does in the grid:**
  - **Pitch:** Select and Draw bend notes instead of moving them. A press on a note adds a bend point there and
    drags it; points, arch handles and edges work as before (edges still resize). Empty space: Select draws a box
    that picks points, Draw still draws notes. Pick another lane (Velocity…) to move notes again.
  - **Timbre / Pressure:** the strip above the selected notes, as in §64.
- **Picking points works everywhere a curve is drawn:** a box from empty space in the grid (Select), in a strip,
  or in the lower lane picks the points inside; a click picks one, Shift+click adds or removes. Dragging a picked
  point, in the grid or the lane, moves all of them. In the lower lane a press now adds a point only near a curve
  (within 8 px); farther away it draws the box.
- **Delete** deletes picked points while the lower pane shows their curve (or the last press was in the lane);
  otherwise it deletes notes.
- Even without Pitch shown, Select can still drag the bend points of selected notes; adding points needs Pitch.
- In the lower lane, pitch points now snap to whole semitones as in the grid (Alt is free), instead of Shift
  snapping.
- **Where a click would add a curve point, the mouse shows an add-point cursor** (a point ring with a plus, drawn by
  Tessera since the system has none): on a note while Pitch is shown, near a curve in a strip, and near a curve in
  the lower lane. Over a point it is the move cursor, over an arch handle up/down.

## 67. Curves are drawn with counted steps (14 Oct, fixes a freeze)

- **The bug:** the bend lines on the notes were drawn by stepping x until it reached the end of the note. Rack
  builds with unsafe float math, and the compiler rearranged that test so it could stay false forever. The loop
  then added line points without end, about 250 MB a second, until the computer ran out of memory and froze
  (no swap). Found by replaying random editing in a memory-capped Rack under gdb: the stack was in
  `NoteGrid::drawBends`, inside `nvgLineTo`.
- **The rule now:** every curve drawn across a note samples with `draw::sampleSpan`, which counts its steps and
  covers only the part on screen. The muted-note hatching counts too. A note far wider than the view (zoomed in)
  no longer costs hundreds of thousands of points per frame either.
- Never write a drawing loop that runs "until x reaches the end" when x is clamped to that end.

## 68. Curves play across the note as written (14 Oct, fixes "stretched bends play as before")

- **The bug:** the engine spread a note's curves across the part of the note that sounds. A note cut short (by the
  song loop end, a clip loop, or the gate length) squeezed its whole curve into that part. After Length ×2 the
  note grew past the 4-bar song loop, the cut part stayed 4 bars, and the bend played at the old place while the
  editor drew it stretched.
- **Now** the curve spans the note as written (its length times the timeline clip's stretch), from its start, as the
  editor draws it; the part after the cut is simply not heard.
- **Edits no longer flatten sounding bends.** Every edit hands the engine a new snapshot; sounding notes carried
  over but dropped their curves (they lived in the old snapshot), so a long bent note played flat until it started
  again, up to a whole loop later. Each voice now remembers its note's clip and note ID and finds the curves again
  in the new snapshot, so it keeps bending, along the edited curve if that changed (`Engine::reattachCurves`).

## 69. Keys go to the pane under the mouse; touching edges belong to their own side (19 Oct)

- **Keys act on the pane under the mouse**, in the full editor and in the panel editor. A key press moves the focus
  ring to that pane first. With the mouse outside both panes (on the transport or the inspector), the pane last
  clicked keeps the keys, and Tab still switches it. Before, the full editor sent keys to the pane last clicked:
  after launching a clip, Ctrl+A then Ctrl+D over the notes selected and copied every track.
- **Where two notes touch, each side of the seam grabs its own note's edge.** Edge zones reach a few pixels out of
  a note, so at a seam both notes' zones overlap. The edge of the note the mouse is inside wins, then the nearer
  edge. Before, the earlier note always won, so the later note's start could not be dragged from the seam.
  Arranger clips follow the same rule.

## 70. First-run fixes: new clips play, Ctrl+D repeats on the bar, clips grow to hold new notes (QA 14 Oct, 19 Oct)

- **A new clip on a silent track starts launched.** In Clips mode, a clip made on a track that plays nothing
  (and has nothing queued) is launched at once: while stopped it waits for Play, while playing it starts on the
  launch grid. This is the same rule a song follows when it opens on each track's first clip. Before, drawing a
  clip and pressing Play played nothing until you found the slot's triangle. A track that already plays a clip
  keeps it.
- **Ctrl+D rounds the copy's shift to the bar or the beat.** The step is the bar when the selection is longer than
  half a bar, the beat when it is longer than half a beat, otherwise the snap grid (and never less than the grid).
  A one-bar phrase whose last note is a 1/16 now repeats on bar 2, not at 1.4.2 where that note ends.
- **Notes put past the end of a clip grow it, in whole bars.** When the clip's loop runs to its end, notes drawn,
  pasted, duplicated or moved past that end extend the loop and the clip to the bar that holds them, in the same
  undo step. A note that only rings past the end, or hangs a 1/32 past a bar line, adds no
  bar. Notes that were already past the end stay out when edited, and a loop that ends inside the clip is left
  alone: both were set on purpose. Clips without a loop already follow their notes.

## 71. First-run polish: clip names, plain operator words, bar.beat in the inspector, quieter warnings (QA 14 Oct, 19 Oct)

- **New clips are called "Clip N", numbered across the song.** "Track 1 1" read like a track name (and like
  "Track 11"). N is one past the highest "Clip N" in the song, so names stay unique across tracks. Recording and
  drawing on the timeline name clips the same way. Old songs keep their names.
- **Occurrence and Recurrence are "Only when…" and "Every … passes"** in the inspector and the step menu. The
  model and the file keep the old names.
- **The inspector writes a note's start as the ruler does (1.4.1), and its length in bars and beats** ("1 bar 2
  beats"). A start off the 1/16 grid gets a fourth number, the leftover ticks (1.2.1.120).
  Typing a start takes a position ("2.1.1", "2.3", "2"); +1 / -1 still move by beats. Typed numbers for start and
  length count beats of the time signature (eighths in 6/8), as the ruler does.
- **"Show the whole song" on the timeline reaches at least 16 bars.** A new song opened on bars 1–5 with labels
  every 1/8; now it opens on bars 1–17 and looks like a song. Zoom to fit with nothing selected does the same.
- **The amber "no output" mark shows only on tracks that have notes.** A fresh song showed it on all four tracks
  before anything was made. The inspector's Output row still says "None" with the hint for the selected track.
- **Zoom to fit in the piano roll keeps rows at least 12 px tall**, the height where note names show. In the
  in-panel editor an octave squeezed rows to 6–7 px lines. When the notes don't fit at that height, the view
  centres on their median pitch, where most of them are; the rest is a scroll away. In the full editor this only
  matters for clips spanning about three octaves or more.
- **The drum editor's header starts with the same clip chip as the piano roll** (name, length, and the menu with
  track, rename, loop, length, save and export), then Devices. Its own length button and plain title are gone,
  and with them double-click-to-rename on the title: Rename… is in the chip's menu, as in the piano roll.

## 72. A MIDI channel on every note, coloured, and a channel filter (Trello, 19 Oct)

- **Each note has a channel, 1–16, starting at 1.** One clip can hold several parts (bass on 2, chords on 1),
  and another track can pick one of them out: listen to the track, add a Note Filter set to that channel.
- **Setting it, for one note or many:**
  - right-click a note: **Channel ▸** lists 1–16 with their colours and a check on the selection's channel;
  - the inspector's **Channel** row (drag, or click and type; `+1` shifts each note by one channel);
  - drawing (Draw, Paint, step input) uses the selected notes' channel when they share one, else the channel of
    the last note clicked or drawn, the way length and velocity already follow the last note touched. So after
    putting a note on channel 2, drawing goes on in channel 2. There is no channel picker in the toolbar: the
    header is full, and this rule does its job.
  - "Select all notes on this channel" sits next to "Select all notes of this pitch".
- **Colours:** channel 1 is the track's colour, so songs that don't use channels look as before. Channel N steps
  around the 16-colour track ring from it, halving the gap each time (opposite, then the quarters, the eighths), so
  the first channels used are easy to tell apart. Velocity still sets brightness; the velocity lane's stems take
  the same colours; the inspector's Channel row shows a swatch.
- **Playback:** the channel rides with the note through the device chain (chords, arpeggios and echoes keep it)
  and into tracks that listen. The Note Filter gained **Channel: Any / 1–16**.
- **Recording:** notes from MIDI keep the channel they came in on. CV and the computer keyboard record on
  channel 1 (CV's poly channels are voices, not parts).
- **Export:** MIDI and DAWproject export gain **Use note channels** (off by default: notes go out on the track's
  channel as before). With MPE on, MPE picks the channels.
- Saved only when not 1 (`"ch"` in the note's extras), so older patches load unchanged.

## 73. Expression from MIDI input, and one switch to record (22 Oct)

Plan: `docs/design/EXPRESSION_INPUT.md`. Replaces the per-lane arm and the knob/CV "track lanes only" rule of §26.

- **MIDI input reads everything a keyboard sends** (`MidiReader`): poly aftertouch and MPE member channels go to the
  note's pressure, timbre and pitch curves; pitch bend, channel pressure and CCs are per-channel values. A
  controller that sends the MPE Configuration Message switches the input to MPE by itself.
- **Arming the track is the only switch.** Notes, expression, moved CCs and the track's knob and CV lanes all record
  into one take, where the notes land (launcher clip or timeline), as one undo step. Lanes lose their own arm.
- **No setup for controls:** bend becomes a "Pitch bend" clip lane added to V/OCT (±2 semitones); channel pressure
  a "Pressure" lane played on PRESS; any CC moved during the take its own lane on the next free AUTO channel.
  Untouched controls make no lane.
- **PRESS plays the larger** of the note's pressure and the channel pressure, so a keyboard that sends both is not
  doubled. Both stay stored apart.
- **Rest values:** bend, pressure and sustain return to 0 when no clip lane plays them.
- **Sustain is only a lane;** it does not lengthen notes.
- The note pitch curve grows to ±48 semitones (MPE's default). MPE notes record on channel 1.

## 74. Lanes show whether they record; the track arm is the switch (22 Oct)

Builds on §73. Mockup agreed 22 Oct.

- **The lane arm button is gone.** In its place a mark: red dot (records), amber "!" (its source is missing, with the
  reason on the header's second line), crossed circle ("Don't record this lane"), nothing (no source, or the track
  isn't armed). A lane you only draw has no source and shows nothing, so arming never fills headers with warnings.
- **Lane menu, "Recording":** Records from (a MIDI control / the mapped knob / AUTO REC input), Learn (the first MIDI
  control moved or knob touched), AUTO REC channel (free, default the lane's own), Record mode (knob and CV; choosing
  AUTO REC switches to Write), Don't record this lane. Clip lanes: a MIDI link and Don't record; knobs and AUTO REC
  are set on the track lane of the same output.
- **Where knob and CV takes land:** a launcher take writes the clip's lane on the same output (made from the track
  lane, without its knob mappings); a timeline take writes the track lane. All in the take's one undo step
  (`Recorder`, `RecordEvent::Kind::LaneValue`).
- **Starting from a knob:** the track menu's "Automate a knob: touch it in the rack" makes the lane, maps the knob and
  names the lane after it. Rack has no supported way to add items to other modules' knob menus, so not there.

## 75. Overdub takes stack; lanes for MIDI controls by name (22 Oct)

- **Timeline Overdub records a new clip stacked over what was there** (§32), which stays untouched: a take can be
  moved, muted or deleted on its own. Before, the old notes were copied into the take and the old clips cut around
  it. Replace still cuts. Launcher recording into a playing clip still adds to it pass by pass (a slot holds one
  clip).
- **Stacked clips' lanes: the clip on top wins, per AUTO channel** (replaces "the earlier one plays it" in §32).
  The engine reads every clip under the playhead, bottom to top (`Engine::lanesClips`), so a take with only a mod
  wheel lane doesn't silence the cutoff lane of the clip below. Modulate still moves around the track lane.
- **"Add automation lane" is one menu** (track header row, track menu, the lower pane's "Add clip lane"): Empty lane,
  Automate a knob (track lanes), MIDI control (pitch bend, pressure, common CCs by name, any CC by number). Records
  from offers the same list, so no controller is needed to set a lane up.

## 76. A CC records only into a lane you added (22 Oct)

Replaces "any CC moved during the take its own lane" in §73.

- **Why:** a MIDI file's setup (bank select, volume, pan, reverb, chorus, each sent once) and stray CCs from a
  keyboard took every AUTO channel, so the mod wheel had none left. Lanes you didn't ask for are clutter.
- **A CC records only where the track has a lane for it** (track lane, or a lane on one of its clips), added with
  Add automation lane → MIDI control. A take's new clip lane is a copy of that lane: its AUTO channel, range and
  name (`midiLaneOf`). A CC with no lane doesn't play live either; it no longer borrows a free AUTO channel.
- **Pitch bend and pressure still make their lanes by themselves.** They play into the voices, use no AUTO channel,
  and are part of how the notes sound.
- **After a take, a toast names the CCs moved with no lane, with an "Add lane" button** that adds track lanes for
  them. Once per recording per control. Bank select and channel mode messages (CC 0, 32, 120-127) are never
  reported and never get a lane (`isSetupControl`).
- **MIDI import keeps only CCs that move.** A CC that holds one value through the part is setup, not a performance.
  Bend and pressure are kept even with one value.
- Still 8 AUTO channels per track. A bank on Auto Out for channels 9-16 waits until someone needs it.

## 77. Timeline recording: Merge, Stack or Replace; Merge is the default (22 Oct)

Changes §75's "Timeline Overdub records a new clip stacked over what was there".

- **Why:** with stacking only, recording a mod wheel pass over notes you already have made a second clip holding
  just the lane, on top of the first.
- **Merge (default):** each note and lane value of a timeline take goes into the clip the top instance plays at
  that tick, at the clip time it plays there (offset, loop and stretch followed; `mergeIntoArrangement`), like a
  launcher loop overdub. What falls where no clip plays makes a new clip covering only that, on whole bars. A clip
  placed more than once shares the edit (it is one clip). One undo step per take or loop pass; input quantize is one
  more step across every clip it touched.
- **Stack** is the old Overdub, renamed so the menu says what happens. Saved settings reading "overdub" load as
  Stack. **Replace** is unchanged.
- Knob and AUTO REC lanes still go to the track lanes in every mode (§74).

## 78. MIDI controls go into the take's clip by themselves again (22 Oct)

Changes §76's "a CC records only into a lane you added".

- **A CC that moves during a take gets a lane in the clip the take goes into** (new launcher clip, overdubbed clip,
  timeline clip it merges into, Capture's clip). The track gets no lane. It takes a free AUTO channel, or copies a
  lane the track or another of its clips already has for that CC. While you play, it is heard on that free channel.
- **The junk stays out:** bank select and channel mode messages never; a CC with one value through the take (a
  sound change, fader positions sent on connect) makes no lane (`Recorder::filterControls`).
- **Setting "MIDI controls with no lane":** Add a lane in the clip (default) or Leave out. Leave out is §76: only
  lanes added by hand record, and the toast with "Add lane" names the rest.
- With every AUTO channel in use the CC is left out and a toast says so.
- Import keeps §76's rule (only moving CCs).

## 79. A track lane for a MIDI control records that control (23 Oct)

Refines §78.

- **A CC (or bend, pressure) that a lane of the track itself records goes into that track lane,** at the song
  position, in both Plays modes and for every kind of take, in the take's undo step (`Recorder::trackMidiLanes`).
  Before, the track lane only lent its channel to a new clip lane.
- **A lane in the clip being overdubbed comes first:** then the take goes there, as before.
- Capture still puts every control into its new clip (it has no song position).

## 80. Timeline takes cover exactly what was recorded (23 Oct)

- **Stack and Replace make a clip from exactly punch-in to punch-out** (each loop pass its own stretch), no longer
  rounded out to whole bars. Rounding made Replace cut notes in the same bars that nobody played over.
- Merge's new clip for notes where no clip plays starts on the bar line before the first of them and runs to the
  end of the last (15 Nov, issue #15). Starting on the first note put the clip's grid off the song's, so
  quantizing moved every note off the beat. It only fills a gap, so starting earlier cuts nothing. When a clip
  ends after that bar line, the new clip still starts on the bar but plays from where the other ends (an offset
  into itself), so it covers nothing and still quantizes to the song's beats.
- Launcher clips still round to whole bars, since they loop.
- **While a Replace take records, the armed track's timeline clips are silent** (notes and clip lanes; track lanes
  still play), since the take replaces them (`Engine::replacing`). Merge and Stack keep playing them.
- The red region of a timeline take starts at punch-in, where its clip will start.

## 81. The drum editor is the piano roll (24 Oct)

- **One editor for drum tracks.** The step grid, with its fixed width, is gone. A drum track's piano roll is the drum
  editor: lane headers in place of the keys, one row per lane in the
  lanes' order. It zooms and scrolls like the piano roll, past the end of the clip.
- **Drawing past the end grows the clip** to the end of that bar (the rule of §70), so a pattern gets longer by
  drawing into it.
- **It still looks like a step sequencer:** every step of each lane is a cell, beats shaded in turn, with a gap around
  each cell, as the step grid had (zoomed far out, beat bands).
- **Draw keeps the step feel:** a click toggles a hit, a drag paints hits along the path, a press on a hit removes
  the hits passed. Hits are one lane step long. With adaptive snap they land on the lane's own rate; a fixed snap
  draws finer.
- **Polymeter lanes** show where their own loop ends on their row and fade their repeats. The velocity lane edits
  the lane last clicked when nothing is selected, since hits of different lanes line up in time.
- **Lanes | Keys (G) stays:** the same piano roll shows a drum track's notes on the keys as plain notes, for free
  timing and long notes. It is a per-surface view setting (older patches' "drumSteps" choice carries over).
- Fold no longer applies to drum tracks: Lanes shows the lanes, and notes on no lane keep a row of their own.

## 82. Lane patterns repeat with no seam (24 Oct)

- **Euclidean and Fill every set the lane's length** to the pattern's (Euclid: steps, then hits; Fill every n: n
  steps, one hit) and clear the lane's old hits, from its loop start on, in one undo step. Writing such a pattern
  into a 16-step lane left a seam where it wrapped (every 3 over 16 hits step 16 and step 1 back to back).
- **A lane's own length counts whether or not the clip loops.** In a clip that doesn't loop, the lane repeats for
  as long as the clip plays: the whole timeline clip on the timeline, and the clip's length (or its last note when
  later) from the clips panel, where that clip then lasts its length, not only to its last note. Such a clip gets
  a length the clip chip shows and sets (1-16 bars), and the inspector shows the same; other clips without a loop
  still end at their last note.
- **Across the clip's loop the lane keeps counting** (unchanged): it drifts against the bar and comes back in line,
  with no seam.


## 83. A looping clip loops its whole lane cycle (24 Oct)

- **The loop is the lane cycle.** When a looping clip's drum track has a lane with its own length, the clip loops
  for the least common multiple of its loop and every such lane's length: the shortest stretch after which all the
  lanes start together again. A 1-bar clip with a 3-step lane loops 3 bars. So every pass plays the same, and the
  editor, the clip previews and the playhead show exactly what plays. Before, the lanes kept counting across a
  1-bar loop, so each pass sounded different from the one bar the editor showed.
- **The clip's length stays what was set.** Inside the cycle, the lanes that follow the clip and notes on no lane
  repeat on it, and so does the clip's automation. The clip chip and its length menu still show and set it.
- **The cycle is worked out, never saved.** The clip keeps its own loop; the cycle comes from it and the lane
  lengths each time. Undo needs nothing new, old patches play as they did, and setting every lane back to "Follow
  the clip" brings the old loop back.
- **The loop can't be moved or resized while it is a cycle.** The ruler draws it as an outline with a tooltip,
  and dragging it or "Loop to selection" does nothing. Turning the loop off still works.
- **No limit and no warning on long cycles, and nothing is stretched to fit.** The editor keeps its zoom; the
  repeats and the loop end are there when you scroll or play to them. Lanes of 3, 5 and 7 steps in a 1-bar clip
  loop 105 bars. Playback and drawing only visit the part that plays or shows, so a long cycle costs nothing extra.
  The panel's mini piano roll shows one clip length of the cycle at a time, the page the playhead is on.

## 84. A muted track's automation holds, like its muted lanes (31 Oct)

- **Muting a track silences its AUTO output the same way muting every lane would.** The engine takes no lanes
  (track lanes, clip lanes, modulator routes) from a track that `isAudible` denies: a channel with nothing
  playing holds its last value, and pitch bend and pressure rest at 0 V.
- **Solo works through the same flag**, so a track left out by a solo holds just the same, as it already did
  for notes. Knob lanes keep turning device knobs: they are the track's own device state, not its output.
- **Listening tracks still get notes**, not automation: the "muted track still feeds its listeners, like a MIDI
  send" rule is about notes only. A listener's own automation is its own.

Why: muting a track while its automation kept driving the patch sounded half-muted. Reported on GitHub as
issue #8.

Impact: `Engine::advanceAutomation` checks `tp.audible`; the manual's mute and automation sections say so.

## 85. Drum lanes: note-length gates and expression outputs (31 Oct)

- **A drum lane's output length is one of three modes.** "Trigger" (1 ms, the default), "Gate" of a fixed number of
  milliseconds, and "Note length": the gate is high for the hit's note's own length, so long and short notes in a
  lane sound different. The lane header shows a T / G / N letter before the output number. A held live note in
  "Note length" mode stays high until its note-off cuts the lane.
- **A drum hit's expression curves play on the lane's outputs, like a voice's.** Timbre and pressure play on Drum
  Out (0-10 V). Curves span the written note; after it they hold their last value until the lane's next hit, and a
  hit with no curve sets them back to 0 V. The engine keeps each lane's current values, so an edit (a snapshot
  swap) never resets them, and a trigger lane's curve keeps playing after its 1 ms gate. Only while a curve moves
  does the track run per sample.
- **A note-off ends only a "Note length" gate.** Triggers and fixed gates run their own length, so letting a key
  go early never shortens them.
- **Drum Out is a fixed 20 HP console** (1 Nov, picked from three mockups: this, a 12 HP core with an expression
  expander, and squeezing five rows into 18 HP). One mixer-style strip per lane output: a chip with the output's
  number in its lane's colour (the track's when the lane has none), the hit light, then five jacks: TRIG, VEL,
  PITCH, TIMBRE, PRESS. The rows are named once at the left instead of a letter in every strip. Jack tooltips name
  the lanes on that output ("Snare pitch"). New kits give each lane its own colour so the chips tell the strips
  apart. An expandable panel (a right-click toggle that resized the widget) was tried first and dropped: it rebuilt
  the widget at runtime, which fought Rack's ModuleWidget panel ownership.
- **Drum Out's PITCH is the hit's tuning, not the lane's note.** 0 V when the hit has no pitch, 1 V per octave away
  from it, for a drum module's tune input. The lane's note (36 for a kick) would read as about -2 V and detune the
  drum. The frame's `voct` keeps the lane's note plus the bend, for a drum track played through a Track Out;
  `tune` carries the bend alone.
- **The curves live in the snapshot**, so a snapshot swap re-finds a sounding lane's curves by clip and note ID,
  the same re-attachment voices use.

Why: drum clips allow any note length and pitch/timbre/pressure expressions, but until now the lane always fired a
trigger or a fixed gate and the expressions reached no output, so writing them had no effect. Reported by a user.

Impact: `DrumLane.gateFollowsNote` (saved as "gateNote"), `hitDrum` takes the chain note, `TrackFrame::tune`,
Drum Out gains PITCH, TIMBRE and PRESS outputs (appended after the old ones, so saved patches keep their cables).

## 86. Transpose's Semitones knob is ±24, and old songs keep their pitch (1 Nov)

- **Semitones goes from -24 to +24** (it was ±48); the Octaves knob covers the rest.
- **Knobs are saved as 0..1 of their range**, so the range change would have halved every saved transpose. Schema 6
  rescales on load: the value keeps its pitch, whole octaves past ±24 move to the Octaves knob, and lanes and
  modulations aimed at the knob are rescaled too (clamped to the new range).

Impact: `Song::kSchemaVersion` 6, `narrowTransposeSemitones` in Serialize.cpp.

## 87. Replacing the song asks in a dialog (2 Nov)

- **New song and Open project… ask "OK / Cancel" in a dialog** when the song has anything in it, the way Rack asks
  before it replaces a patch. With the untouched default song they act at once.
- A submenu with "New song anyway" was tried first and dropped: it turned one click into a hunt through a submenu
  every time, which the user found annoying.

Impact: `confirmReplace` in ProjectFile.cpp.

## 88. Drum hits take one value each, with curves on demand (1 Nov)

- **A hit's pitch, timbre or pressure is one value by default.** It is stored as a curve with a single point, so
  nothing new is saved and MIDI export already handles it. Read as one value, a curve gives its value where the hit
  starts, which is what a drum is heard with; setting a value on a shaped curve moves the whole curve.
- **On drum lanes the lower pane shows them as stems**, with the velocity lane's gestures. The drag is relative to
  where the value was, so the first click of a double-click edits nothing. Instrument tracks keep their curve lanes.
- **Double-clicking a stem zooms the lane onto that hit** (Back / Esc), where the curve editing of §63–66 works at
  full width. A one-step hit was too narrow to shape in place, and a trigger lane's curve still spans the written
  hit, which the header says.
- **Drum rows are lanes, not pitches,** so the grid no longer draws pitch curves at the row they reach (a kick bent
  +2 was drawn on the snare row), and grid presses never grab bend points there.
- **One pitch window** (±2 to ±48) serves stems and curves, so zooming onto a hit keeps the scale.

Why: a user asked for a quick way to set drum pitch, timbre and pressure as single values while keeping curves,
and a better way to enter them for drums that are only triggers.

Impact: `fields::Field::Bend / Timbre / Pressure`, `PianoRollView::drumValueField / curveFocus / pitchWindow`,
`EditorState::curveFocusNote`, ExpressionLane's zoomed mode, NoteGrid::drawHitValue.

## 89. A clip can have a colour of its own, picked on purpose (2 Nov)

- **Clips follow their track's colour by default**, as before. Right-click a clip (in its slot or on the timeline)
  for **Colour**: **Track colour** or one of the 16 colours. The colour belongs to the clip, so its slot and every
  timeline copy show it; on the timeline it applies to every selected clip, as one undo step.
- (Changed by §272: notes and curves take the clip's colour too.) Notes, lanes and ghosts keep the track's colour: the clip colour marks the container, so takes (record, overdub,
  play, erase) can be told apart at a glance without changing how a track reads.
- **Stored as "ownColor"**, not in the old "color": every clip still carries the colour it had before §34 made clips
  show their track's colour, and reusing that key would have brought those stale colours back in old songs.

Why: a user live-looping wants to colour-code record / play / overdub / erase clips on the timeline (Trello "Selected
USER FEEDBACK").

Impact: `Clip::ownColor`, `Clip::shownColor`, `clipActions::appendColorMenu`; DAWproject export uses it.

## 90. An empty slot's stop button can be taken away (2 Nov)

- **Each empty slot has a stop button by default**: launching its scene stops the track, as before. Right-click it,
  **Stop button**, to take it away: the slot draws blank, a click does nothing, and its scene leaves that track
  playing. A clip later put in the slot and taken out again keeps the choice.
- Saved as `false` in the track's slot list instead of `null`, so older versions read it as a plain empty slot.

Why: a user asked for the stop button on a slot to be optional (Trello "Selected USER FEEDBACK").

Impact: `ClipSlot::stop`, `SetSlotStop`, `TrackPlayback::keepsPlaying`, the scene case in `Engine::launch`.

## 91. Stacked timeline clips can change rows (2 Nov)

- **Right-click a stacked clip: Move up a row / Move down a row.** It swaps rows with the clips it overlaps in that
  row; every other clip on the track keeps the row it showed. One undo step.
- **Each instance has a layer** (0 by default, saved only when set): a stacking order, not a fixed row. Instances
  take the highest row free for their whole span, lower layers first, so with every layer at 0 the layout is the old
  one, and a clip moved away from the others goes back to the top instead of leaving empty rows.
- **The lowest row plays a shared AUTO channel.** The engine used to let the later clip win, which in the old layout
  is always the lower one, so existing songs sound the same; now moving a clip down a row also hands it the shared
  lanes. "Up" names the row on screen, not who wins, so the items say "a row".

Why: a user asked to move overlapping clips vertically to change their order (Trello "Selected USER FEEDBACK").

Impact: `ArrangerClip::layer`, `arrange::stackOf / canMoveInStack / moveInStack`, `InstanceLanes::row`,
`Engine::lanesClips` orders the clips under the playhead by row.

## 92. Swing on the usual scale, a 1/8 grid, and a Groove device (2 Nov)

- **Song swing shows as 50-75%** (50% straight, about 66% the triplet feel, 75% the hardest), typed or picked. The saved
  0..1 value already spanned exactly that, so old songs keep their feel with nothing converted.
- **Swing grid: 1/16 or 1/8** (saved as "swingGrid" when 1/8).
- **Groove device** (Swing 50-75%, Grid): swings one track by where each note was written. A track with a Groove that is
  on gets no song swing (`songSwingFor`), so it never swings twice; MIDI export with devices bypassed uses the song's.

Why: Trello "Swing: let's research properly"; proposal https://claude.ai/artifact/BAoN2Kis449NbmfhjLoyq7, options A and B.
- **Swing shows in the editor** (2 Nov, after trying it: "I don't hear or see any difference"). The engine was right,
  but the demo's beats are 1/8s, which don't move on the 1/16 grid, and nothing on screen showed swing. Now a note that
  swing moves gets a tick where it really starts (joined to its written start), and the piano roll's grid lines between
  beats are drawn swung; the drum grid's cells stay straight, as they are the steps hits snap to. Turning song swing
  on, or adding a Groove, picks the grid the notes need (`swingStepFor`): the one most off-beat notes sit on (first tried as "1/16 if any
  note is on an off-beat 1/16", but one busy hat part then kept a song of 1/8 beats from swinging at all).
- **The swing hints can be turned off** (2 Nov): "Show swing in the editor" in the swing menu (on by default) hides the
  ticks and draws the grid straight; swing still plays. It is a view setting, saved with the editor's layout, not
  with the song.

## 93. The Tessera panel's jacks on one 8 x 2 grid (2 Nov)

- **All 16 jacks share two rows and even columns.** Left: CLOCK RESET RUN over SCENE LAUNCH FILL, lined up under
  the buttons. Middle: V/OCT GATE over VEL AUTO in an outlined box titled RECORD. Right, on the output plate: CLOCK
  RESET RUN over EOC BAR CLICK, so the transport row mirrors the inputs.
- **The FILL jack moved** from under TEMPO, where it had no label and read as a tempo input, into the inputs.
- **Record inputs get an outline, not a plate** (`PanelArt::addGroupBox`): a filled plate means outputs.
- Jack IDs are unchanged, so saved cables stay on their jacks.

Why: the user found the old jack area messy (two plates of different sizes, inputs on a plate, uneven spacing).

## 94. Audio tracks and a mixer (2-3 Nov)

- **Tessera gets audio tracks, a mixer and a master**, built in phases (P0 decide, P1a a loop in time, P1b editing,
  P2a the rack round trip, P2b sends and sources, P3 record/bounce/export, P4 deeper). The full design is
  `docs/design/AUDIO_MIXER.md` (revision 7); its §12 lists every answer. This replaces DESIGN.md §1's non-goal "No
  audio recording, no audio clips" and its "no external dependencies": the libraries are in `vendor/` with their licences.
- **The first loop in an empty song sets the tempo.** Setup helpers ("Connect to Audio module", "Add a Track Out for
  this track", "Show in the rack") are each one Rack undo step.

Why: the user confirmed the whole design on 3 Nov ("let's start") after seven revisions and two reviews.

## 95. One Track Out for every track kind (2 Nov)

- **Track Out binds to any track and to the master.** It gains OUT L/R and IN L/R next to the note jacks. Jacks that do
  nothing for the bound track are drawn at about 35% and their tooltips say why. There is no separate audio output
  module. Drum Out gets one stereo kit IN; Auto Out doesn't change.
- New jacks are appended to the port lists, so saved cables stay on their jacks.

Why: the user's idea; one module to learn, and the same patching for every track.

## 96. Every source is mixed within its track (2 Nov)

- **A track's sound is all its sources mixed, always, each at its own level.** The clips are one source (the
  master's mix is its source); every Track Out IN is another. Nothing switches: arming, cables or an effect loop never
  turn a source off or replace another. For a pure insert, turn Clips down to −∞.
- **A level and a Use box per source**, shown only when needed (two sources or more, or one that is off or not at
  0 dB). A new second source plays at once, with a toast. One output port patched into two INs counts once.

Why: the user: "it should be mixed within that track. PERIOD." Rules that worked out a job from the cables were
rejected as hard to predict.

## 97. No effect track kind: any track receives sends (2 Nov)

- **A "reverb track" is an ordinary track** the user named Reverb. No effect-track name, helper or shortcut.
- A dim **+** on each strip adds a send to any track (tracks that would make a loop are greyed). A receiving track
  shows **← 3**; clicking it turns every fader into its send (Show sends). Receiving strips get an OUT meter; the
  inspector has a Sends section. Sends leave on OUT and come back on IN; with nothing on OUT, an amber "Sends go
  nowhere". Solo follows the sends.

Why: the user asked for an argument for a separate kind and none held up.

## 98. Audio tracks never layer; overlaps crossfade (2 Nov)

- Two audio clips on one track never play on top of each other. Where they overlap, Tessera crossfades them
  automatically.

Why: the user's answer; an audio track is one stream, like a tape track.

## 99. The mixer: a third pane, levels in the track headers, a Master row (2 Nov)

- **The mixer is a third pane** under the notes pane, folded to a tab; F4 maximises it.
- **Volume and pan also sit in the track headers** (layout A), and a thin **Master** row sits at the bottom of the song
  pane.
- **Tracks that make no sound show no level controls**, so Tessera looks as it does today until audio reaches a track.
  Hidden values are kept.
- "Follow the selected track" stays; in that mode Track Out's audio jacks are dim.

Why: the user's answers; the mixer must not clutter a MIDI-only song.

## 100. Levels: 0 dB = 10 V, a metronome on MAIN only (2 Nov)

- **0 dB means 10 V everywhere**: MAIN, Track Out OUT and IN, meters. Only the level of imported files stays open (5 V
  for now), to be decided by ear before release.
- **A metronome** (Off / Count-in only / While recording / Always) plays on MAIN only: never on OUT, in bounces,
  exports or stems. The CLICK jack keeps its trigger.

Why: the review's recommendation, which the user took.

## 101. Time stretching: Signalsmith Stretch only, pitch by resampling (2-3 Nov)

- **One `TimeStretcher` interface** (`src/audio/TimeStretcher.hpp`) with one adapter, Signalsmith Stretch 1.4.0
  (MIT), in `src/audio/stretch/`. Nothing outside the adapter includes the library's header, so another library could
  replace it later without other code changing.
- **Signalsmith Stretch is the only library.** The user picked it after a blind listening test against Rubber Band
  (https://claude.ai/artifact/PFYRHnkf9JGJaff1ABcgw3): 8 sounds x 6 changes, loudness-matched. Tally 18 Signalsmith,
  17 Rubber Band, 13 the same; Signalsmith won the drum loop 6-0, Rubber Band the bass and full mix 5-1. Signalsmith also
  renders about 4x faster (0.3 s against 1.2 s per 8-second clip) and keeps clicks on the beat within 0.5 ms; Rubber
  Band puts them 2.5 ms early at 1.33x.
- **A library only changes length. Pitch is done by stretching by ratio x pitch factor, then resampling** with
  libsamplerate's best sinc (`src/audio/Resample.hpp`). For Voice, the stretch moves formants the other way so a voice
  keeps its character. Notes land within 1 cent, down to 55 Hz.
- **Rubber Band is removed** (3 Nov, the user's call): its code, its adapter, the Makefile's `STRETCHERS` switch and
  the planned Settings ▸ Audio engine picker are gone. Only one library ships, so there is nothing to pick.
- `tests/stretch_tests.cpp` holds the checks a stretcher must pass (length, pitch, clicks on the beat within 1 ms,
  short sounds, silence, the same output twice, cancel).

Why: Signalsmith's own pitch shifting tuned low notes 15-25 cents sharp, which is audible on bass. The user chose
stretch-then-resample (2 Nov), Signalsmith (3 Nov), and then to keep only Signalsmith: one library is less code to
build and ship, and its MIT licence fits any product.

## 102. Audio files live in patch storage; a paste copies them from the source (3 Nov)

Checked in a hidden Rack 2.6 with a probe module, and in Rack's source:

| Action | The module's storage folder |
|---|---|
| Save and reload | kept: packed into the .vcv |
| Duplicate | copied by Rack |
| Copy and paste (onto a module, or as a new one) | not copied: the paste starts with an empty folder |
| Delete, then undo | kept, unless the patch was saved in between (save and quit delete folders of removed modules) |
| Two Tesseras | one folder each |

- Tessera saves its own module id in its data. **After a paste, Tessera copies the files it needs from the source
  module's folder**, found by that id and the file's content hash, while that folder still exists. A pasted module has
  no id while its data is read, so the copy happens when the module is added.
- **Anything still missing shows as "Missing file"** with Find…. No shared cache outside the patch.

Why: the user picked the spec's approach over a shared cache that would cost disk space and need a clean-up.

## 103. MAIN on the Tessera panel: 26 HP, a ninth jack column (3 Nov)

- **The panel grows from 24 to 26 HP.** MAIN L over MAIN R become a ninth column of the jack grid (13 mm on, like
  every jack) at the right end of the output plate, set apart by a thin line, with a two-bar level meter at the edge.
  The display grows with the panel and TEMPO moves 8 mm right.
- An amber dot shows while the master has sound but MAIN has no cable. A saved patch pushes the module to Tessera's
  right aside once, on load, the way the in-panel editor already does.

Why: the user picked option A of the mockup (https://claude.ai/artifact/YNyhpxzcvtYPW6XDEwSt6B). The 8 x 2 grid (§93)
has no free spot, and squeezing MAIN beside FILL left no room for a meter.

## 104. Recording takes the INs; bounce has three lengths (2 Nov)

- **Recording captures a track's INs**, never its clips. **Bounce captures the whole sound** at IN, before the fader.
- **Bounce length**: the selected clips, a selected area, or "until silent" (below −60 dB for a second, at most 8 bars
  after the last note), each offered only when it applies.

Why: the user's answers.

## 105. Audio performance budgets (2 Nov)

- **A song with no sound costs what it costs today.** 16 busy audio tracks stay under 1% of one core, 64 under 3%.
- A flat mix plan built on the UI thread, fixed memory, per-block maths, return slots on separate cache lines, and a
  benchmark test that fails above budget (`AUDIO_MIXER.md` §8.8).

Why: the user: "PAY ATTENTION TO PERFORMANCE". Tessera shares Rack's audio thread with every other module.

## 106. Audio Phase 1a as built (3 Nov)

Choices made while building the first audio phase (docs/design/AUDIO_MIXER.md §11, Phase 1a):

- **An audio clip is a `Clip` with an `audio` part** (`std::optional<AudioContent>`), not a separate kind field: one
  source of truth. Audio clips have no notes. Normalize keeps clips on tracks of their kind.
- **Off clips store their length in clip ticks at the clip tempo.** That is the same as a length in source frames (the
  clip tempo is fixed for the clip), and keeps one representation for every audio clip. The timeline draws and
  hit-tests an Off clip at `length × song tempo ÷ clip tempo`; the engine plays it at its own speed.
- **Decoding**: dr_wav (WAV and AIFF, with the "acid" tempo chunk), dr_flac, dr_mp3, vendored in `vendor/dr_libs`. Files up
  to a minute are decoded at drop time, so their full tempo guess (onsets, one-shot, sound type) is ready before the
  first sound; longer files load on a worker.
- **Tempo guess**: the onset curve is 30 ms windows every 5 ms, loudness and brightness rises; an onset counts from
  about 5 dB (a steady chord's ripple stays below). The tempo comes from autocorrelation, then a straight-line fit
  through the onsets; a loop's length tempo wins when the onsets agree with it within 4% (or its double or half).
- **Playback**: the player reads prepared buffers (the file at Rack's rate) or a whole-file stretched render. Exact
  speeds copy samples; other speeds use the 16-tap sinc reader. Every jump inside a clip (loop seam, seek, render
  switch) crossfades; a seam with no audio after it dips 2 ms each side instead. Where an edge fade and a seam dip
  meet, the lower counts. A block of 32 samples with nothing happening skips the per-sample bookkeeping: 16 playing
  tracks cost about 1.5% of a core.
- **Pan is a constant-power balance** on the track's stereo sound: centre leaves both sides at 1.
- **Renders are kept per (source, length factor, pitch, sound type)** at Rack's rate; the nearest ready one stands in.
  Spare renders above 512 MB go, least recently wanted first.
- **Buffers a snapshot drops stay one more second** in the next snapshots, so fades reading them finish; a voice whose
  buffer a new snapshot doesn't hold is dropped (only after a long audio stall).
- **Patch storage**: files are stored as `audio/<8 hex of hash>-<name>`. Loading a patch removes unreferenced files only
  when there is nothing to undo, so undoing a delete or a paste never loses audio.
- **Project files carry audio in a folder beside them** ("Song audio" for "Song.tessera"); opening copies the files
  back. The project file stays plain JSON.
- **No mixer at all when nothing makes sound.** The spec folds the mixer to a tab; with no audio tracks it is hidden, so
  Tessera looks and behaves as before audio, and no existing screenshot changed. The user agreed (3 Nov): with no
  audio tracks and no inputs, a mixer makes no sense.
- **The tempo badge for Off clips reads "own speed"**: the UI fonts have no lock symbol.
- **The Master row sits under "+ Add track"**, in the scrolled list, not pinned to the bottom: pinned, it would hide
  the last track's header while that track's lane still showed beside it. A click on its name opens the mixer.
- **The big badge is text only**: "92 BPM · 2 bars · Stretch ▾" on just-dropped timeline clips, for as long as they
  are what is selected, and only where the clip is wide enough. "Keep 120 BPM" stays in the toast, which already
  has a button for it. Launcher slots are too small for it and keep the short form.
- **Not yet in 1a**: Tab cycling to the mixer, crossfade handles and curve dots, the audio editor: all built in
  Phase 1b (§107).

Why: built to the spec; these are the places it left open or where the code suggested a simpler way.

## 107. Audio Phase 1b as built (3 Nov)

- **Reverse plays a reversed copy of the file.** The store makes it on its loader thread the first time a reversed
  clip asks, and drops it when no clip plays that file reversed. The player reads it forwards like any buffer, so
  seams, loops and crossfades need no second code path. A reversed Stretch clip is stretched from the reversed file.
  Cost: the file's memory twice while a clip plays it reversed.
- **Normalise** sets the clip gain so the loudest sample of the clip's window reaches the file's full scale (the
  import level, 5 V), read from the waveform cache.
- **Pitch** (semitones and cents) shows only for Stretch clips: Repitch and Off clips change pitch with their speed.
- **Replace file** keeps place, length, gain, follow tempo, sound type and fades; the clip plays the new file from its
  start at the new file's guessed tempo. The old file stays until Remove unused audio.
- **The audio overlap rule** (`arrange::settleAudio`) runs whether Stack is on or off; audio tracks never stack and
  always draw on one row. A clip dropped inside another splits it; each part reaches 1/32 note (at most a quarter of
  the dropped clip) into it, so both seams crossfade. Where three would sound, the earliest stops where the third
  starts; if the earliest is the one being dragged, the third starts later instead. The rule works on stored lengths,
  so an Off clip at a song tempo other than its own can still overlap a third clip a little (one-shots rarely do).
- **Crossfade handle**: dragging right makes it longer, left shorter, both clips moving evenly; it snaps to the grid
  beyond one step. The X's curve dot bends both sides together.
- **Trims of a clip that doesn't loop stop at the file's start and end**, saying so in the readout. No bright tick.
- **The audio editor has one ruler**, the clip's beats and bars: for Stretch and Repitch clips the song's bars fall on
  the same lines. Beat 1's flag drags like the window (a slip). A click in the ruler plays the song from that point of
  the clip's selected (or first) timeline copy; a launcher-only clip says so instead. Not built yet: the Slice tool,
  fades and gain in the editor. Dropped: dim copies of a loop's repeats after the window. In file time the file's
  own audio sits there, so copies would cover it, and the timeline already shows the repeats.
- **Glue on audio** joins only the parts of one clip that lie end to end, each playing on from the last (a split
  undone); they become one instance of that clip. Anything else says why and does nothing: gluing other audio needs
  rendering (Phase 3).
- **Split (Ctrl+E) is not nudged to a zero crossing.** A tick is about 25 samples at 120 BPM, so the nudge could only
  land near one, and every clip edge already gets a 2 ms fade: a split never clicks.
- **The mixer is a pane** (`Pane::Mixer`) like the song and notes: the same maximize button, focus ring, Tab (while it
  is open) and Shift+Tab. F4 stays as a direct key. With the mixer focused only keys that work everywhere act. A
  patch saved with the old mixer-only maximise flag opens with the mixer maximized.

## 108. Audio Phase 2a: the buses first (3 Nov)

- **The return bus** (`ReturnBus`, in `src/engine/AudioBus.hpp`) lives inside the output bus, so output modules reach
  it through the handoff they already have. 128 slots, one per module, claimed on the UI thread. A module writes
  {sample, track, L, R} into buffer n & 1; Tessera reads (n − 1) & 1 and uses a slot only when its sample and track
  match, so module order never matters and a missing, bypassed or removed module drops out. NaN or infinity reads as
  silence.
- **Audio OUT** is an array on the output bus, one stereo sample per track slot plus the master's, stamped only on
  samples where the audio player ran: without audio, OUT reads silence instead of a stale sample.
- **The player writes OUT and mixes returns** at the point §8.4 gives: a track's OUT is its clips before the fader;
  its returns join before the fader at 0 dB; the master's OUT is the mix before the master fader, then the master's
  own returns join. One sample of latency each way. A muted (or soloed-away) track's clips fade out of OUT over the
  same 32 samples as its fader, so its effect stops too without a click (§4.5).
- **The mix plan** (`MixPlan`) says which return slots feed which track and each track's bus slot; any track with a
  return makes sound and joins the audio snapshot (`makesSound`). The mixer and the track headers find a track's
  meter by its place in the last snapshot (`soundIndex`). A change of plan rebuilds the snapshot.
- **Wired to Track Out and Drum Out** (§110, §111).

## 109. Fader and pan automation (3 Nov)

- **Two more lane kinds**, `LaneDrive::Volume` and `LaneDrive::Pan`, played at their own engine slots after pitch
  and pressure. A lane's value 0..1 is the fader's travel (the mixer's curve, now in the model: `faderPosOfDb`) or
  pan from hard left to hard right. With no such lane playing, the strip's own setting applies.
- **The audio player reads them at each 32-sample block**, so automation ramps like a fader move; a control held
  in a drag wins over its lane. The player publishes what it plays, so the mixer and the track rows move with it.
- **A ring in the lane's colour** marks a control that has a lane, playing or not.
- **Not built yet**: writing a fader move into the lane while the track is armed (§7.3); master automation; fader
  and pan lanes for note tracks whose sound comes back on IN (they wait for the IN jacks).

## 110. Track Out with an audio section (3 Nov)

- **The user picked option A** of the panel mockup (https://claude.ai/artifact/6DdGVAETuSucSDk7wknADk), after first
  picking B (8 HP): Track Out stays **6 HP**, the note jacks and AUTO on one plate, an **AUDIO** plate below with OUT
  L/R over IN L/R and the IN light between IN L and IN R. The display is 18 mm tall (was 30) and note rows sit 13.2 mm
  apart (were 16). Saved patches keep their places and cables: the new ports come after the old ones.
- **Binding**: any track kind and the master (listed last in the Track menu, "M" on the screen). A new Track Out
  takes the selected track when nothing plays it, else the first note track without an output; never an audio track
  or the master unless it is the selected one.
- **Each Track Out holds its own return slot** on its Tessera's bus, claimed on the UI thread when its source is
  found and released when it goes or changes source. Tessera's mix plan lists the slots whose IN has a cable.
- **IN**: one side patched feeds both; a poly cable is summed; following the editor's selection turns OUT and IN off;
  bypass never routes IN to OUT. The light is green while audio arrives (a peak that falls slowly), red above 10 V.
- **Dim jacks** are drawn by a veil over the jack and its label in the plate's colour, so the cached panel art stays
  as it is; a cable on a dim jack gets an amber ring; tooltips say why. AUTO is never dim. OUT on a note track is dim
  until sends exist (Phase 2b).

## 111. Drum Out: an IN per lane and a kit audio block (3 Nov)

- **The user chose** (mockup https://claude.ai/artifact/49LUhQWoBuDcwVaDiqKEDV, after one stereo kit IN seemed too
  little and several Drum Outs per kit too many): a **mono IN in every lane strip** (option A's columns, not the
  transposed rows) and a **kit OUT L/R and IN L/R** like Track Out's audio section. Still 20 HP: the display is
  narrower, the AUDIO block sits beside it, the lane rows are 9.7 mm apart, the poly row moved down 4 mm.
- **Sources and returns**: the lane INs are the track's own sound, so they go into its OUT (the kit OUT); the kit IN
  is a return and joins after OUT, so an effect loop never feeds back. The mix plan marks each slot (`source`), and
  a Drum Out holds two return slots: its lane INs summed (mono, in the middle) and its kit IN.
- **Each lane IN has its own level and pan** (§112).
- A Track Out bound to a drum track no longer dims OUT: it carries the lane INs. Strips fed by IN say "IN" where
  audio tracks say "Clips".

## 112. Drum lane strips (3 Nov)

- **The user wanted a level and pan per drum lane IN.** They live on the drum track (`Track::drumInputs`, one per
  Drum Out output 1–8), saved only when not at 0 dB / centre, each change one undo step (`setDrumInput`).
- **The Drum Out applies them** before it mixes the lanes into its source slot: the UI thread hands it each lane's
  gains (or what a mixer drag holds), the audio thread ramps toward them over about 5 ms and measures each lane's
  level after its fader and pan. Tessera still gets one stereo source per Drum Out, so the player and the mix plan are
  unchanged.
- **In the mixer**, every lane with a cable gets a 40 px strip right after its drum track's strip: the lane's colour
  and name, pan, fader, meter, level. Same gestures as the big strips; lanes aren't part of the track selection, so a
  multi-strip fader drag never moves them. No mute, solo or automation per lane yet.

## 113. Track Out states, the source chip and Add a Track Out (3 Nov)

- **Display states** (spec §8.1): "Track deleted" in amber (was "Track missing" in red), with IN ignored and the IN
  light amber while a cable still brings audio; "Tessera bypassed" when its Tessera is bypassed; "No source" as before.
- **Add a Track Out for this track** (§8.2) places a Track Out (a Drum Out for a drum track) in the first free space
  right of Tessera, bound to the track or the master, as one Rack undo step, its screen flashing. Besides the strip's
  source chip (the spec's place), it is in the track menu, and a click on a row's amber "no output" jack runs it:
  that jack is where a missing module is first noticed.
- **Show in the rack** came forward from Phase 2b, since the chip menu already lists the modules: it scrolls the rack
  to the module at the same zoom and flashes its screen.
- **The source chip** says "IN · Track Out" / "IN · Drum Out", "2 sources" (an audio track with IN too; the sources
  list itself stays in 2b), "Missing file", or **"Bypassed"** in amber: "Track Out bypassed" doesn't fit a 64 px
  strip, so the chip menu names the bypassed module.
- **The panel editor's transport and Full editor** sit in the maximised mixer's tab, which grows to 22 px there and
  keeps room for them; before, they were drawn over its label and readout.

## 114. Recording fader and pan moves (3 Nov)

- **A Volume or Pan lane records the track's own control** (§7.3): on an armed, recording track, a drag of the fader
  (mixer or level bar) or pan writes into the lane through the same take as knob lanes (§73-74), in the lane's
  record mode (Touch by default). It reads the control only while the mouse holds it; let go, and the lane plays.
- **A hold names the control it holds** (`AudioPlayer::kHoldVolume` / `kHoldPan`). Before, a pan drag also held the
  fader at its strip value, which froze a playing Volume lane during the drag.

## 115. Master automation (3 Nov)

- **The user chose the order**: tracks, then the **Master row with its lane under it**, then "+ Add track" at the
  very end (the Master row used to sit under "+ Add track"). The Master row is now a row of the track list
  (`TrackRow::Kind::Master`), so its lane is drawn and edited like any other.
- **One Volume lane** (`MasterChannel::automation`, saved with the master; normalize drops anything else). It is
  added from the Master level bar's or the Master fader's "Automate in the timeline", and a lanes arrow beside
  "Master" shows or hides it. There is no add-lane row and no recording: the master has no arm.
- **The audio player plays it**, reading the lane at the song position each 32-sample block (the master isn't an
  engine track); a drag of the master fader wins, a muted lane gives the fader back.

## 116. Phase 2b, sources as built (3 Nov)

- **Level and Use** (spec §7.8): `SourceLevel` on an audio track (`Track::clips`) and on the master
  (`MasterChannel::mix`), song edits (`setSongSource`); on a Track Out or Drum Out in its patch data ("level",
  "use"), a Rack undo step. A module's setting scales everything it brings in (IN, and a Drum Out's lane INs) before
  the return bus, ramped over 5 ms; Clips and Mix are scaled in the player. Drags play through holds.
- **The list** opens from the strip's source chip whenever it is needed (two sources, or one off or not at 0 dB):
  per source a Use tick, a live meter, a Rack Level slider (the mixer's fader taper) and Show in the rack. The chip
  reads "2 sources" (no ▾: the fonts lack it) or "No source in use".
- **Names**: one module of a kind is "Track Out"; several are numbered by place in the rack (top row first, left to
  right).
- **Counted once** compares the output port on each Track Out's IN L (or IN R) among the track's sources; the later
  one in rack order adds nothing (its gain is 0) and shows no level.
- **The toast** has one button, "Use only the new one" (the toast holds one action; the chip is where the list
  is). It fires when a track's counted sources grow past one; loading a patch never fires it.
- **The Track Out screen** shows "IN OFF" or "IN -6.0 dB" in place of the Tessera's name: the screen is too narrow
  for both.

## 117. Phase 2b, sends as built (3 Nov)

- **Model**: `Track::sends` ({to, dB, before the fader}), saved only when there are some; `addSend`, `setSend`,
  `removeSend`, `whyNoSend` (self, repeat, "Would feed back into …"), `sendOrder`, `sendersTo`
  (`src/model/Sends.hpp`). Normalize drops sends to missing tracks, repeats and anything that closes a loop.
  Deleting tracks removes the sends to them in the same undo step.
- **Player**: the audio snapshot lists tracks senders first, so each send lands in its receiver's OUT the same
  sample (a fixed send bus, at most 16 sends per track). A track's own sound, what comes back on IN, and its
  sends each pass through one ramp, so mute and solo never click. A track that receives sends makes sound.
- **Mute and solo** as the spec says (§4.5): mute stops a track's sound and sends; a muted receiver's OUT still
  carries what it is sent. Solo: tracks a soloed track sends to stay heard but their own sound is off; tracks
  that feed a soloed track keep sending but aren't heard dry.
- **Strip**: "← N" under the name, a knob per send (two letters of the target in its colour, "pre"), a dim "+" in a
  fixed spot; every strip keeps the same room for sends so faders stay level. **Show sends**: band with × and
  "Esc to go back", hollow caps in the target colour, "send -15.5 dB", "pre" toggle beside the fader, master and
  loop strips dimmed, 120 ms glide, Esc leaves it first (before clearing the selection), folding the mixer leaves
  it. Not saved.
- **"No OUT cable"** replaces the spec's "Sends go nowhere": that does not fit a 64 px chip.
- **Also built (3 Nov, later)**: the inspector's SENDS section (rows open the knob's menu; a level bar there was
  left out: one menu, one place to drag, the knob); Send lanes (`LaneDrive::Send` + `sendTo`, played by the audio
  player like the master's lane, recorded from a knob or Show sends drag while armed, a ring on the knob); in Show
  sends each strip's meter shows its send. The menus live in `sendActions` for the mixer and the inspector.

## 118. The mixer shares the lower pane (3 Nov)

- **The user**: the mixer as a third pane under the notes was "a bit unusable"; they switch between the two and
  never need both in view, and the app should have the same window language everywhere. A full UX overhaul comes
  later; this is the minimal fix.
- The lower pane (`DetailPane`) shows the notes (or audio editor) **or** the mixer. A **Notes | Mixer** switch at the
  left of its header, shown once something makes sound; F4 switches (`Action::ToggleMixer`, was "maximise the
  mixer"). `ViewState::mixerOpen` now means "the lower pane shows the mixer".
- The mixer's header is the pane header: the pane's maximise button, splitter, focus ring and Tab. Gone: the
  folded tab, its height drag, its own maximise and `Pane::Mixer` as a focus or maximised pane (older saves load
  into the lower pane). While the mixer shows, only keys that work everywhere act (no note keys).
- Leaving the mixer (Notes, F4) leaves Show sends.

## 119. Phase 3: the metronome and audio recording (3 Nov)

- **Metronome** (spec §8.5): Record ▾ Metronome Off / Count-in only / While recording / Always, and a level
  (-24..0 dB, default -12). A 25 ms sine click (1760 Hz on the bar, 1320 Hz otherwise) added to MAIN after the
  player, so it never reaches OUT, taps, bounces or exports.
- **Capture path**: the audio player has 24 **taps** (a track's IN, its sound before the fader, its stem after the
  fader as heard, or the master). A tap waits for its start (playing, recording for takes, a song tick), copies into
  a `FrameRing` (5 s, sized on the UI thread), and ends on its end tick, a stop, recording ending or a jump back (a
  loop wrap). A `CaptureWriter` thread writes the rings to WAV (32-bit float, or 24-bit with TPDF dither for
  exports) at V/10, keeps a coarse waveform, and makes no file for a capture that got no sound.
- **Recording**: each armed audio track keeps a tap on its IN. A finished pass becomes a clip through the import
  path (source at 10 V per full scale, clip tempo = song tempo, Stretch, no loop): on the timeline at the take's
  start, moved earlier by 2 samples (Tessera's own delay) + the recording offset + the track's latency, or in the
  first empty slot while the launcher plays. Takes finishing together are one undo step. A loop wrap ends a pass,
  so each pass is a clip and the overlap rules settle them. The live take draws as a red box with its waveform.
- An armed audio track no longer takes notes into the note recorder.
- A loaded patch's output modules find their Tessera over the first frames: the "N sources now" toast waits 1.5 s.

## 120. Bounce as built (3 Nov)

- **The dialog is a menu** (Rack's own): Length choices as check items that keep it open, Mute the original
  afterwards, an estimate that follows the choice, Bounce. From the track menu, an audio or note clip's menu on
  the timeline, and Ctrl+B (the selected track). Only tracks that make sound offer it.
- **It runs on the timeline**: Plays switches to Timeline for the bounce and back after. The playhead jumps a bar
  early and plays; the tap (the track's sound before its fader) is armed once the jump happened, and the result is
  placed by the tick the tap really started at, moved back by Tessera's 2 samples and the track's latency.
- **Until silent** watches the tap's level once past the end: below -60 dB for a second, or 8 bars on.
- **Progress** is a toast with Cancel, renewed each frame, in both editors (there is no progress strip in the panel
  editor's transport). Stop before the end cancels.
- The result is one undo step: the new track (named "<track> (bounce)", a looping clip unless until silent) and
  the original's mute.

## 121. Export audio as built (3 Nov)

- **A menu dialog** like Bounce: what it will play (it follows Plays: the song from bar 1 to the last clip's end,
  rounded up to the bar, or the loop; with the clips, from now until Stop), the master or the master and stems, 24-bit
  (TPDF dither) or 32-bit float, then Export… asks where to save. The last choice is kept while Rack runs.
- Stems are every track that makes sound after its fader as heard ("<file> - <track>.wav"); muted tracks are left
  out and counted in the result toast. Mute and solo are not locked during an export (the spec asked for it); a
  change is heard in the file, like any edit.
- **On the timeline the taps arm at once** with `startWithin`: a tap starts only within 64 samples after its start
  tick, so it starts exactly at the jump to the start and never at the old playhead. Verified: 8 bars at 112 BPM
  gave 17.143 s, exactly.
- Stopping the timeline before the end cancels and deletes the files; with the clips, Stop finishes the file.

## 122. Phase 3 finished: offset, latency, the Audio files list, glue across files (3 Nov)

- **Recording offset** (`RecordSettings::recordOffsetSamples`): Record ▾ Recording offset shows it in ms, Measure it,
  type ms, None. **Measuring**: four clicks on CLICK, 0.3 s apart, each timed by the player from that sample until the
  first armed audio track's IN goes above 1 V (a second at most); the middle two averaged, less Tessera's own 2
  samples. A straight cable from CLICK into IN measures 0 ms.
- **Track latency** (`Track::latencySamples`, saved when not 0) is typed in the mixer strip's name menu; it is not
  yet used for delay compensation while playing (Phase 4).
- **The Audio files list** is a menu, not a window (the coming UX overhaul may make it one): per file the facts, Find
  file… (missing), Select its clips; the total and Remove unused audio.
- **Glue across files**: when the usual glue can't join the selected audio clips, they are rendered (one track's
  clips only, at 0 dB, no fader, sends or lanes) by a private engine and player on a worker thread into one WAV,
  imported in their place: the old instances go and the new clip lands at the first one's start, one undo step.
  Stretched clips render through the render cache when ready, else the varispeed reader.

## 123. Phase 4: transients, Split at transients, Make triggers (3 Nov)

- **Transients** (`findTransients`) are the onset curve's peaks: above a floor (35% of the loudest at the default
  sensitivity) and 1.8 times the 0.2 s average around them, local maxima within 20 ms, at least 60 ms apart. The
  start is padded with the curve's window so a hit at frame 0 is found and none shows early. Computed with the
  waveform when a file loads (`SourceStatus::transients`, file frames).
- **`hitTicks`** puts them on the timeline for one instance: its window, offset, loop passes (a looping clip plays
  its loop from its start) and an Off clip's speed. Reversed clips have none yet.
- **Split at transients** splits left to right, each time the right part, skipping a 1/128 note at the start.
- **Make triggers from audio**: a new drum track right under the audio track, named "<track> triggers", given a
  "Hits" lane (pitch 36, output 1) when it has none, and one clip spanning the instance with a 1/32 note per hit;
  velocity from the waveform's peak in the 20 ms after the hit against the loudest hit (at least 20%). One undo step.
  Only from the timeline for now (no slot version).

## 124. FLAC export (3 Nov)

- Rack ships no FLAC encoder, so Tessera has a small one (`FlacWriter`): 24-bit, 4096-frame blocks, fixed
  second-order prediction, Rice codes with 5-bit parameters in one partition, frame CRCs, no MD5 (allowed by the
  format). Tested lossless by reading back with dr_flac. Exports offer "24-bit FLAC" beside the two WAV formats,
  with the same dither as 24-bit WAV; stems take the export's extension. Recordings stay 32-bit float WAV.

## 125. DAWproject export of audio (3 Nov)

- Audio tracks export with `contentType="audio"`, a Volume (linear) and Pan (normalized). Each timeline instance is
  a Clip (time, duration in song beats, playStart = its offset, loop, fades in beats) holding Warps from clip beats to
  file seconds at the clip tempo: two Warp points, the clip's start and end; algorithm "stretch" or "repitch". Every
  source's file goes in the zip as "audio/<name>" (repeated names numbered), read from patch storage.
- Not yet: audio launcher clips, reverse, clip gain, pitch shift.

## 126. Automatic delay compensation (3 Nov)

- Every track that makes sound waits (latest latency − its own) samples after its fader, before the master: a
  delay line per bus slot (the slot never moves, so reordering tracks never mixes up the lines), 8192 samples at most
  (about 170 ms at 48 kHz). The lines (4 MB) are made once, on the UI thread, the first time a snapshot needs them.
  Stems are taken after the delay, so exported stems line up too. Sends leave before it.

## 127. Group strips (3 Nov)

- `TrackGroup` gets a `channel` (level, pan) and `mute`, saved when not default; `setGroupChannel`, `setGroupMute`.
  No new track kind (the spec). A group with a track that makes sound gets a strip after its last such track; its
  tracks go into its bus after their faders (and delay compensation) instead of the master.
- The strip: name and colour, "Group · N", pan, M (no solo: solo stays per track), fader, meter, level, "→ Master".
  Holds use the group's ID like a track's. In Show sends groups step back like the master. No group automation
  lanes yet.

## 128. Warp markers (4 Nov)

- `AudioContent::warps`: (clip tick, source frame), both rising. With markers, the file position at a tick comes from
  them (`warpedFrame`, inverse `warpedTick`), at the clip tempo past the first and last; sourceStart only matters
  without markers. Reversed clips ignore them.
- **Playback**: a warped clip always asks for a render, made **straight**: each piece between markers stretched at its
  own ratio (Signalsmith, one stretcher per piece) so render frame (startFrame + tick × framesPerTick) × factor plays
  that tick, and the player's render formula is unchanged. The render key carries the markers (prepared frames),
  startFrame and framesPerTick; a stand-in render must have the same markers. Until it is ready the player reads the
  prepared buffer through the markers (pitch follows the speed there, like tape).
- **Editor**: double-click a hit (nearest transient within 12 px) pins it to the nearest 1/16 (Alt: where it is); the
  first marker also pins tick 0 where it is. Drag a marker: its tick moves in 1/16 steps (Alt: free), between its
  neighbours. Right-click: remove one, or all. Double-click the ruler fits the view (it used to be any empty space).
  With markers, window, edge and tempo drags are off. **Clip menu**: Pin every hit to the nearest 1/16
  (`quantizeAudio`, a marker per hit from the transients) and Remove warp markers. Hit detection follows warps.

## 129. Takes and comping (4 Nov)

- `AudioContent::takes`: the other takes of a clip (source + sourceStart); the clip's own content is take 1.
  `ArrangerClip::take` picks what a timeline copy plays (-1 take 1, k `takes[k]`); `takeContent` makes that content.
  Takes play without the clip's warp markers. Comping is split + a take per part: no comp lanes, no layers.
- **Recording**: in Stack mode, a timeline take whose start is within 1/32 of a beat of an audio clip's start (offset
  0, not reversed, clip tempo = song tempo) becomes that clip's next take, from the frame at the clip's start, and
  that copy plays it: one undo step. Anything else becomes a new clip as before.
- **Clip menu** ▸ Take: pick per copy, or "Every copy plays this take". Title shows "take N" when a clip has takes.
- Takes count as in use (Remove unused audio, the Audio files list), export to DAWproject as the picked file, and
  drive hits for Split at transients. Glue without rendering needs one take for all parts, so a comp glues by
  rendering. The audio editor still shows take 1. (§148 moves the take choice into the clip.)

## 130. Reverse keeps a split clip's cuts (5 Nov, Trello "Reverse of a sliced clip doesn't keep the cuts")

- A reversed clip plays clip tick u from the end of its window, so the parts of a split clip (copies of one clip at
  different offsets) swapped their audio. `reverseAudio` flips the clip and mirrors every copy's offset
  (o → length − o − n) in the same undo step: each part plays its own audio backwards, in place. Copies that wrap
  round a loop (or a loop that isn't the whole clip) keep their offsets.

## 131. Playheads: a source device, channels and a Track Out picker (29 Oct, first version)

Numbered 94 on the playheads branch, which grew alongside the audio branch's §94–130; renumbered when the two
were merged (5 Nov).

Design: `docs/design/PLAYHEADS.md`.

- **One Playheads device per track, always first.** It holds the playheads; each is a set of knobs (ParamRef kind
  Playhead), so modulators and lanes reach them like device knobs. The chain doesn't run it: the engine reads the
  clip through it instead of the clip's own playhead.
- **A playhead's place is a pure function of the time since the clip started** (`model/Playheads`): sweeps through the
  clip with exact positions at wraps, turns and repeats, so a window of any size plays the same notes. Going
  backward a note plays at its end. Ping-pong doesn't replay the note at a turn.
- **Rows became chips.** The device strip is 128 px tall, so a Playheads card shows its playheads as chips and the
  selected one's knobs in the card's knob row, instead of one row of knobs per playhead.
- **Bend shapes always rise** (Ease in, Ease out, Ease in-out, Swing, Stairs). Bounce and Elastic, which would run time
  backwards inside a cycle, are left out; a reverse or drawn path does that job.
- **A playhead channel sends the voices it needs** (30 Oct). Its block size is still an estimate (the clip's biggest
  chord, times rules per device), which overshoots: a Notes: Highest bass got 3, an Echo 9. Instead of measuring
  ahead, the count comes from playing: a playhead channel's notes take its first free voice (not round-robin), the
  allocator remembers the most voices each channel has needed, and a Track Out sends only those (on All, packed as
  before). It grows during playback and resets on stop. Tracks without playheads are unchanged.
- **Playing with playheads live never cuts the others** (30 Oct). Muting or unmuting a playhead used to rebuild the
  voice blocks without it, shifting every block after it, so the other playheads' sounding notes stopped. Muted
  playheads now keep their block (the layout, and the voice count sent, stay put), and when the layout does change
  (a playhead added, removed or moved, an Echo needing more), each channel's sounding voices move to its new block
  with their note, and what the engine keeps per voice moves along.
- **A segment no longer moves when a note is added** (2 Nov). A playhead without a segment of its own read a clip
  that doesn't loop up to its last note, so drawing a note past it stretched the segment (and a last note ending
  before the bar line made the segment end there too). It now reads the clip's loop range, which notes don't move;
  only a clip with no loop range at all falls back to its last note. Looping clips are unchanged. One rule,
  `playheadSpan`, serves the engine, MIDI export, the ruler's segments and the piano roll.
- **Curve spaces the repeats; one REPEAT block** (2 Nov). The bend (Ease in, Ease out, Ease in-out, Swing, Stairs)
  worked in the engine with no control. A trial used a dropdown, an Amount knob and a cycle; a second a "Feel" cell
  with its own lower-pane editor. Both were dropped: the amount ("weight") confused, and a separate editor was too
  much for one setting. The user's rule: 8 repeats over 8 seconds come one a second when straight; the Curve changes
  that spacing and nothing else. So the Curve always spans one repeat group (Piece × Times), keeping the group's
  length and its first hit, and does nothing without Repeat. It is one list of ready shapes with the strength in
  the name (Ease in soft / Ease in / Ease in hard = t², t³, t⁴), each drawn beside its name; no amount, no cycle.
  The card groups its settings as MOVE (Rate, Direction) and REPEAT, a block that draws where one group's hits land
  (dots where they would land straight) over Piece × Times and Curve (picked from three mockups: Curve beside Rate
  with its own rate, Curve as a third Repeat cell, this block). "Repeat" became **Piece** inside it. The old Bend
  amount and cycle knobs stay in the list, unread. With Follows playhead a note lasts until the next repeat.
- **Direction, Repeat and Times take curves; Notes moves to More** (2 Nov). Repeat was one dropdown for its piece
  size and its times, so neither could have a curve; they are now two controls, Piece (a choice) and Times (a number),
  each with the underlined name that opens its curve. Direction keeps its dropdown (it also holds the step orders);
  its name opens a curve on the direction alone, so a curve never picks a step order. Notes is set once per
  playhead, so it moved into More and freed the cell (Trello).
- **Repeated pieces all retrigger and get the same length** (2 Nov). Moving from one repeated piece to the next is a
  retrigger boundary too, not only jumping back for another pass. Before, the last pass of a piece rang on into the
  next piece, so it lasted twice as long and a straight bass line sounded swung (Trello). Each piece now has equal
  timing.
- **Timeline playheads read ahead** (30 Oct). On the timeline the playheads read on every sample, which made one track
  cost several percent of a core. They now read a control block ahead in song ticks and queue what they find, like a
  launched clip's playheads, never past the song loop's end; an edit (which clears the queue) or a jump reads again
  from the song's place. A Track Out with 16 voices or fewer on All copies them in one go again.
- **A note lasts while its playhead is on it** (30 Oct). Length defaulted to "As written", so at ½× a note stopped
  halfway while the playhead still swept across it: the picture and the sound disagreed. "Follows playhead" is now the
  default, and songs saved as schema 6 (only this branch wrote it; 2.0.5 then released schema 6 for Transpose, §86, whose songs have
  no playheads) switch their As written playheads to it. The Playheads device is schema 7.
- **A note's curves keep pace with the playhead** (2 Nov). Pitch, timbre and pressure curves played over the note's
  written length, so at ½× a bend finished halfway across the note while the playhead was still on it (Trello "the
  timing in the sound doesn't match what I see"). A curve now plays at the speed of the playhead that read the note,
  taken when the note starts, for voices and drum lanes alike. It still runs from the note's start to its end, also
  for a playhead going backwards.
- **The editor draws playheads where the engine has them** (2 Nov). The piano roll worked each playhead's place out
  from its saved settings, so a Curve or modulator on Rate (or Start) moved the sound but not the line (Trello). The
  engine now hands each playhead's place to the editor with the clip's own status, a few times a millisecond; the
  settings are only the fallback while it isn't reading. The time map still draws the planned path.
- **Each playhead channel has its own voices** (30 Oct). Playheads shared one set of at most 16 voices, so a busy one
  (an Echo in its chain) took voices from the others and cut their notes. Now a track with playheads holds a block of
  voices per channel (Auto for that playhead, or the fixed count, up to 16 each; past 64 in all the biggest shrink, so every channel
  keeps voices of its own), and a note only
  steals inside its block. A Track Out on one channel sends that block. On All, more than 16 voices are packed into
  16: sticky (a voice returns to its last poly channel when free), the first playheads first (one may take a channel
  from a voice later in the order, never earlier); what doesn't fit isn't sent. Chosen over fixed blocks, which waste
  channels while a playhead rests, and over plain packing, which moves playheads around.
- **Pitch and loudness leave the playhead** (30 Oct). Octave, Steps and Velocity duplicated the Transpose and Velocity
  devices, which a playhead's own chain already holds. They are gone from the card; on load, a playhead that set
  them gets those devices at the start of its chain, and curves and lanes on Octave and Steps move to the Transpose
  (velocity curves are dropped: the Velocity device has no plain offset). Ghosts read the chain's Transposes.
- **Retrigger on a jump** (30 Oct). A jump (repeat, wrap, order step, restart, drawn step; not a ping-pong turn)
  used to start only notes beginning where it landed and let the sounding one ring, so a repeat over a long note was
  silent. Now, by default, a note's length is cut at its playhead's next jump and the notes it lands inside play
  again for what is left of them: a stutter. "Let ring" keeps the old way. The cut is worked out when the note
  starts (the path is known ahead), so nothing in the device chain has to be stopped later.
- **A Curve runs with the song** (30 Oct). Its timing was Sync, Rate (Hz), Restart and Per pass, which overlapped and
  confused. Now one bar sets its length on the grid and one switch says what it counts in: Time or Passes. The old
  knobs stay stored (the list only grows) but are not read; free-running speed in Hz is the LFO's job.
- **The piano roll is a canvas for playheads** (29 Oct). A segment is a place on the piano roll, counted from its
  start, not from the clip's loop: it can sit past the clip's end and reads the notes written there; empty space is
  silent. The clip's loop only gives a new segment its first place. **Start and Offset are no longer read**: a
  playhead begins at its segment's start, and a round is two segments a beat apart.
- **New playheads start where their segment starts.** They first started a beat apart for an instant canon, but a
  playhead starting later than its segment read as a fault: the segment alone says where a new playhead reads.
- **Channels, not outputs per playhead.** Each playhead tags its notes with a channel; each voice remembers its note's
  channel (`TrackFrame::part`); a Track Out plays All or one channel. A filtered Track Out keeps the track's voice
  count and holds a voice's last values while another channel uses it, so voices never move between cables (the
  design's voice groups per channel can come later).
- **Timeline and export** (added the same day): each timeline clip restarts the playheads from where it begins the
  clip, slower when stretched. MIDI export with devices applied reads the clips with the same code, from the knobs'
  saved values (no modulation or knob lanes on playhead settings in the file yet).
- **Branches** (added the same day): branch devices run as the first stages of the track's chain, each marked with
  its playhead's place (a "lane"); a note carries the lane of the playhead that read it and skips other lanes'
  stages. So one chain and one message queue per track still serve every branch. The strip shows only the selected
  playhead's branch, on a band in its colour; branch cards can't be dragged (their own modulators came later, §203).
- **Rate is applied before bend, and the engine counts each playhead's own time** (added the same day): a bend cycle
  is counted in the playhead's time, and the engine adds up rate × time sample by sample, so a modulated or
  automated Rate changes speed from where the playhead is. A jump (launch, seek, restart, a new timeline clip)
  starts the count again from the pure formula. Lines in the editor and MIDI export use the pure formula.
- **Drum lane cycles, operators and curves** (added the same day): the region is the clip's whole span (its lane
  cycle); the pattern and each lane with its own length are folded onto their own period, so polymeter survives
  every playhead. Notes playheads play run through note operators; a playhead's pass is its own time over its
  region, with its place mixed in, so two playheads make their own chance choices.
- **Drum Out picker** (added the same day): each drum lane output remembers the channel of its last hit
  (`TrackFrame::part`); a Drum Out on one channel sends only those hits and holds the lane's velocity otherwise.
  An output shows "nothing" for a channel only when its track has playheads and none plays there.
- **Start marks on the ruler** (added the same day): each playhead's start is a triangle in its colour on the piano
  roll's loop strip, dragged to set its Start knob in one undo step. Region edges aren't dragged there yet.
- **Time map and drawn paths** (added the same day): a lower-pane choice (lowerLane = kTimeMapLane) with one row per
  playhead; across is time since the clip started, so rate shows as slope. A drawn path is a list of AutoPoints in
  the playhead's own time over its Path cycle (two knobs appended to the table); between points the place moves
  one way, so sweeps stay exact, and a hit's time is found by halving. "Draw this path" samples the settings every
  1/16, keeps only the corners and picks the shortest cycle covering the clip. Offset, start, repeat, bend and
  direction don't apply to a drawn path. Path points are their own small editor here, not the automation editor
  (its lane menus are about AUTO outputs and recording, which a path doesn't have).
- **Note motion** (added the same day): motion groups live in the clip (up to 8), notes point at one by ID, and
  the knobs are ParamRef kind Motion. Steps and Ramp get a "Per pass" switch; a per-pass modulator is left out of
  motion knobs as it runs and added when a note starts, at that note's pass (a playhead's own pass). Time only
  delays (0 to 1 bar), so notes never need to be read ahead. Export applies the knobs plus per-pass modulators;
  other modulation of motion knobs isn't in the file yet. No moving ghost of a note is drawn yet.
- **Redesign after trying it** (30 Oct, agreed on canvas board J): the Playheads card shows one row of the settings
  reached for every few seconds (Rate, Direction, Repeat, Octave, Steps, Notes, Velocity, Channel, More); defaults
  draw faint. Direction merges direction and step order; Repeat merges size and times; Bend and Start left the row
  (a curve on Rate bends; the start is a tick in the segment). The segment is its own row on top of the ruler, with
  ▶ ◀ handles. Any setting can have a curve (its own length, repeating), opened from the knob's label in the lower
  pane. Pitch moved into the playhead (octave, key steps, lowest/highest notes, invert, velocity), reversing §4.3 of
  the design: bass and melody from one piano roll.
- **On/off and the branch look** (30 Oct, board K): the dot on a playhead's chip is its on/off switch (hollow when
  off; Alt-click solos), and Shift+M toggles the shown playhead (plain M already mutes tracks). The coloured band
  behind a playhead's own devices is gone: each of those cards gets a 3 px cap in the playhead's colour and its dot
  in the title, so every card sits the same way in the strip.
- **Vsync** (30 Oct): Rack opens its window with vsync off and never sets it again, so a module-menu switch can turn
  it on with glfwSwapInterval(1) from the UI thread. It is a plugin-wide setting (it changes the whole window), off
  by default, kept in the plugin settings next to the colour scheme.
- **Curves are modulators** (30 Oct, board K): the per-setting playhead curves became a Curve modulator type, an
  editable LFO: points over one cycle of `length` ticks (kept on the modulator, not a knob, so the cycle bar can set
  any length), Sync / Rate / Restart knobs with the LFO's timing, bipolar around 0.5 ("no change"). Clicking a
  playhead knob's label opens a pending curve; the first point adds a track Curve modulator routed to that setting
  (animateWithCurve, one undo step). A setting with more than 7 steps gets amount 7/span so its rows stay drawable.
  Old songs' playhead curves load as Curve modulators with amount 1 (values remapped, so they play the same). The
  playheads read synced Curve modulators at the time they read the clip (Snapshot PlayheadPlayback::exact): the knob
  table runs a block behind and the playheads a block ahead, so a step drawn on a bar line would miss that bar's
  first note otherwise. MIDI export applies modulators on playhead settings that depend on the song position only.
  "Bend while a note sounds" is not built: playhead settings apply when a note starts. An automation lane used as a
  modulator ("Lane…") is left for later.
- **Moved notes in the piano roll** (30 Oct): for the shown playhead, render::heardPitches works out the pitch of each
  note's first hit over one pass from the clip's start (modulators taken at song tick = clip time), cached by song
  revision. Moved notes are drawn again at their played pitch in the playhead's colour; the written note keeps its
  place (it is what you edit) and gets a dashed outline.
- **Motion becomes a device** (30 Oct, board L): a clip's motion groups became the Motion device type (Pitch, Time,
  Length, Velocity, In key; a colour). A note points at its Motion device by ID (Note::motion is a DeviceId), so notes
  of any clip on the track can share one. Old groups load as Motion devices with the group's ID, after the Playheads
  device, where they used to act; routes to "motion" knobs read as device knobs. The inspector keeps one line (which
  Motion the notes move with); the knobs live on the card. In the chain it is a device like Humanize (ChainNote carries
  the note's motion ID); "Per pass" modulators reach its knobs per note through Context::passKnob.
- **Before Playheads** (30 Oct): Motion is the only device allowed before Playheads, and a new one goes there. Its
  notes leave the playheads' main list for a list of their own (ClipPlayback::motions; export does the same), which
  the playheads cross shifted by the device's Time for the clip's pass: a whole group shifts together, so the list
  stays sorted and nothing is rebuilt while playing. Pitch, length and velocity apply as the note is read; chord roles
  (Lowest/Highest) stay as written. Such a Motion device is not in the chain.
- **Per pass curves** (30 Oct): a Curve gets a "Per pass" knob (appended): one value per pass of a note (per bar
  without one), kPassTicks of drawing per pass; the editor then lays passes across the pane instead of following the
  piano roll's time, and draws steps.
- **Knob names open curves on every device card**, not only on the Playheads card.
- **Curves you can aim** (31 Oct, canvas board U; Trello "impossible to control a note where I want it"). A curve's
  first route to a setting (mods::drawnRoute) turns it all the way and has no amount (setRouteAmount refuses it, the
  popover says "as drawn"): one row is one step of the setting, over everything it can reach, and the curve adds to
  the knob. The 7/span weight (curveAmount) is gone. A Curve has a `length` (1/16 to 256 bars) and a segment
  [segmentStart, segmentEnd) that plays, round and round from when its track's clip started (Clock::sinceClip:
  launched, or the timeline clip under the song; a song modulator, or no clip, counts from the song's start). Points
  past the end are kept. Points are Step (Hold) or Ramp (Linear), switched by right-click; a new point copies the
  kind before it. Time | Passes is gone: a playhead's clip loop repeats nothing, so a per-pass curve under playheads
  only played its first pass; the Motion drift per pass stays with Steps (Drift per pass). The pane zooms and
  scrolls on its own, opens with the segment's start under the clip's start, and its row labels sit in the keys'
  column. Curves are read for the end of the control block and used in it (as knob lanes are), so a step drawn
  where a note starts reaches that note; before, every modulator was a block late. Old songs: a curve saved without
  a segment is drawn at full scale (its first route's amount folded into the points, other routes rescaled), with
  the segment the whole length; one that counted passes becomes a Per pass Steps modulator with its values.
- **Picked curve points** (1 Nov). The curve pane edits a picked set of points, not one at a time. Click picks (a
  press on a picked point keeps the set, and a drag moves every picked point by the same delta, clamped between the
  unpicked neighbours and to the reachable rows); Shift+click toggles one in or out; a drag from empty space picks
  the points a box touches (Shift adds), while a plain click there still adds a point (ClickOrDrag). The header's
  Step | Ramp make every picked point that kind in one undo step, with the picked count between them; a point's
  right-click menu picks it first, then acts on the picked. The pane's height drags from its top edge
  (ViewState::curveHeight, per view, 0 = the default) and a × closes it back to the note lane. Dragging the segment
  past the drawing's end grows Length with it, so the segment is never stuck at the end.

## 132. Playheads: On is a setting, finer choices, and their own look on the timeline (5 Nov)

Numbered 95 on the playheads branch.

From the Trello list "Playheads Feedback" (#135 to #137) and the user's notes on the same day.

- **Turning a playhead off stops it at once** (Trello #135: "the current gate continues"). It used to stop reading
  only, so the note it was playing rang to its end, and an Echo in its own chain kept repeating. The engine now
  remembers which playhead started each voice and each drum lane's last hit (`TrackState::voiceReader`,
  `laneReader`, numbered by place and renumbered by ID when playheads are added or removed before it); turning one off releases those voices and cuts those drum gates, and drops its waiting notes (read
  ahead, delayed by operators) and its On and Echo messages in the chain (`Chain::dropLane`; ends stay, so nothing
  waits for a note that never ends). The others play on. An off playhead still runs its own time, so turned on again
  it is where it would have been and plays what it reaches next, not the note it cut.
- **On is a setting, not a switch of its own.** The playhead's `mute` flag became the appended knob `kOn` (a toggle,
  on by default), so curves, other modulators and knob lanes reach it like Rate: a playhead can come in for bars 5
  to 8 only. The chip's dot, Shift+M and the chip menu's **On** set it (one undo step, "Turn Bass off"); the dot and
  the card show it as it plays now (`TesseraModule::liveKnob`). The engine reads it where the playheads read, a
  control block at a time (the knob table with the exact curves), so a curve switches it within a block; a snapshot
  swap stops a playhead that is off as set at once unless something moves its On (`onIsDriven`), so editing while a
  lane holds it on never cuts it. Solo stays a switch (listening, not music) and counts the playheads on as set.
  Voice counts count off playheads too (a curve may turn one on; switching never moves the others' voices). Songs
  saved with `"mute": true` load with On off. MIDI export reads On where it reads the other settings and cuts the
  notes a playhead plays where it turns off. Echoes still to come from its own chain are dropped by the engine but not
  by export yet.
- **The card shows On first in MOVE** (MOVE is "whether and how it travels": On, Rate, Direction), drawn as a switch
  with its name underlined like the other settings, so the curve is one click away. The chip menu adds **Switch it on
  and off in time…**; every rarer setting under More gets **Draw a curve for it** and **Automate or modulate…**;
  right-clicking the segment on the ruler offers curves on its start and length (the segment moving or growing as the
  song plays), their lanes, and **Follow the clip's loop**. Every playhead setting can now move in time from where it
  is shown.
- **Finer choices; schema 8** (Trello #136: "1/32, the multiplier, same for repeats and the other knobs"). Rate goes
  from 1/32x to 32x with thirds, dotted speeds and fives; Piece from 1/64 to 4 bars with triplet (T) and dotted (D)
  sizes; Order step 1/32 to 2 bars with triplets; Fixed length 1/64 to 2 bars with triplets and dotted; Path cycle
  1/4 bar to 64 bars. Each list runs short to long, so a curve walks through it in order (appending at the end would
  have kept saved values but made curves jump from 32x to 1/32x). A choice is saved as 0..1 of its list, so songs
  before schema 8 are remapped by name on load (`growPlayheadChoices`): the settings, lanes on them, a curve drawn in
  one (each point keeps reaching the same choice from the setting as set) and other modulators' amounts (their reach
  from the setting as set). Times stays 2 to 16.
- **A Curve modulator opens no popover** (Trello #137: clicking it opened the dialog and the lower pane together, and
  the dialog had to be closed by hand). A Curve has no settings of its own (its length and segment are over the
  drawing), so its row now only shows or hides its drawing; the popover's other parts moved into the curve pane's top
  row as **Moves ▾** (what it moves, each to remove; Map to more knobs; CV out…), and its row's right-click menu adds
  Show its curve and CV out…. A new Curve from the browser opens the same way. Other modulators keep their popover.
- **A clip read by playheads draws where they go, not its notes** (the user: "doesn't make sense to display the
  notes since what is playing is different"). On the timeline and in launcher slots it gets fine diagonal lines (the
  ground of a clip its playheads decide) and one band per playhead with its path in its colour, the time map's
  picture in miniature: across is time (on the timeline, as each clip restarts its playheads and stretches them),
  up is the place in its segment. Paths come from the settings as set, so curves on them play but aren't drawn there
  (the time map draws the same). Off playheads draw faint. Chosen over a plain background or the notes dimmed: the
  paths say at a glance that the clip is played by playheads, how many, and how they move. The stripe mark stays.

## 133. Output module slugs and names without the "Tessera" prefix (5 Nov)

VCV's library review asked for the redundant plugin name to come out of the module slugs and names, since
a module is already identified by its plugin. So `TesseraTrackOut`/`TesseraDrumOut`/`TesseraAutoOut` became
`TrackOut`/`DrumOut`/`AutoOut`, and the display names became "Track Out"/"Drum Out"/"Auto Out" — in
`plugin.json` and in the `createModel` calls, which must match the manifest or Rack refuses to load the plugin.

Why: the library displays a module as "<plugin> <name>", so the old names read as "Tessera Tessera Track Out".

Impact: patches saved before this change lose their Track Out, Drum Out and Auto Out modules (the main
Tessera module kept its slug). The plugin was not yet in the library, so no user patches exist.

## 134. The flagship module is "Roll"; "Tessera" stays the plugin and brand name (7 Nov)

VCV's library review (issue #989) reopened the plugin because the plugin slug and name matched the main
module's slug and name: the library and Rack's browser would show "Tessera Tessera". Instead of renaming
the plugin, the main module is renamed to **Roll** (the piano roll), in `plugin.json` and in its
`createModel` call. The plugin slug, name and brand stay "Tessera"; Track Out, Drum Out and Auto Out keep
their names. The browser now shows "Tessera > Roll", like "Audible Instruments > Braids".

Why: "Tessera" stays the brand that future modules can live under, and the module gets a name that says
what it is.

Impact: the `brand` field is what Rack's browser shows as the brand prefix; the VCV Library site prefixes
modules with the plugin *name*. Both read fine now. Patches saved before this change lose their main
module (its slug changed from `Tessera` to `Roll`); the plugin was not yet in the library, so no user
patches exist. The song-title default in MIDI/DAWproject export stays "Tessera" (the product name);
instance-name fallbacks and the panel title follow the module name.

## 135. Small editor and menu changes (9 Nov)

- **Vsync is gone.** The module-menu switch did nothing the user could see.
- **Editor size moved** from the module's right-click menu to the full editor's Roll menu, where its effect can be seen.
- **Clicking any clip leaves the mixer** and shows that clip. The tab reads "Audio" when an audio track is selected.
- **Whole-number device knobs snap** while dragged, so the knob shows the value that plays.
- **A new timeline opens on bar 1**, even when the song doesn't fit in the view.

## 136. Copies are independent by default (9 Nov)

This replaces "Linked by default" in the timeline section.

- **Ctrl/Cmd+drag, Ctrl/Cmd+D and Paste make independent copies.** Ctrl/Cmd+Alt+drag makes a linked one. A clip dragged
  between the clips panel and the timeline stays linked, as before.
- **Link identical clips** (a track's menu) links the timeline clips on that track that play the same thing. Names and
  colours don't count.
- **Every cut of an audio clip gives each piece its own clip**, so changing one leaves the others alone: Split, Split at
  transients, a clip dropped inside another, Delete range, Delete time and Insert silence. A piece of a linked clip
  leaves the link too, and the other copies keep the clip. Glue compares what the pieces play, so pieces with the same
  settings still rejoin.

## 137. A bounce shows its track from the start, and Stop keeps it (9 Nov)

- **The new track is made when the bounce starts**, with the recording growing on it like a take. Undo takes away the
  track and its clip in one step.
- **Stop keeps what was played so far**, on the bounce message and the transport alike. Undo discards it.
- **Only the bounced track plays during a bounce**, so nothing else reaches the effects patched after it. This is a
  copy of the song given to the engine: the song's own solo and mute never change, so a save during a bounce is safe. With **Selected clips**, the track's other clips are silent too.
- **A track that makes sound opens tall enough for its level line**, which shows from 40 px. A height the user set
  stays, even when it is shorter.

## 138. Audio and notes stay apart (9 Nov)

- **Clips only go on tracks of their own kind**: moving, copying, pasting and dragging to a slot all stop at the wrong
  kind. Note clips can't be created on an audio track.
- **Menus show what fits the track.** An audio track has no Input, Record from (notes), MIDI channel, Create clip or
  Import MIDI items. A note track's Input lists only note and drum tracks.
- An audio track can still take sound from a note track that makes sound: that is audio, not notes.

## 139. Bounce notes; Record is for what comes from outside (9 Nov)

- **Record takes what comes from outside; Bounce sends a track or clip to another track.** So Record from has no
  "Another track" entry. Card "record from another track" is met by Bounce.
- **Notes bounce is instant**, from the code MIDI export uses: nothing has to play, and clips you didn't select stay out.
- **One clip on a new track**, no devices, each playhead on its own channel, or one playhead alone. A panel clip lands in
  the same scene on the new track. There is no "mute afterwards": that is for the audio bounce.
- **Automation:** lanes on device and playhead knobs are baked into the notes. Lanes on AUTO jacks are copied to the new
  track, one per jack, sampled with clip lanes combined; a panel clip keeps its own lanes. Copies don't take over the
  other modules' knobs that the source lane maps.
- **Limit:** it can't capture live moves (knobs turned or clips launched while playing).

## 140. Roll IN and the 30 HP panel (9 Nov)

- **Roll is 30 HP**, with IN L and R as a third column in the RECORD box, on the same even grid. Old patches widen to 30 HP
  and may overlap the module beside Roll.
- **The meter sits about 3 mm clear of the MAIN jacks.**
- **An audio track records its Track Out IN or Roll IN** (Record from). Roll IN is heard while armed with monitoring on.

## 141. Every input of a track has its own strip (9 Nov)

Replaces the list behind "2 sources" for tracks, and the "turn Clips down for a pure insert" note in §96.

- **A track with two or more inputs shows a narrow strip for each**, with fader, pan, mute, solo and meter. Its own strip is
  the master amount.
- **OUT takes the clips before their Level.** The Clips strip changes what is heard directly, so an effect keeps
  playing with the dry sound off.
- **Solo on an input plays it alone and solos its track**, as one undo step.
- **Below 200 px tall the mixer uses knob strips**, so every track still fits.

## 142. Playhead bands, Note Repeat, recording another track (9 Nov)

- **A timeline clip read by playheads shows one band per playhead**, with a block wherever that playhead is over a note.
  When the bands would be too thin, the path lines stay.
- **Note Repeat** is its own device, because repeating a held chord should be easy to find. It replays every note at its
  Rate for as long as the note lasts.
- **An audio track can also record another track or the master mix**, before its fader, alongside Track Out IN and Roll IN.

## 143. Bounce notes equals recording the track (9 Nov)

Replaces the Automation line of §139.

- **As it plays matches what recording the track's outputs would capture**: pitch, gate, velocity at each note's own moment. Checked
  against the engine on a real song: same notes, gates within a tick.
- **Curves, lanes and song-following modulators count on every route**: Motion before Playheads, Motion in the chain, playhead settings
  and the Playheads device. Curves in the chain are read for the block they play in, as in the engine.
- **Other signals come along**: each note's bend, timbre and pressure curves, pitch bend and pressure lanes, and curves sent to AUTO
  jacks (sampled, with a lane made when the jack had none).
- **Limit:** free-running and note-following modulators can't be worked out without playing (§139).

## 144. The two editors show the same thing (9 Nov)

Changes §15, where each surface kept its own views.

- **Shared by the full editor and the panel editor:** what is open (device strip, lower pane and curve, note lane, mixer, drum view, Show
  sends, selected device, playhead and modulator), the panes (maximised pane, splitter, focus, inspector, wide clips), zoom and scroll (timeline, notes, curve pane), track and lane heights, folded groups and
  open automation lanes.
- **One editor drives, the other copies:** the full editor while it is open, else the panel. Two editors moving one view would fight, since
  each fits and follows for its own width. So only the one in use fits a clip or follows the playhead.
- **The notes view stays centred on the same rows** when the heights differ.
- **Per editor, because the windows differ:** sizes in pixels: header width, clips width, mixer and curve pane height.
- **One default track height, 48 px.** The panel used to start at 24 px.
- **Old patches:** the full editor's views win; devices open in either stay open.
- **A curve belongs to the track it was opened on:** selecting another track closes the curve pane.

## 145. A short mixer has two layouts (9 Nov)

Adds to §141.

- **Under 200 px the strips use knobs, as before. From 80 px they stack**, level above pan, spaced evenly so no gap collects, with the dB when
  there is room. **Under 80 px they sit side by side**, and under 62 px M and S drop off.

## 146. Roll does less on each sample (9 Nov)

- **Settings, buttons, lights and what the UI reads run every 32 samples.** Jacks that carry timing (clock, reset, run, launch, scene CV, record
  gates and MIDI) stay on every sample. A one-sample event such as a tempo change is still read every sample.
- **A silent audio track rests for the rest of its block** when it has no voice, input, send reaching it or delay, and no clip starts before the
  block ends. It still writes silence to OUT and its delay line, and its fader ramps jump to the block's end.
- A transport change, a jump, a tempo change or a launch wakes it at once.

## 147. A project with audio is one file; Find looks for all missing files (9 Nov)

This replaces "Project files carry audio in a folder beside them" and "The project file stays plain JSON" in §106.

- **A `.tessera` with audio is a ZIP** holding `project.json` and `audio/<hash>-<name>`, not compressed, ZIP64 past 4 GB.
  Saving and opening run on a worker thread. Saving goes through a temporary file, so a failure leaves the old project
  whole.
- **Nothing existing breaks.** Plain JSON projects and their `<name> audio` folders open as before. A song with no audio
  still saves as plain JSON. The first save of an old project with audio makes the one file and leaves the folder alone.
- **A project holds every source the song lists**, so a project matches what the Audio files list shows.
- **Find asks for a folder** and handles every missing file at once: by name and hash, then by hash alone for renamed
  files. Other Tesseras in the patch come first. A file with the right name and other content needs a yes, and then the
  source points at that file as one undo step (`SetAudioSource`). No original paths are saved, so a shared patch doesn't
  reveal your folders.
- **A file name read from a song can't leave the storage folder** (`safeAudioFile`), and extraction refuses such names.
- **A patch from a newer Tessera never has files cleaned up** on load: audio it lists in a way this version can't read
  would count as unused.

Why: the user wants projects to survive being moved and renamed, without breaking existing files. Rack's own source
confirms that presets, selections and copy and paste carry JSON only (`ModuleWidget::save`, `RackWidget::saveSelection`).

## 148. Audio edits live in the clip; takes too (9 Nov, agreed, not built yet)

- Del in the audio editor leaves a gap; Shift+Del closes it.
- Every loop pass on an audio track is kept as a take, whatever the record mode: a take that starts where an audio
  clip starts joins that clip. This replaces §119's "passes replace each other".
- **The clip holds the take choice**, so linked copies play one comp. `ArrangerClip::take`, "Every copy plays this
  take" and comping by splitting are gone (§129). Loading an older song moves each copy's take into its clip; copies of a
  clip that picked different takes get clips of their own.
- **Each part names its take** (`AudioRegion::take`). A clip playing one take from end to end is a single whole-clip
  part. A new take moves such a clip on to itself; a comp stays as it is, so a late pass can't undo your work.
- **Each take has its own warp markers** and a name (`AudioTake`). `regions::Files` holds each take's sample rate and
  length, since a take can be recorded at another rate than the clip's own file.
- **Hear** goes through the mix plan (`MixPlan::hearClip`), so it rebuilds what plays without changing the song.
- The timeline's clip menu keeps **Take** for the whole clip; the rows do the mixing.
- **Built (phase 2): parts.** `AudioContent::regions`: empty means one part over the whole clip. With parts, `reverse`
  is off and each part says for itself. A clip's parts play through one table per clip (`AudioClipPlay::regions`), and
  a part played backwards reads a second entry for the reversed buffer. A plain cut joins back up in the snapshot, so
  it changes nothing you can hear.
- **The editor's x axis is the clip's time**, for all clips: one code path. Warp marker handles are grabbed in the
  ruler only, so a part can be dragged under its markers. This replaces §128's "window and edge drags are off with
  markers"; the tempo drag stays off.
- **A plain clip keeps its old gestures.** While a clip has no cuts, reverse or markers, dragging its body slips it
  through the file and its edges change where it starts and ends (`setAudioWindow`). Top-strip gain on such a clip is the
  clip's gain, so one concept stays one control.
- **A part reaching past the clip's end makes the clip longer.** Its left edge stops at tick 0. Timeline copies keep
  their length, as they do for an edge drag on a plain clip.
- A clip always keeps at least one part: deleting the last says how to remove the clip, because an empty list means
  "the whole clip".
- **Budget**: 16 tracks with 100 parts each add at most 1.5% of a core (measured 0.5 to 1.1%, mostly the seam fades).

- **Built (phase 4).** The header chips (`AudioHeader`), a time range in the ruler's upper strip (beat lines moved to its
  lower strip), Copy, Paste, Duplicate, Crop, Render to new file (a new take; the clip's gain and pitch stay settings, so
  they aren't baked in), preview while stopped, and Quantize with a grid, a strength and a loudness threshold. Quantize
  places markers in the part's own place in the clip, per take. Paste needs the same file and clip tempo, since a
  part holds frames.

Details: `docs/design/AUDIO_EDITING.md`.

## 149. A clip being rendered shows a bar, not a spinner (9 Nov)

AUDIO_MIXER §6.6 asked for a spinner. Clips on the timeline are drawn into a cached layer, so a spinner would redraw
that layer every frame for as long as a render runs. A bar that fills up only needs a redraw when the percentage moves
(`AudioStore::renderProgressSteps()`), and it says how long is left. Clips and launcher slots show the bar; the audio
editor and the inspector also say "Shifting pitch 40%" or "Stretching 40%".

Faders and pan knobs read a drag's value from `AudioPlayer::held()`, so the track headers, the mixer and the inspector
all move together, whichever one is dragged.

## 150. Ruler jumps wait for their beat while playing (10 Nov, issue #11)

A click on the song's ruler, a marker, or a playing clip's ruler used to jump at once (§61). With one track on
the launcher and another on the timeline, the two then played different beats.

- **While playing, a jump waits** until the song reaches the target's place in the launch quantize grid, then
  jumps. With 1 bar (the default): the song is on beat 2, the click is on beat 4 of bar 6, so the song plays on
  to beat 4 of the bar it is in and jumps there. The wait can end in the current bar; it never waits more than
  one grid step.
- **The grid is Launch quantize**: the song's setting for song jumps; for a clip's ruler, the clip's own setting
  if it has one. Launches and jumps then share one setting. With Off, or while stopped, the jump is at once.
  With 1/16 or 1/4, a jump keeps that grid but not the bar, as a launch on that setting does.
- **While it waits**, the target blinks on the ruler in the queue colour, as a queued launch does; a clip jump
  also blinks the clip's slot. A newer click replaces the waiting one. **Stop** lands on the waiting target, as
  stop carries out queued launches. Reset drops it. Esc is not used: it closes the editor.
- The jump lands on its sample exactly, so a note right at the target plays.

Why: launched clips are timed against the song's grid; a jump that keeps the song's place in the grid keeps
them in time. The user who reported it asked for this behaviour, and it is the usual one for clip-based
sequencers.

## 151. A playhead's Offset moves when its notes play (12 Nov)

- **Offset is a time setting on the playhead, the fourth MOVE cell.** A device in the playhead's chain could only
  delay notes; Offset also plays early, because a playhead's place is worked out from time alone and can read ahead.
  Motion's Time was close but only moves the notes that joined it. The old Offset slot (it moved the place, and the
  segment does that now) stays in the list as "Old offset", unread; the new one is appended, so older songs that saved
  a value there don't start shifting.
- **Quantized to note values, both ways**: 1/64 to a bar, with triplet and dotted values and every 1/16 between,
  mirrored around 0. One choice list, short to long, so a curve or a lane sweeps it in order.
- **It shifts the playhead's whole time**, not just its notes: where it is, its sweeps, retrigger cuts, note lengths
  and restarts all happen that much later. So its line in the piano roll crosses each note when it sounds.
- **A clip's ends are hard cuts.** It reads only between where the clip begins and ends: a late note that would sound
  past a timeline clip's end (or a launched clip that doesn't loop) doesn't play, and an early playhead doesn't read
  past the end. At the start a late playhead waits; an early one skips what would come before the clip started. A
  loop is no edge: notes carry over it. The song loop on the timeline is a jump, as before.
- **Moved while playing, it never plays a note twice.** Moved later, the playhead waits until the time catches up;
  moved earlier, it skips ahead. The engine tells the two apart by whether the track reads on from where it left off.

## 152. More Arpeggiator patterns, and a new chord starts the pattern again (12 Nov)

Research: `docs/design/ARP_PATTERNS.md`.

- **Four patterns join the list**: Up-down full (the ends twice; the most common one missing: four notes fill eight steps),
  Converge (outside in: C G E, C B E G), Diverge (middle out, the lower note of each pair first: E C G, E G C B) and
  Shuffled (each note once per round, in an order fixed by the held pitches, so a loop sounds the same every pass).
  The sources disagree on Converge's and Diverge's order; these start low, like the other patterns. Pedal low and
  high, rests and rhythm patterns are left for later (rests need a new step control and a mockup).
- **Down-up full, Walk and Pattern** were added the same day. Down-up full is Up-down full from the top; with the
  restart on a new chord, where it starts is heard. Walk (on, stay or back one: 50/25/25) and Pattern (a 16-step line,
  the lowest note twice as likely) come from two well-known hardware arps; both choose from the held pitches, so the
  same notes always play the same line, unlike Random.
- **The list keeps related patterns together** (Up, Down, Up-down, Up-down full, Down-up, Down-up full, Converge,
  Diverge, As played, Random, Walk, Shuffled, Pattern, Chord), so schema 9 moves saved patterns, lanes and curves on Pattern to the same
  choice by name, as schema 8 did for the playhead lists. That code is now one helper for both.
- **A new chord starts the pattern from its beginning** when most of the held notes arrived since the last step, as
  the Arpeggiate command does (§45). Before, only silence reset it, so a chord change with Hold or without a gap
  began mid-pattern. Swing and Accent keep counting from the first step, so they stay on the grid.

## 153. Effect loops: every track has an ordered chain of Track Outs (13 Nov)

Replaces "an effect loop never turns one source off or replaces another" (§96, spec §2 rev 7), "OUT takes the clips
before their Level" (§141), "the send never joins the receiver's sound directly" and "No OUT cable" (§117). Builds the
chain agreed on 3 Nov (spec "Agreed: an ordered effect chain inside a track") with Track Out itself, not a new module:
the user asked "why can't Track Out simply be that solution?", and it can.

- **A track's Track Outs run in order**: the sound before the chain (clips at their Level, a Drum Out's lane INs, what
  other tracks send, Roll IN while monitored) goes through them one by one, then the fader, pan and sends. The master
  works the same way on the mix.
- **The OUT cable decides the job**: OUT not patched, the module adds its IN (a source, as before). OUT patched, it is
  an **effect loop**: its OUT carries the sound so far and what comes back on IN replaces it by its **Mix**. A loop with
  nothing coming back (no IN cable, bypassed, removed) lets the sound pass untouched: a cable never silences a track.
- **The Mix law** is a dry/wet balance: dry = min(1, 2(1 − mix)), wet = min(1, 2·mix). 50% plays both in full, which is
  exactly what loops played before, so old patches can be converted without a gain stage. New loops start at 100%.
- **The dry part waits for the return**: 3 samples for a cable from OUT straight to IN (Tessera to OUT is one sample,
  each cable one, IN back to Tessera one) plus one per module on the shortest cable path, found from the cables on
  the UI thread. Checked in a hidden Rack with a temporary probe: the return lined up at 3 samples, and 50% Mix on a
  cable loop raised the level by 6 dB. The loops' round trips count in delay compensation.
- **Wiring**: each module's return bus slot also carries its OUT (Tessera writes the sound so far there) and, with
  each return, its dry gain, whether it is a loop and its round trip. So a Mix drag ramps in the module and never
  rebuilds the snapshot, and a missing module drops out by itself. Solo among a track's inputs and "counted once" only
  concern sources; loops ignore them.
- **Order** is saved in each module ("chain"), set by dragging a loop strip's name sideways in the mixer or **Move
  left / right** in its name menu, one Rack undo step. Modules never ordered come after, in rack order (top to bottom,
  then left to right). The input strips show the chain in order.
- **The mixer**: a loop strip is named after the module patched into its OUT; its fader is the Mix (linear, 0–100%,
  double-click 100%, scroll 5%), with **M** for off, no pan or solo. The master now has input strips too (**Mix** and
  its Track Outs, left of the Master strip; the arrow on MAIN folds them): the user's report that started this was a
  master effect with no amount control. A drum track shows loop strips after its lane strips. The chip reads
  "1 in · 1 fx". OUT on a note track is no longer dim.
- **Sends join the receiver's sound before its chain**, so a reverb track is a track with a reverb loop at 100%. Without
  a loop its sends are heard dry.
- **Mute** fades the heard sound first, then the own sound going into the chain (unmute the other way round): ramping
  both at once multiplied two fades into one twice as steep.
- **Old patches** (a Track Out without "mix") open at 50%. Once the patch settles, a loop on an audio track whose Clips
  were down at gain g < 1 (the old way to hear only the effect) gets Clips back at 0 dB and Mix 1 − g/2; a loop on a
  note or drum track that receives sends gets 100% (its sends were never heard dry). Two old loops on one track were
  parallel and are now in series: not exact, accepted.
- Not done: a Mix lane for automation; a loop's own latency beyond its cable path (type it as the track's Latency).

## 154. Devices show what they do as pictures, with their settings as tags (14 Nov)

Agreed on a working page (claude.ai artifact "Tessera Device Pictures"), after knobs, phone-style wheels and a grid of
equal value boxes were turned down. Where the page and the earlier design disagree, the page wins.

- **Pictures.** Each card holds one to three small pictures (100 px tall, widths per device from the page). One idea
  each, a few bold shapes: grey outlines for notes going in, the card's colour for notes coming out. No grids, no mini
  piano rolls. Each has a caption that says what the picture can't, and follows the values ("A fifth up", "On C: C E
  G", "A canon, 1/8 behind"); never the obvious ("One note in, a chord out" was turned down). Scale's caption names the
  notes of the key it works in now (song or clip), not a stand-in.
- **Tags.** Every setting is a pill on its picture; the first on a picture is tinted. Drag any way, wheel and arrow
  keys step it; double-click resets; one drag is one undo step. Click or right-click opens a panel: type to find the
  closest choice, lengths in straight / triplet / dotted rows, curves drawn, directions with pictures, rates as faster /
  normal / slower; hover previews only the picture. The panel opens below (or above) the picture, not over it as on the
  page, so the preview can be seen. Today's right-click items stay reachable from the panel (**Draw a curve**,
  **Modulate, automate…**). A tag that doesn't fit widens its picture.
- **What moves a setting.** A lane washes its tag in the lane's colour with an **A** on the corner (click: show the
  lane); a modulator or curve puts a dot in its colour there. A thin bar under the tag shows how far each moves it
  (a lane's lowest to highest point, a modulation's reach from where it is set) and a dot where it is now (user: "I
  can't see the automation depth").
- **Colours.** A card wears its track's colour (not the clip's: devices belong to the track and must not change as clips
  do). The Playheads card and a playhead's own devices wear the playhead's colour; Motion keeps its own.
- **Playheads card.** Three pictures: how it moves (Direction with the step orders in its panel, Rate), where it starts
  (Offset), the repeat (Piece × Times, Curve). Chips in the title, the shown playhead's On switch after them. The
  rarer settings stay in a chip's right-click menu (the More button is gone).
- **A playhead's own devices** sit in a frame in its colour, "<Name> only" down its side, a round + at its end; with none,
  a slim dashed slot. No big empty box.
- **Resizing.** One row scrolls sideways (the user's pick). Dragging the bottom edge adds rows, up to the rows the cards
  need at this width and never so deep the notes lose their room; then cards wrap. A pane too short for one row plus
  the notes shows the devices in place of the notes, with **Devices** as a tab beside **Notes | Mixer** (a second click
  goes back to the notes). The rows are a size, kept per editor (ViewState::stripRows).
- **Note Filter channels are a set.** The Channel choice (Any, 1–16) became a 16-bit set (ParamInfo::Kind::Mask,
  stored as the set over 65535, which a float holds exactly); none picked means any channel. Schema 10: Any becomes
  the empty set, channel n only bit n−1, and lanes or modulations on the old choice are dropped. A set is only picked by
  hand: `movable()` keeps it out of modulation, lanes and curves.
- **Performance.** Each picture is drawn once into its own framebuffer and redrawn only when what it shows changes
  (values are snapped to the tags' steps, so a modulated setting redraws per step, not per frame). Budget: the strip
  under 0.5 ms of UI time a frame, a picture redraw under 0.3 ms. Measured in the hidden Rack with 11 devices: about
  0.05 ms layout and 0.1 ms drawing a frame, no redraws while playing or scrolling, about 0.16 ms per redraw. (These
  figures were wrong: measured again on 15 Nov the strip took about 1 ms a frame. See §158.)
- Still open: clip-level devices (a separate task).

## 155. A playhead's Speed curve bends its speed over a length, and it stays in step (14 Nov)

- **What.** Two playhead settings, appended to the list: **Speed curve** (the same ready shapes as the repeat Curve,
  Straight first) and **Over** (1/8, 1/4, 1/2, 1, 2, 4, 8 bars; default 1 bar). Over each Over length the playhead's
  place follows the shape, then it is back where a steady playhead would be. Straight is off: one control turns it on,
  so Over is only faint while the curve is Straight, with no Off in its list.
- **Song time, not the playhead's.** Over counts song ticks from the clip start (and each Restart), so "over 1/2" is
  half a bar of the song at any Rate, and the playhead meets the bar line at the end of every length. (The repeat
  Curve counts the playhead's own time, because it spans one repeat group.) Motion bends elapsed time first
  (`sped`), then the rate, then the repeat Curve (`bent`); `timeAt` and Follows-playhead note lengths undo both.
- **On the card.** A fourth picture after Move, built like the Repeat picture: eight notes where this playhead meets
  them over one length, dots where a steady one would, the dotted curve. Tags: the shape (curve panel) and "Over 1/2"
  (length panel). Captions name the feel: "Starts slow, catches up each 1/2".
- **Not for drawn paths.** A drawn path ignores it, like the other movement settings, so the time map keeps showing
  where the playhead really is.
- Old songs read the new settings at their defaults (Straight), so nothing changes for them; no schema bump.

## 156. One scale of lengths for every speed and length setting (14 Nov)

- **What.** `src/model/Lengths.hpp` holds one scale: straight 1/64 to 64 bars, triplet (T) and dotted (D) 1/32 to 1/2,
  short to long, with one name per length ("1/8 T", "2 bars"). Every setting that picks a length or a synced rate takes
  a stretch of it: note devices' Length, Rate and Time 1/64–8 bars; LFO, Steps and Random synced rates 1/64–32 bars;
  a playhead's Piece Off + 1/64–8 bars, Order step 1/32–4 bars, Fixed length 1/64–4 bars (a note never lasts longer),
  Speed over 1/16–16 bars; a drum lane's step 1/64–1/2 (it was 1/4–1/32 with "1/8 triplet" names).
- **Short to long everywhere.** Device rates used to be stored 8 bars first, then triplets and dotted, so a curve on
  Echo's Time jumped about. Now a curve or a drag moves through every list in order.
- **A playhead's Rate** gets each speed's opposite: 1/24x and 24x, 8/3x beside 3/8x.
- **Left as they were:** a drawn path's cycle (whole bars, odd ones like 3 and 6 make sense there), Offset (every 1/16
  for canons), the CLOCK jack's divisions (pulses, PPQN), and the grids for snapping and quantizing (a grid, not a
  speed).
- **Schema 11.** Saved choices keep their length by name (`unifyLengths`, the same as schema 8), lanes and curves on
  them too. Playhead choices of songs before 8 are already found by name in today's lists, so only 8–10 remap them.

## 157. A clip can play through its own devices instead of its track's (14 Nov)

- **The rule (the user's).** A clip with its own chain plays only through it; the track's chain is skipped for that
  clip. Nothing mixes. Devices stay track-level by default. Proposal page with stories and mockup:
  https://claude.ai/artifact/1WHadjkGyB39zR8r8d9SfG
- **Model.** `Clip` has `devices`, `modulators`, `hasOwnChain` and `playsOwnChain` (schema 12; older songs have none).
  A chain belongs to a `ChainOwner` (a track or a clip); every lookup by device, playhead or modulator ID searches clip
  chains too (`ownerOf`, `trackUsing`), and the device commands take an owner. `ModLevel::Clip` modulators reach only
  their clip's chain; a track's modulators reach the own chains of its clips.
- **Switching never deletes.** The first **Own** copies the track's devices (new IDs) with the track modulators that
  move them, and points the clip's notes that move with a Motion device at the copy, so it sounds the same until
  changed (the user: "starts with track always"). **Track** keeps the clip's chain for later. Deleting it, and making
  it the track's (`useOwnChainForTrack`), are separate menu items.
- **Engine.** The snapshot builds a chain per track and per clip that plays its own; each track has a second runtime
  for the playing clip's own chain, from a fixed pool (2 per track, nothing allocated). A clip's notes go through its
  own chain; live keys and notes from a listened track go through the track's (the user's pick). Switching clips cuts
  what the old own chain held, as a launch already did. On the timeline, overlapping stacked clips share one own
  chain at a time: the first that covers a moment decides (a second concurrent chain per track would be a larger
  change). Measured: a clip's own chain costs what the same devices on the track cost.
- **Automation.** A clip's own devices are automated from the clip's lanes and modulators ("Automate in the arranger"
  is off for them), so everything travels with the clip. Copying a clip renews its chain's IDs and points its lanes,
  routes and notes at the copies.
- **Voices.** A track's voice blocks cover every chain it plays: the track's, then each clip's own (a clip's own
  Playheads adds its channels).
- **Export.** MIDI export splits a track into parts by chain (the track with the clips that use it, one per clip with
  its own) and renders each through its chain.
- **Editor.** A source card at the chain's start ("Notes from Fill, play through Track | Own") with a sentence under it;
  the chain not shown folds into a dashed block at the end that opens it or switches to it; a clip's own devices
  wear its colour on a wash of it. The mark (a tiny device card, light = plays its own, outlined = kept; on slots a dot,
  see §158) on slots, timeline tiles and the closed bar; "own devices" in the clip chip; clip menus get **Devices ▸**.
- **Not done yet:** the "Now playing … through its own devices" line in the pane header and an inspector row from the
  proposal; audio clips have no chains.

## 158. The "Own" mark, no hatch on slots, and a cached device strip (15 Nov)

- **The mark of a clip with its own devices** was three linked squares in the tile's text colour. The user found it
  black on light clips and unclear. It became a small "Own" pill; the user didn't like the word on the mark (the
  switch keeps it), so it is now a tiny device card with two tags, like the strip's cards: light with dark ink while
  the clip plays through its own devices, dark with a light outline while it keeps them off. Its colours
  are fixed (`theme::ownMarkColors`), not the tile's text colour, so it reads on any clip colour. A launcher slot is
  too narrow for the mark and its name (the name shrank to "…"), so a slot under 100 px shows the mark as a dot in its
  top-right corner, left of any playhead stripes. The source card's switch no longer repeats the mark beside "Own".
  Options page: https://claude.ai/artifact/C4i9xeBX1YLRiEm3bxgNxW
- **No diagonal lines under a playhead clip's bands in launcher slots** (the user agreed). The bands alone say a
  clip is played by playheads, as on the timeline. The stripe mark on a slot now counts the playheads of the chain
  the clip plays through (its own or the track's).
- **The device strip caches its drawing.** It drew every card and tag again on every frame: about 1 ms a frame
  (0.35 ms layout, 0.35 ms drawing, 0.5 ms tags), against a 0.5 ms budget. Now:
  - the chain under the pictures (frames, links, cards, the source card) and the tags over them are each painted into
    one framebuffer, repainted only when their key changes: the song revision, the layout's parts, focus, previews,
    mapping, and what is hovered (a tag's hover repaints only the tags, a button's only the chain);
  - a tag that a modulator or a lane moves is drawn live over the layer, and keeps its widest width so it and its
    neighbours hold still while it plays (they used to shift by a pixel as its label changed);
  - a picture that changes again within 30 frames (a value a modulator moves) is drawn straight to the screen instead
    of repainting its framebuffer every frame, and goes back to its framebuffer once it holds still.
  - Measured in the hidden Rack (software drawing, devices.vcv, an LFO on the Arpeggiator's Gate): stopped, about
    0.15 ms layout and 0.03–0.05 ms drawing a frame; playing, 0.2 ms layout and 0.19 ms drawing (was 0.88 ms, and
    1.16 ms with only the layers cached); the mouse sweeping across the tags, 0.45 ms drawing. Layout still runs
    every frame.

## 159. Playheads play a tile's velocity and transpose; a level line on changed tiles (15 Nov)

- **The bug.** On a track with playheads, timeline tiles are read from the shared clip
  (`Engine::playInstancesByPlayheads`), so a tile's velocity scale and transpose were ignored in playback; MIDI
  export applied the transpose but not the velocity. Now each `InstanceLanes` carries its tile's `transpose` (0 on a
  drum track, as export does) and `velocityScale`, and `playPlayheads` applies them to each written note before the
  playhead shapes it (the shaping's pitch range moves with the transpose), as export does. Nothing allocates.
- **The level line (the user's ask).** A tile whose velocity isn't 100% (or an audio clip whose gain isn't 0 dB)
  draws its level as a line across its body, shaded above so it doesn't read as a note. The default sits at three
  quarters of the height, as 0 dB does on a fader: velocity 0–100% below it, 100–200% above; gain follows the
  fader curve below 0 dB and reaches the top at +24 dB. No line at the default. Hovering it makes it bold with a
  pill ("Velocity 70% · double-click for 100%"); dragging it is the title bar's up/down; a **double-click** resets
  the selection (velocity 100%, audio gain 0 dB). Launcher slots have no velocity scale, so no line there.
- **The title bar only moves (the user: "dragging clips should be extremely easy").** Its drag used to choose by
  the first pixels: up/down set velocity (an audio clip's gain), sideways moved; so a clip couldn't be dragged by its
  title to another track, and a slightly vertical start changed velocity instead. Now the title bar moves like the
  body, and velocity and gain live only on the level line, which is there at the default too: just under the title
  (three quarters of the body), drawn faint on the hovered tile, bold with "Velocity 100% · drag to change" under the
  mouse. Its grab zone is ±3 px; a double-click there resets a changed level and otherwise opens the clip as before.

## 160. Note clips have no velocity scale (15 Nov)

- **The user: "remove velocity completely from midi clips, it messes with clip drag a lot."** A timeline tile's
  velocity scale is gone: `ArrangerClip::velocityScale`, its saving ("velScale" in older songs is ignored on load, so
  such tiles now play their notes' own velocities), its Velocity menu and inspector row, the percentage in the title,
  its level line, and the engine and export paths that applied it (§159's playhead part keeps the transpose only).
  Glue no longer bakes it. Velocity is changed on the notes (the piano roll) or with a Velocity device.
- **Audio clips keep the level line** for their gain (§159): faint under the title on hover, drag it, double-click to
  0 dB. A note tile's title bar and body only move it.


## 161. Menus after the UX review: one menu per thing, one word per idea (15 Nov)

The user asked for a UX review of the whole app (audio, mixer, playheads, every context menu) and then said "You
decide and implement". Built from it:

- **A mixer strip's name opens its track's header menu**, with a "Mixer" part on top (Show sends to this track,
  Latency). A group strip's name opens the group menu; the Master's name has Connect MAIN, Automate its volume and
  the master's Track Out items. The mixer has no inline name field, so Rename there opens a small field menu.
- **Only the source chip's arrow folds input strips** (replaced by the name arrow, §162); its words open the sources list. The Master's "MAIN not
  patched" chip was also the fold switch, so clicking a warning hid strips; now it opens Connect MAIN.
- **A send return gets its Mix strip.** A track whose only Track Out is an effect loop showed "IN · Track Out" and no
  Mix strip (the list of inputs only appeared from two inputs). Any effect loop now gives input strips; the chip says
  "1 fx".
- **Words:** the master's first input is "Tracks" (it was "Mix", next to effects whose readout says "mix"); the clip
  light says "max -4.1" / "over +2.3" (it said "no clip", and a clip is music here); the short mixer prints the fader
  setting, not the meter; "arranger"/"arrangement" became "timeline" in every label and undo name; the audio editor's
  "Cut here" / "Cut at…" became "Split", as on the timeline; "Clip loops" became "Loop"; "Reset knobs" became "Reset
  all settings"; a drum lane's pan menu names the lane.
- **Audio clip menus:** the clip chip menu of an audio clip had the note clip's items (Double, Halve, clip file, MIDI
  export); it now has the audio items. The audio part of every audio clip menu (timeline, chip, inspector, narrow
  header) is Reverse, **Clip settings ▸** (tempo, follow, sound type, pitch, warp, gain to 0 dB; the right column
  sums it up), **Process ▸** (Normalise, Render to new file, and on the timeline Split at transients and Make triggers),
  Replace file…. "Open in the audio editor" joined the timeline menu, and opening a clip leaves the mixer for its editor.
- **Track header menu order:** the track itself (Rename, Colour, Duplicate, Delete), then Voices, Input, **Recording
  ▸** (arm, record from, MIDI channel, monitor), lanes, outputs and bounces, Group, and **Add track ▸** last. "Link
  identical clips" shows only when there is something to link. One shared helper writes the output items everywhere:
  "Show Track Out in the rack", then "Add a Track Out for this track", or "Add another Track Out" once there is one.
- **The inspector's Output row** names the module ("Track Out + 1 more") and opens the same items; with none it is a
  "+ Add Track Out" button (it was amber text that did nothing).
- **The ruler has a right-click menu** (Play from here, Add marker here, Loop, Loop this section from marker to
  marker), and a marker's menu has Loop this section.
- **Esc with nothing left to cancel asks first**: "Press Esc again to close the editor", and a second Esc within 1.5 s
  closes the editor window. The review lost the editor to a reflex Esc after a menu.
- Smaller: output modules' Track submenu shows the bound track ("5 Loop"); group colour is ticked; the device ⋯ menu
  shows the card's name; launcher audio clips lose "Edit this scene's clips together"; audio tracks' empty slots lose
  "Load a Tessera clip file…"; "Stop the track now" and "Has a stop button" no longer read alike.
- **Not built, left for a talk with the user:** placeholders for note tracks in the mixer (§99 says no mixer without
  sound), a different shape for the Mix control, a SENDS block with full names, Devices in the left switch in both
  windows, one On control on the Playheads card, the audio header's words and tools, the gain line on selected clips.

## 162. The second UX batch: agreed mockups, a mixer that scrolls and folds, bounces that follow their feeders (15 Nov)

The user agreed M4, M5, M6, M8, M11 and M12 of the 15 Nov review, asked that every new control fit narrow and short
panes, turned down note-track placeholders in the mixer (§99 stands), and then asked for a mixer that scrolls and
folds with a clear parent for each fold.

- **One lower-pane switch, Notes · Devices · Mixer**, in both windows (M11). The Devices pill after the clip chip is
  gone. In a tall pane Devices opens the strip above the notes (both lit); in a short pane it switches. A narrow pane
  folds the switch into one button that names what shows. Audio tracks grey Devices and never show the strip.
- **The audio header speaks words and has the notes header's tools** (M4): Tempo, Follow, Sound, Pitch, Gain,
  Reverse, Quantize (was Warp), Takes, "∞ 3 linked copies". Select · Slice · ▾ (Mute, Erase) and Snap. It narrows in
  steps: values alone, then one Clip settings menu, then Snap moves into that menu. The inspector and the clip menu
  use the same words ("Linked 3 copies" in the inspector).
- **A selected audio clip always shows its gain line** with a tab at its right end that reads the gain and drags it
  (M5); the tab hides on clips too narrow for it.
- **An effect's Mix is a dry-to-wet bar**, not a fader (M6). The Master says "→ MAIN" where it showed memory use, which
  moved to File ▸ Audio files; the header drops its peak text. With no Audio module in the patch, "Add an Audio module
  and connect MAIN" places one and cables MAIN in one undo step (mixer, Master menu, Roll's module menu).
- **Sends are named rows** (M8): SENDS, then the receiving track's full name over a level bar, dragged sideways; dots
  when the pane is too short; "+ Send" with the "cables don't" sentence in its tooltip. The Send to list puts tracks
  with an effect loop first, named by the effect (inside §97: no new track kind). Show sends dims every strip whose
  fader isn't a send there: the receiver, groups, input and lane strips, the Master.
- **The Playheads card has one On control per playhead: the chip's dot** (M12). The switch after the chips is gone;
  the dot and the name have tooltips.
- **The mixer scrolls sideways** when the strips don't fit, with the Master and its inputs pinned at the right: Shift+
  wheel, a trackpad swipe, a plain wheel off the levels, middle-drag, Space+drag; a thin bar shows the view. Fine wheel
  steps on a level move from Shift to Ctrl, so Shift+wheel scrolls everywhere as in the other panes.
- **A parent comes first and what it holds opens to its right**, everywhere: a group's strip now comes before its
  tracks (was after the last, §3.5), the Master's inputs sit right of the Master (were left), a track's inputs and
  lanes after it as before. A frame in the parent's colour holds each family: filled for a track's strips, an
  outline for a group. One fold arrow, left of the parent's name, folds lanes and inputs together, or a group's tracks
  (session only, like the input folds). The source chip's arrow is gone: one control per concept (supersedes §161's
  chip arrow).
- **Bounces follow what feeds the track.** A notes bounce "as it plays" includes the notes its Input takes from
  another track, through its own devices, muted source or not, as live (render::Options::followInput, bounces only;
  exports are unchanged). An audio bounce unmutes the tracks that feed it, its Input's source and the tracks whose
  sends reach it, so muting the dry tracks to hear an effect return doesn't leave the bounce empty; the solo keeps
  them out of MAIN. "Whole track" and "Until silent" count the feeders' clips.
- **Not built:** "Add output modules" in Roll's menu (not discussed yet).

## 163. Modulators in three places, Macros you drag, one dice for randomness, an editable arp Pattern, copy and paste in the strip (15 Nov)

Agreed with the user on the canvas https://claude.ai/artifact/PQ8zCxou1mn6AjKJSccqFC (D1-D7). It replaces the
single modulator list of §36 and the modulator popover.

- **One modulator section, three places.** Left to right in the strip: **SONG** (the same on every track), a slim
  upright **TRACK | CLIP** switch (rotated words, the side that plays filled in the track's colour, an arrow into the
  next section; "Own" is now called CLIP), the **TRACK · name** or **CLIP · name** section, then the cards. Each card
  has its own **DEVICE** section on its left edge. Every section looks the same: a header with a fold arrow, the
  level and **+**; rows with a colour dot, name and live graph; folded, a 30 px rail with a dot per modulator and an
  upright fader per Macro. Where you press + decides the level: the browser's "where it lives" chips go.
- **Nothing gets narrower.** Opening a section, or a modulator's settings, adds room and pushes what follows to the
  right; the strip scrolls sideways as it does for many cards. A card's own controls keep their size.
- **Settings beside the section, not a popover.** A click on a row opens its settings (values, a picture, MOVES, Map
  to knobs, CV out) just right of its section, with a stripe in its colour; a second click or ◂ closes it. One per
  section. A device's modulator opens inside its card, between the section and the card's contents. A Curve still
  draws in the lower pane.
- **A Macro is a fader.** Its row is the control: drag sideways, wheel, double-click resets, Shift (drag) or Ctrl
  (wheel) for fine; armed and playing, a drag records into its lane. Right-click: type a value, learn a MIDI control,
  map, automate, rename, delete. Folded, it is an upright fader in the rail.
- **One dice for randomness**: Random and Humanize devices, the arpeggiator's Random, Walk, Shuffled and Pattern, the
  Random modulator, an LFO's random shapes, and per clip the notes' chance (on the Chance lane label and the
  inspector's CLIP section). No menu: a dice button and a two-part switch **[17 | New]**. The dice rolls another
  number and keeps it; **17** is the same every time (double-click to type a number); **New** rolls on every play and
  every loop pass (the user's "seed −1"). New devices start on **New**. A bake, bounce or export of something on New
  rolls fresh; its message offers **Keep it**, which sets the switch to that roll. The song-wide seed goes.
- **The arpeggiator's Pattern is editable.** Picking Pattern turns the card's picture into a step grid: rows all / 4 /
  3 / 2 / 1 (held notes, low to high; a row past the held count plays from the bottom an octave up), an octave row
  (0, +1, −1) and a length row (1-16). The dice writes a new line; once edited by hand the switch reads **Yours**.
  A tie step comes later. As built: until a step is edited the line stays the one made from the held notes (Pattern
  shipped in v2.0.7, so songs keep their sound); the first edit fills the grid from the dice; New with an own line
  plays a fresh dice line each play; right-click the grid to go back to the held-notes line.
- **Select, copy and paste in the strip.** A click selects a card, a modulator row, or a whole section (its header,
  without lighting each row): accent outline and a light tint, no check boxes. Ctrl+click adds or removes, Shift+click
  takes the run, as with tracks and clips; empty space or Esc clears. Copy and paste by right-click or Ctrl+C / Ctrl+V
  (Ctrl+D duplicates, Delete deletes); the menu names what it copies and pastes. Devices may be selected with track or
  clip modulators, so a modulator travels with what it moves; song modulators never mix. A paste goes into the chain
  the switch shows, after the right-clicked card or at the end; modulators into that track's or clip's section; a
  card's own modulators go with it; moves between copied things are kept, others out of reach are dropped with a
  message. It works into another Roll in the same patch. No dragging to copy for now.
- **Built in stages**, each committed on its own: the sections and settings beside them; the dice; copy and paste;
  the Pattern editor.

## 164. Sends easier to find, no Show sends mode, a track that only sends, a mixer that zooms (15 Nov)

The user searched ten minutes for sends (only in the mixer), found the Show sends band ("Faders show sends to Reverb ·
Esc to go back") extremely confusing, wanted a track that feeds an effect without reaching the Master, and a mixer that
scrolls and zooms like the piano roll.

- **Sends in the track menu**: right-click a track header ▸ **Sends**: where the track goes after its fader, its sends
  (level, then each send's menu), and **Send to ▸** (effect returns first). The mixer's SENDS rows and the inspector
  keep theirs.
- **Show sends is gone** (supersedes §97's mode): faders always mean volume. With a SENDS row per send there is no
  need to flip every fader. "← 2" (or the strip name menu ▸ Sends to this track) lists who sends there, each with its
  level and menu. A new send starts at -12 dB, so it is heard at once, instead of -inf with the faders flipped.
- **Only its sends**: a track's `toMaster` (saved only when off). Off, its sound after the fader goes nowhere but its
  sends, so it feeds a reverb without being heard dry. Its meter still shows its level after the fader; mute and solo
  work as before. Chosen from the strip's "→ Master" label (then "sends only") or the track menu's Sends.
- **Mixer zoom**: Ctrl+wheel widens or narrows the strips around the mouse, = and - step, F and Shift+F fit them,
  Home / End and Page keys scroll. Fine wheel steps on a fader or send move from Ctrl to Alt, so Ctrl+wheel means zoom
  everywhere, as in the piano roll.
- **Not done yet**: modulators moving volume, pan and send levels (they are automatable with lanes already), and a
  lane for the to-Master switch.

## 165. A bigger Pattern grid, Oct repeats your line, one row of cards, new modulators on their device (16 Nov)

- **The Pattern grid is a picture of its own** (replaced by §166: one view), after the picture with Pattern on it (380 px wide, the full picture
  height). Under the tags it had about 8 px per row; now about 13 px, with "+1 / −1" in the oct row and a "len" row,
  closer to the mockup (§163). The mockup's 17 px rows would need a taller card, and every card shares one height.
  The first picture then shows the held chord pointing at the grid ("Plays the line in the grid").
- **Oct with your own line plays the line once per octave** (replaced by §166: octaves per step), each pass an octave higher. Before, rows 1 to 4 only
  reached the held notes, so Oct did nothing. "all" plays the held notes (plus the pass's octave), not every octave
  at once.
- **The device strip is always one row** (supersedes the strip's rows grip): it scrolls sideways. The grip, the
  wrapping and the up-down scroll are gone; the saved "stripRows" setting is no longer read.
- **Modulate with › A new modulator…** on a device's setting lights that device's chip, so the new modulator lives
  on the device, not the track. The other chips are still there to pick.
- **Live edits to a chain keep it playing.** Adding, removing, moving or switching a device used to clear the whole
  chain (an arpeggiator went silent until the next note). Now the chain is rearranged by device ID
  (`Chain::restructure`): each device that stays keeps its state at its new place, waiting notes at a removed device go
  on to the next one, and a removed or switched-off device hands its held notes on and ends only the notes it alone
  would end (chord notes, legato notes). A new device starts with the next notes.
- **A card's DEVICE section sits inside the card's outline**: left corners follow the card, the right side is square
  against the divider, so the outline and the selection colour run all the way round.

## 166. The Pattern line in one view, taller pictures for every card (16 Nov)

The user found the Pattern grid tiny and the octave row unreadable, and asked for gate, velocity and semitones per
step, every step automatable, each row its own length, a reset to a normal arpeggio, and the grid to show what plays.
Two mockups on the design canvas (D8 with tabs per row, rejected: "edit everything quick and fast in one view"; D9,
agreed with changes): one view, no lower pane.
- **Every card's picture is 150 px tall** (was 100), so the strip never changes height when Pattern shows. Today's
  drawings are centred in the taller space; they can grow into it later.
- **On Pattern the card shows a slim column of settings** (Pattern, Rate, Swing, Hold) **and the line's grid**. Oct,
  Gate and Velocity hide: the line sets them per step. Every other pattern keeps its pictures.
- **The grid**: five note rows (all, 4..1), then four value rows: Vel (scales the held note's velocity, 0-100%), Gate
  (5-200% of a step), Oct (-3..+3), Semi (-12..+12; its label switches to Key: steps of the key). Values are cells you
  drag up or down; dragging across paints a run; wheel steps; double-click resets. Oct and Semi show numbers in an up
  or down colour (theme `stepUp`, `stepDown`).
- **Each value row has its own length** (1-16), shown on its right; the notes row's length is the line's. Shorter rows
  end in a white line; drag it or the number.
- **Every step is a setting** (Arpeggiator knobs 12-75: "Step 5 velocity"...), so lanes, curves and modulators work
  as for any setting, from the cell's right-click menu. A device may now have 80 settings (modulators stay at 16).
- **Animated**: the engine reports each Arpeggiator's last step (`Engine::arpStep`, a slot per Arpeggiator in the
  snapshot); each row outlines its own step.
- **Reset** in the header writes notes 1 2 3 4 over 16 steps and every row's default.
- **The card's Oct no longer repeats an own line** (replaces the rule from §165): octaves are per step.
- **Schema 13**: a line saved before kept its octave inside each step and played the card's Gate; both move into the
  step settings on load.
- **Auto voices** count a second voice when a step's gate is over 100%.
- **A value drag picks its way on its first move** (after the user found a gate drag changing the next gate too): up
  or down changes only the pressed step; sideways paints a run, except on Gate, where sideways makes that step longer
  (its bar grows to the right). A click steps the value: up on the cell's top half, down on its bottom half, as in the
  mockup. Steps past a row's end are fainter (their alpha scaled, not set).
- **Pattern steps take modulators like tags do**: while mapping, the value steps a modulator can reach are lit in its
  colour (note steps fade: a modulator can't move them); a click adds +50%, a drag sets how far. A modulated step is
  outlined in its modulator's colour and has the tags' depth bar along its bottom (how far each modulator and lane
  moves it, and where it is now), so the amount shows without a tooltip. A cell's tooltip hides while a menu is open.

## 167. Folded SONG and TRACK rails with icons; no count on Devices (16 Nov)

The user found the strip's left side broken in a short in-panel editor: the rails' turned words cut to "S…", the
TRACK | CLIP switch's words gone or overflowing. They asked for the sections folded by default, rejected three new
layouts (one flat column, the switch in the pane header, a hidden Modulators button) because they like the upright
bars, and picked D1 from the mockups: the bars stay, with icons.
- **SONG and TRACK (or CLIP) start folded** to their 30 px rails, at every strip width (replaces "open unless the
  strip is narrow" from §163). The fold arrow or the icon opens one; adding a modulator opens its section; a section
  stays open while one of its modulators shows its settings. A device's section still starts open when it has
  modulators, and its rail is unchanged (no icon: a card is always tall enough for its word).
- **Every rail and switch half has an icon**: the song as clips spread over time, a track as a lane with its header,
  a clip as a block with notes (`drawLevelIcon`). On a rail it sits beside the fold arrow, at the top.
- **Words only whole, and all or none**: SONG, TRACK and the switch's TRACK and CLIP show under their icons only when
  every one of them fits, so the bars always match. In practice: words in a tall strip, icons only from about 120 px
  down.
- **Short rails list modulators as small dots** in rows of three when a dot (or Macro fader) each, one under
  another, doesn't fit; a small Macro dot still drags up and down. The rail's **+** goes when there's no room left
  for it; open the rail to add.
- **The Devices tab shows no count** (was "Devices 2"): the user didn't like it; the strip shows the devices.

## 168. Every cached picture goes through one guarded framebuffer (16 Nov)

On 15 Nov a Mac (M4, Retina) froze while the user dragged the editor's pane divider. 2.0.10 (main, 39a7462) made
`CachedLayer` draw directly while its size changes and when it would be huge: measured on a Retina-sized test Rack,
a 40-step pane drag asked for 3.2 GB of textures before and 0.1 GB after. Merging main into this branch, two holes
were left, and one rule was too loose:
- **Zooming the rack** made a new texture per zoom step for every cached layer, since the size in pixels changes
  even when the widget's doesn't.
- **The modules' panel artwork** sat in a plain `FramebufferWidget`. Zooming in on Tessera's 30 HP panel made a new
  texture of up to 140 MB at every step.
- **The huge-texture limit** checked the transformed size, but Rack's texture is that times the pixel ratio again
  (measured: 4x the point size per side at pixel ratio 2), so 8192 let through 16384 px textures on Retina.

So `GuardedFramebuffer` (`src/ui/widgets/GuardedFramebuffer.hpp`) holds the rule, and both `CachedLayer` and the
panel art use it: it draws directly while its size or zoom changed in the last 0.25 s, or when the real texture's
longest side is over 8192 px; once settled it caches again, one texture per change. Measured after: a 10-step zoom
makes no Tessera textures (only Rack's own rail tile, which we can't change); a 40-step pane drag asks for 94 MB in
total. The branch has no other framebuffers or NanoVG images. CLAUDE.md now forbids plain `FramebufferWidget`.

## 169. No "Made from the held notes again" (16 Nov)

The Pattern grid's right-click menu lost **Made from the held notes again**: the user found it pointless, and the dice
beside it already writes a line from the held notes (one control per idea). The menu keeps **Reset**; undo still
brings back an untouched line.

## 170. Arpeggiator Hold: the next chord replaces the last one, also back to back (16 Nov)

The user saw Hold "still changing notes" and asked whether it makes sense. It is a latch: the last chord plays on
through rests until new notes come. A bug made it look broken: chords back to back start on the tick the old ones
end, and the new notes arrived before the old ones' ends, so Hold took the old chord as still held and added the new
notes to it, an arpeggio over both chords. A note ending at the new note's start now counts as let go. Kept, since
rests and live playing need it; the manual now says what it does.

## 171. Pattern rows for up to 8 held notes (16 Nov)

The user asked why Pattern had only 4 note rows when a chord can have more; notes 5 and up only sounded on "all"
steps. Agreed from the mockup ("Pattern rows follow the chord"):
- **Up to 8 note rows.** The grid shows a row per note of the biggest chord the arpeggio gets, at least 4: the most
  notes its clips send at once through the devices before it (`Song::notesInto`, counted again only after an edit),
  the most it has held while playing this session (`Engine::arpHeld`, reported beside the step), and the highest row
  its line already uses, so a written step never hides.
- **The card keeps its 150 px picture.** Up to 4 notes nothing changes (note rows 11 px, value rows 16). With 5-6 the
  value rows are 14 px, with 7-8 13 px, and the note rows share what is left (about 7 px at 8). Note labels shrink
  with them.
- **Schema 14**: a step's row has 4 bits (0 rest, 1-8, 9 all). Lines saved before had "all" at row 5; it moves to 9
  on load.
- The line the dice writes still uses rows 1-4; a row past the notes held still plays from the lowest an octave up.

## 172. Pattern steps light any notes; Vel 0 is a rest; Move counts semitones, key steps or chord notes (16 Nov)

The user wanted a step that can be switched off (and modulated), and the note per step modulated, and asked to
rethink the grid. Agreed on the "Free cells" mockup, with the user's own rule for notes past the chord:
- **Every cell is its own switch.** A step is a set of rows (a bit per held note, `chain::stepOf`): several lit is a
  chord, none a rest. The "all" row is gone. Drag along a row to light or clear a run (`PatternNoteDrag`, one undo
  step). The first click on an untouched line still fills it from the dice; the clicked step plays only that note.
- **Rows past the notes held wrap around in the same octave** (user rule; replaces "an octave up" from §166). A note
  twice in one step plays once, so a full step is exactly the chord. Octaves come only from Oct.
- **No On/Off row: Vel 0% is a rest.** The step's notes stay written and show as outlines. Modulating Vel switches
  steps on and off.
- **The Semi row is the Move row**, its unit a chip by the name (`kArpMoveUnit`: semi, key, chord). In chord, +1 moves
  every note of the step to the next held note, wrapping around; the grid outlines where a moved step plays now (only
  when the Move row is as long as the notes, so columns line up; the wrap count is what the arpeggio holds, or while
  stopped what its clips send it).
- **A whole-row setting per value row** (`arpLaneShift`, "Move, every step"...), added to each step and clamped to the
  step's range. Mapping a row's name maps it: one route for the whole row (a modulator reaches at most 8 settings, so
  16 step routes were not an option). Wheel and right-click on the name set or automate it. The Arpeggiator now has
  80 settings, the limit; devices load with defaults for settings their saved song didn't have.
- **Schema 15**: old steps (one row, 9 all) become bits, all every row; the key switch's 1 becomes Move by key steps.

## 173. The Pattern grid lights what plays now (16 Nov)

The user didn't see notes move when Move counted chord notes, and didn't see that a 0% Vel step is a rest. An On row
per step was designed and dropped again: the user settled on Vel 0 as the rest (no note, no gate) and asked for the
chord moves to show. Now the note cells are what each step plays in the current pass of the line: every value row
read at its own place (rows have their own lengths), modulators as they are now, chord moves wrapped around what the
arpeggio holds (the engine's count, so the grid matches what sounds; while stopped, what the clips send it). Notes
written but playing elsewhere or resting are outlines; a 0% Vel cell reads "rest". This replaces the outline-only
display of §172, which only worked when the Move and Vel rows were as long as the notes.

## 174. QA fixes, 17 Nov

From the QA pass of 16 Nov (Trello BUGS):
- **The device strip owns its keys while it has the focus**: Ctrl+X cuts the selected cards and modulators (it used to
  cut the clip's notes), Ctrl+A selects every card, Ctrl+Shift+A clears the strip's selection. Messages say Cut,
  Duplicated, Deleted, not Pasted for everything; the menu gains Cut.
- **No Devices tab on an audio track**: the switch is Audio | Mixer (it has no devices; the tab did nothing).
- **The mixer header lost its per-track mini meters**, left from when the mixer was a folded pane of its own: the
  strips under it show the same, and empty they looked like a stray line.
- **A and Shift+A left the shortcut table**: nothing handled them (Maximize automation lane, Show used lanes), so the
  help overlay promised keys that did nothing. They come back with the feature.
- **Audio editor: gaps are hatched**, and the faint rest of the file only shows outside the clip. Deleting the last
  part used to look exactly like the clip ending there.
- **The audio editor's name or "Comp" label sits on a backing**, readable over the waveform's first peaks.

## 175. Sends from drum lanes and inputs; sends as sliders; FROM on the receiving track (17 Nov)

- **The user asked for sends from a drum lane or from one input** of a track with several. A `Send` now says where it
  comes from (`SendFrom`: the whole track, the clips, a lane IN, or one Track Out's IN by module ID), kept with the
  track's other sends, so undo, saving and the no-loop rule are unchanged: a part's send counts as its track's.
- **A part sends what it adds to its track**: after its own level and pan, never through the track's fader, so the kit
  can go down while the snare's reverb stays. The track's mute and solo stop it, as for the track's own sends. No
  before/after choice and no Send lane for a part yet.
- **Each Drum Out lane IN writes its own return slot** (claimed while it has a cable, so eight per Drum Out don't
  crowd the 128 slots); Tessera sums them for the kit and reads one again for a lane's send. An input's send reads
  its Track Out's return slot again. A part whose cable is gone keeps its place in the player's sends and plays
  nothing, so meters and Send lanes, found by index, still line up.
- **Sends are sliders**: a dot was rejected because nobody could tell it could be dragged. Every send row has a
  groove, a fill in the other track's colour, a 0 dB tick and a handle; the level shows on the right when it fits,
  else while pointed at or dragged. Dots stay only for panes too short for rows.
- **FROM on the receiving track**: the user wanted to set send levels on the reverb itself. A track that receives
  sends, or has an effect loop, lists a slider per incoming send (named "Drums · Snare" for a part) and **+ From**;
  it is the same send as on the sender, so both always agree. It replaces the "← N" count and its list.

## 176. Ties, glides and voice allocation (17 Nov)

Design: docs/design/TIES_VOICES.md, agreed with the user on the canvas boards "Ties" and "Voices".

- **A tie is a mark on the note** (`Note::tied`: "continues the note before it"), not an overlap rule, so what you
  see is what plays. Its partner is found by one rule (`ties::partners`): same channel, starts earlier, still
  sounding at its start, nearest pitch, each continued once; round a clip's loop, the loop's last note. No partner:
  an open dot, and it plays as a normal note.
- **The engine takes the partner's voice over** (`VoiceAllocator::continued` / `takeOver`) instead of starting a gate.
  The snapshot plays a continued note one tick past its end (and never shortens it by the gate scale), so the tied
  note always finds it still sounding: ends and starts are worked out apart and may round a sample apart, and a
  single low sample would start an envelope. Stop, the song loop wrap and clip switches `cut` voices, so no tie
  carries over them; a clip's own loop does carry one.
- **The glide is a pitch line across the joint, owned by the tie** (the user: "adjustable on both ends"):
  `glideBefore` inside the first note, `glideAfter` inside the second, `glideShape` as a curve's tension. No
  track-wide glide time: a slew limiter does that, as long as nothing retriggers. The engine runs it per voice
  (`VoiceGlide`): the first note starts moving from the snapshot's `GlideOut`, and the tied note carries on from
  wherever the voice is, so a device that changes the interval never makes a jump.
- **Untie keeps the glide by default** (J), written into both notes' pitch curves, so nothing is lost; the tie's
  right-click menu also removes it. Slicing a tied note leaves its right part untied.
- **Voice allocation is about which channel a note lands on**, as Rack's MIDI-CV: Rotate (default, today's), Reuse,
  Reset. The user dropped a Mono/Poly switch, note priority, per-playhead voices and a track glide: the voice count
  stays Auto or 1-16, and playheads keep deciding their own. "Low to high" was agreed as a fourth option, then folded
  into Reset (notes starting within 1/32 go low to high, from `NoteEvent::lowerLater`), which gives the same result.
  Under Rotate a playhead's voices keep their first-free rule, or a one-note playhead would send several channels.
  Rotation restarts when play starts, so every play lands the same.
- **One voice is the mono case**: overlapping live keys play legato and record as ties (also a CV pitch change with
  the gate held, DECISIONS §24); other tracks record chords as before.
- **Export**: no format has ties. MIDI writes a 1/128 overlap, or with MPE and "Ties as: One note with bend" one note
  whose glides are bend. DAWproject writes the overlap only: a DAWproject note may hold "transpose" points, but its
  reference doesn't say whether their times count from the note or the clip, so they wait until that is checked.
  MIDI import ties a one-line part's hand-over overlaps, so Tessera's own files come back tied.

## 177. Note curves, bend and pressure lanes in MIDI and DAWproject export (17 Nov)

- **The user asked whether pitch, timbre and pressure reach DAWproject: they didn't**, and neither export wrote the
  pitch bend and pressure lanes a bend wheel, aftertouch or MIDI import makes. Both do now.
- **MIDI**: a bend lane goes out as pitch bend, its 0..1 value straight as the wheel position (0.5 = middle, the
  inverse of what import and recording store), after an RPN 0 message giving the lane's range (±2 by default), so the
  receiving synth bends as far as Tessera did. A pressure lane is channel pressure. With MPE both go on the master
  channel; with note channels on each channel the notes use. They follow the Automation choice, like CC lanes.
- **DAWproject per-note curves**: the reference names the expressions but gives no units, ranges or time base. We
  followed what the tools that meet real project files agree on: an open-source importer tested on real projects
  (point times in beats from the note's start, pressure written as "linear" 0..1, timbre 0..1, one curve as the
  note's direct child and several in a Lanes), an open-source format converter's writer (per-note pitch is
  "transpose" in "semitones") and the official schema (a note holds one timeline child). Our files validate against the official Project.xsd.
- **DAWproject bend and pressure lanes**: "pitchBend" and "channelPressure" Points on the track, "normalized", the
  raw 0..1 value (0.5 = no bend), as the same importer reads real files. The bend range has nowhere to go in the format.
- **Ties in DAWproject**: the overlap stays, and each glide is written into the two notes' "transpose" curves (the
  untie-keep math, `ties::addGlide`), so a legato instrument elsewhere plays the glide too.
- Still untested in another program itself: we found no real file with note expressions to compare against. QA step
  below.

## 178. DAWproject import (17 Nov)

- **The user asked for it, "the same way as MIDI import", and agreed it replaces the song**: a project brings its own
  tempo, markers and scenes, which half-merged into a song would only confuse. Roll ▾ → Import DAWproject…, after the
  same OK as Open project; one undo step brings the old song back (the module's JSON, as Open project).
- **No library**: a DEFLATE unpacker (`inflate::raw`, with a 9-bit look-up table so audio unpacks quickly), a zip
  reader that follows the central directory (stored and DEFLATE, up to 4 GB; `zip::list`, `zip::extract`), and a
  small XML reader (`xml::parse`, numbers read in the C locale). Unpacking runs as a file job on a worker; the files
  go into the patch on the UI thread (AudioStore::importFile, as dropped files), from a folder each so the patch keeps
  their names.
- **Mapping** (`dawImport::readProject`, pure and unit tested against projects in the shapes a desktop music program writes, and a
  round trip through our export): note tracks → instrument, audio and effect tracks → audio tracks (an effect track
  keeps the sends to it), a group track → a group with its level and pan (deeper groups flatten), the master's
  channel → the master. Volume "linear" is gain (1 = 0 dB), pan "normalized" 0..1. A send at -inf that no lane moves
  is left out: some programs list one from every track to every effect track. Timeline clips keep place, length,
  playStart (the instance's offset), loop and fades; nested clips (audio sits one level down in some programs' files) are
  read through. Times in seconds count at the project tempo.
- **Audio**: warps that are a straight line give the clip tempo (48 beats over 19.2 s = 150) and its start; bent
  ones become warp markers. The project's sample rate counts the frames; the file's own rate wins when it differs.
  A file that can't be read leaves its clips showing it missing, so Find in a folder can bring it back.
- **Notes**: channel 0..15 → 1..16; per-note "transpose" (semitones), "timbre" and "pressure" (0..1, "linear" or
  "normalized"), times from the note's start (as §177 writes them). A one-line part's hand-over overlaps become
  ties (`ties::tieHandovers`, as MIDI import), so our own exports come back tied.
- **Lanes**: CC, pitch bend and channel pressure → MIDI control lanes (each CC one AUTO channel per track, eight at
  most); volume, pan and send parameters → mixer lanes on their track (master volume on the master).
- **The report** lists what had no place: plugins by track (the sound is rebuilt in Rack), plugin and mute lanes,
  gain/pan/formant note curves, tempo and time signature changes (Roll has one of each), and what passed a limit.
  Plays switches to Timeline when the project has timeline clips.
- Checked in the hidden Rack with real projects found online (a Canon arrangement with a warped guitar,
  the reference mixer demo), through a stand-in for the dialog tool (zenity draws nothing on the hidden display).

## 179. Clip control: launching clips from a MIDI controller (17 Nov)

- **User requests**: launching launcher clips from a MIDI controller. Looked at how it is done: pad grids that show a
  window of the launcher and light up to match it, MIDI learn for any control, and program changes for scenes. The
  user asked for all three ("industry standard, and flexibility"); the picks were agreed: Launchpad X, Launchpad
  Mini MK3, APC mini MK2, a generic 8x8 note grid, learn, and program changes.
- **One place**: Roll's own menu (Clip control), with its own MIDI input and output, beside the recording input. No
  new module: the Roll carries it (§153's lesson). Settings, learned controls and the devices are saved with the
  patch, not in project files (devices belong to a setup, like the recording input).
- **Pure logic** (`clipControl::decode`, `lights`, `moved`; unit tested): the module only owns the ports and calls
  the same launch, stop and scene functions a click calls, on the UI thread once a frame, so launches follow the
  launch quantize exactly as clicks do. A frame of delay (about 16 ms) is below any quantize; with quantize Off it is
  the same as a click's.
- **Protocols from the makers' programming guides**: Launchpads in Programmer mode (SysEx `F0 00 20 29 02 0C|0D 0E
  01 F7`, back with `00`), pads 11-88, right column CC 89-19, top row CC 91-98, channel 1 steady / 2 flashing / 3
  pulsing; APC mini MK2 pads 0-63 from the bottom left, track buttons 100-107, scene buttons 112-119, Shift 122,
  the channel picking brightness (2 = 50%), pulsing (9) or blinking (13). Both share one 128-colour list: a clip's
  colour lights the pad nearest it.
- **Layout**: pads launch (an empty pad stops its track when its slot has a stop square, as a click does); the right
  column or scene buttons launch scenes; APC track buttons stop tracks; arrows (APC: Shift + the last four track
  buttons) move the window a step; a Launchpad's top-right button stops all. Lights: a waiting clip dim in its
  colour, playing pulses, queued flashes, recording pulses red, a stop that waits flashes.
- **Learn**: a slot's or scene's menu → Learn MIDI; the next pressed note, CC or program change is bound. One
  control does one thing and one thing has one control (learning again replaces). A learned control wins over the
  grid. The learned slot shows a dot. Program change n launches scene n (first = 1 in the menus' counting).
- Only lights are sent; Tessera never moves a controller's faders. Checked in the hidden Rack with Rack's computer
  keyboard as the controller (grid and learn); the lights are unit tested only, no controller here.

## 180. Live input lights the keys; playheads never move the notes view (17 Nov)

- **Input lights.** A key held on any live input (MIDI, REC CV, keyboard play) lights on the piano roll keyboard
  with an accent outline (a faint accent fill when the clip isn't also playing it), and a faint accent band runs
  along its grid row. Drum lane names light the same way. The user chose: every incoming note lights, armed or not
  (it also shows the controller works); a look apart from playback, so playing along reads apart from the clip;
  and the row band, to show where the note would go.
- The engine's capture copy of each live note (sent always, track 0) now carries `inPitch`, the pitch before the
  song's key snapped it. Instrument tracks light the played pitch; drum tracks the incoming one, since that picks
  the lane. `HeldInput` counts holds on the UI thread, so a key held on two inputs stays lit until both let go.
- **Follow.** With playheads on the open clip, the piano roll never follows, whatever the follow setting: each
  playhead reads its own place, and following the clip's own position made the view jump. The View menu says so.

## 181. Hidden panes get a zero size; axes refuse sizes that aren't real numbers (17 Nov)

- Freeze, seen twice by the user: in-panel editor with the notes pane maximized (device strip open), then restore
  (top-right button) froze Rack, with memory growing to 8 GB. A crash dump showed `Ruler::drawTimeLabels` drawing
  lines without end: the arranger's time axis had an infinite width.
- Cause: `PaneStack::layout` never set the hidden pane's box, so it kept Rack's default infinite size. Hidden widgets
  still step, so the arranger fitted its time axis to that width. After restore with a short top pane
  (`topFraction` 0), the arranger's lanes were under `kMinViewSize`, so it skipped refitting, and the ruler drew to
  an infinite right edge.
- Fix: a hidden pane gets a zero-size box, and every axis takes view sizes through `viewSize()`, which turns
  anything not finite (or under 1 px) into 1. Reproduced and checked in the hidden Rack with the user's patch.
- Audit of the same kind of fault (17 Nov): every loop that steps through space or time, and every hidden widget
  that keeps stepping. Loops over ticks step by guarded amounts (grid spacing, snap, region length, playhead cycle,
  all checked > 0) and end at a guarded axis edge. Two more hidden views kept Rack's infinite size until first
  shown, the mixer in the lower pane and the audio editor (it fitted a zoom of 0 from it): both now get a zero size
  while hidden, and the audio editor ignores a size that isn't finite. Two drawings stepped a float along a whole
  note or clip, not just the part in view (a moved note's dashed outline, a missing file's stripes): a long one
  zoomed in took millions of steps, and past 2^24 px a float stops moving; both now draw only what is in view.
  `main` has none of these views; the pane and axis fix covers it (PR #21).

## 182. Copied modulators paste into any section (17 Nov)

- The user copied an LFO from the track and wanted to paste it into a device: a paste only went into the shown
  track's or clip's section (song modulators only into the song). Now the section you paste into decides:
  right-click a section or a modulator row in it → **Paste … into …**; right-click a card with only modulators
  copied → that card's DEVICE section; Ctrl+V uses the selected section, row or card the same way. Without such a
  target the old places hold, so copied devices with their track modulators still keep their moves.
- `pasteChainItems` takes an optional `into` place; every pasted modulator, song ones too, goes there, up to that
  section's limit. Moves out of reach from the new place go, counted in the message (a device's own modulator
  reaches only its device). Pasted names are numbered afresh where taken ("LFO 2").

## 183. Track Out inputs can be named (17 Nov)

- The mixer called each Track Out input strip "IN", "IN 1", "IN 2"; the user wanted to rename them, from the mixer
  and from the module. The name lives on the output module (`inputName`, saved in its patch data, like its Level),
  so it moves with the module; set from the strip's right-click **Rename…** or the module menu's **Input name**,
  one Rack undo step each. Empty goes back to the numbered name. Used by the input strip, the sends' FROM rows and
  the sources list. Effect loops keep the name of the module they feed.
- Same day: "N tracks play notes only" in the mixer was drawn over the Master strip's name when the tracks filled
  the width; it now takes only the free room after the last strip (shorter, or hidden, when there is none).

## 184. Next actions: clips that move on by themselves (17 Nov)

- **User request** (GitHub issue #20): after a few loops a clip plays the next one, a random one, and more. The user
  asked for as much flexibility as we can give. Agreed from a mockup with three boards (slot tag, clip menu,
  inspector).
- **Actions**: Keep looping (the default), Play next, Play previous, Play first, Play last, Play random (this clip
  too), Play other (never this clip), Round robin (next, wrapping to the first), Go back (the clip that played
  before), Stop. "Next" is the slot to the right: tracks are rows, scenes columns. Next and Previous stop at the ends;
  Round robin wraps. Play other with no other clip keeps playing.
- **Settings per clip** (`NextActionSettings`, saved in the clip as `next` only when it differs from the default):
  After a count of loops (default 4) or bars; How often (a chance, default Always) with an Otherwise action; Pick from
  the whole track or the clip's block (a run of clips between empty slots). A clip that plays once does its action
  when it ends, whatever the count. "How often" is not called "Chance": the CLIP section's dice row already is.
- **Engine**: the count runs from the launch. One launch line before it ends (the clip's own launch quantize, else the
  song's; at most the whole count), the action is rolled and its target goes into the track's queue as an ordinary
  launch for the count's end. So the target blinks yellow as any launch does, a random pick shows before it plays,
  stop and reset carry it out as they do any queued launch, and a launch by hand replaces it. A roll that comes out
  Keep looping starts a new count at the old one's end. The pick (`pickNextAction`) is pure model code with tests;
  the dice is the engine's own counter mixed with the play roll, so it allocates nothing.
- **Next actions switch** in the Launch ▾ menu (beside Record into timeline, and in the song menu when the header has
  no room): off holds every clip where it is, calls off a next action already waiting, and fades the slot tags. It is
  a performance switch saved with the patch, like Record into timeline, not an undo step. The mockup drew it as a
  header pill; the header has no room for a third control, so it joined the menu that holds the other launch switch.
- **Slot tag**: the action's icon and count at the slot's right ("→ 4", "↻ 8 bars"), counting while it plays ("2/4");
  the icon alone on a narrow slot, nothing when the name would lose its last 36 px.
- Not done: scene follow actions (a scene that launches the next scene), which the launcher design (S4) also plans;
  the timeline ignores next actions; MIDI and DAWproject export don't write them.

## 185. Back to the timeline: per track, from the Plays switch, or as a next action (18 Nov)

- **User report**: after launching a clip over the timeline, getting back took a trip through Clips and back to
  Timeline. The "Back to timeline" button on the ruler was added before the ruler, so the ruler covered it and took
  its clicks (since 2.0.0); shown, the user found it ugly and all-or-nothing.
- **Looked at** the reference app: each track's launcher row ends with a "switch playback to the timeline" button,
  mirroring its stop button at the row's start, plus one for all tracks at the end of the scene row; both act at once,
  not on the launch quantize. A clip's next action can also return the track to the timeline.
- **One track**: a ↩ per track row at the clips panel's right edge, only while the timeline plays (Plays on
  Timeline). It sits in a fixed column, not after the last scene, because the panel is usually narrower than its
  scenes and the end of the row would be scrolled away. Lit while the track plays a launched clip; faint (not hidden)
  while it plays the timeline, so the column never jumps. Acts at once, like the reference.
- **All tracks**: the user's idea. The Plays switch keeps its job (Clips silences the timeline on tracks with nothing
  launched; the panel's PLAYS and its CV map use it), and its lit Timeline half, which a click used to ignore, now
  brings every track back while any is away. The editor's half wears ↩ instead of ▶ then. On the panel the arrow
  squeezed the word against the pill's edges (the user: "doesn't look that good"), so there TIMELINE is outlined
  instead of filled: the timeline plays, but not on every track. No second all-tracks button: one control per job.
  The ruler button is gone.
- **Next action "Back to timeline"**: queued like any next action (kBackToTimeline in the track's queue), carried out
  at the end of the count; while Plays is on Clips there is no timeline to go back to, so the track stops.

## 186. Clips with nothing launched start the picked scene (18 Nov)

- **User report**: back on Clips after the timeline, nothing played; Play in Clips did nothing either. Going back to
  the timeline clears what each track launched, so Clips had nothing to play.
- **Rule**: while the clips play and no track plays or waits for a launched clip, the scene picked on the panel
  (PREV / NEXT / SCENE; the first by default) comes in: when the Plays switch moves to Clips (on the launch line while
  playing, ready to start while stopped), and when the transport's own start runs (the play button, RUN, the
  editor's play and play-from-here: `Engine::start`). Starts from a launch or a count-in call `play()` and are left
  alone, so a recording count-in never launches clips by itself. With anything launched, nothing changes.

## 187. Back to the timeline on the launch line, and per track while the clips play (18 Nov)

- **User requests**: "back to timeline" in Clips mode too, per track and for all, in the clip launcher; and it should
  respect the launch timing "just like the normal clip launcher". (The reference app returns at once; Tessera's
  launches wait for the launch quantize, so the return does too, for one rule.)
- **Per track state**: a track can follow the timeline in Clips mode (`onTimeline`), so one track plays the timeline
  while the others play clips. `followsArrangement` is: Timeline mode and not taken over, or Clips mode and sent back.
  Launching or stopping the track takes it off; switching the Plays switch starts afresh (Timeline: every track
  follows; Clips: none does). Reset clears it. The audio player, the piano roll's playhead and the editor's "plays the
  timeline" checks all read the same state (LauncherStatus::onTimeline).
- **Timing**: BackToArrangement events queue `kBackToTimeline` at the next line of the song's launch quantize (now
  while stopped, or with `immediate`), as a stop does; the ↩ blinks yellow while it waits. The timeline restarts from
  the line itself, so a note right on it plays. Setting the Plays switch to Timeline still switches at once.
- **Controls**: the ↩ column shows in both modes; a ↩ at its top (in the scene header row) sends every track back.
  The Timeline half of the Plays switch stays the all-back in Timeline mode (both are the same event). In Clips mode
  the all-back keeps the switch on Clips: every track follows the timeline on its own until the switch moves.
- **Display**: in Clips mode the timeline dims row by row, and a track on the timeline keeps its row (and the ruler)
  lit; its slots step back as in Timeline mode.
- The next action "Back to timeline" now does the same in Clips mode (it stopped the track before).

## 188. The clips panel as a grid; a title bar in taller slots; the own-devices card at every size (18 Nov)

- **User request**: "why is there a gap between tracks in the clip launcher, can't that be more like a grid?" Rows
  are track rows (48 px by default) but slots stopped at 30 px; an automation lane left a blank band.
- **Agreed from mockups** (canvas boards 4 and 5): a slot fills its row, kSlotGap (1 px) from its neighbours, with no
  height cap. From kSlotTitleBarFrom (52 px) a slot has a title bar kSlotTitleBar (22 px) high with the launch button
  and the name, and its notes take the full width below, as timeline clips look; shorter slots keep one line. A
  square button in the corner of a tall slot (board 5, A) was turned down: it left a hole under it.
- **Default track height 32 px** (was 48): the user showed the look they wanted, one line of slots like the old 30 px
  ones, as a grid. A 48 px row made 46 px slots whose square launch button squeezed the name. Tracks never resized
  (old patches too) take the new default; resized ones keep their height. Under 40 px an audio track's header hides
  its level line, as it did for short tracks before.
- **Lane rows** keep their height so the clips line up with the timeline, drawn as a quiet band with the column lines
  running through.
- **Own-devices mark** (board 6, the user read the old dot as MIDI): the same device card as wide slots, at 12 × 9 px
  on narrow ones, at the name row's right end (the name gives up its room); a tooltip says what it means, on or off.
  The dot is gone.

## 189. Emptying a clip's own chain sends it back to the track's devices (18 Nov)

- **User report**: after deleting a clip's devices the own-devices card still showed. Deleting them one by one left
  an own chain with nothing in it, which plays dry (skips the track's devices): a hidden state.
- **Rule**: removing or moving away the last device and modulator of a clip's own chain also turns the clip's own
  chain off (`hasOwnChain` false) in the same undo step, so the clip plays the track's devices and the card goes; a
  toast says "<clip> plays through the track's devices again". Devices ▸ Delete its own devices did this already.
  A clip can no longer play dry on purpose through an empty chain; an explicit choice for that can come later.

## 190. Moving between panes: ⟷ for the clips, folded bars, one key per view (18 Nov)

- **User requests**: a button to maximize the clip launcher across (in both editors), used with the pane maximize
  for a clips-only view; "very simple to navigate between the panes"; Notes and Mixer showed the same key (F4 was one
  toggle for both). Agreed from mockups (canvas boards 7 to 9).
- **⟷** (Icon::Widen / Narrow) does what F2 did: the clips take the room their scenes need at their usual column
  width, and the timeline keeps the rest, because a next action can send a track back to it (the user asked to keep
  it visible; stretching columns was turned down). With more scenes than fit, the timeline folds to a strip; the
  strip is drawn plain with the word TIMELINE and brings the timeline back on a click. The button sits beside the
  song pane's maximize in both editors (the panel editor has no room above the scene buttons; there it sits left
  of the full-editor button, and the folded strip is wider by that button so nothing covers the clips' ↩ column).
- **Folded bars**: a maximized pane no longer hides the other one completely. It folds to a kFoldedPaneBar (22 px)
  bar with its switch: Notes (Audio) · Devices · Mixer at the bottom, Clips · Timeline at the top (Clips brings the
  song pane back widened), and a restore arrow. Built into PaneStack, so both editors have it.
- **Revised the same day** (canvas board 10): the corner ⟷ was hard to read and crowded the narrow strip's ruler in
  the panel editor. It became a handle on the clips' right edge, in the scene buttons' row, half over each side: ›
  widens, ‹ narrows, in both editors and both states, shown only while widening reveals more scenes (or to narrow
  back). Folded past the room, the timeline is one tab from top to bottom (PaintedButton): the pane's maximize at its
  top, the panel editor's full-editor button stacked under it, then ‹ and TIMELINE; a click anywhere brings it back.
- **Keys**: F2 clips, F3 notes, F4 devices (was F3), F5 mixer: one key per view in screen order. A view key always
  shows its view, restoring a folded pane first; F2 with the song pane folded brings it back widened. Tab and
  Shift+Tab are unchanged.

## 191. Release bug batch: paste keeps notes, part lanes, one look per setting menu (23 Nov)

- **Paste and Duplicate remove nothing** (Trello: "I lose the original notes, VERY BAD"). The overlap rule (EDITOR_UX
  §4.3) still applies to a note dropped by a drag, but pasted or duplicated notes sit on top of what is there, so
  dragging them away leaves the notes under them.
- **A Curve modulator opens its settings column too**, beside its section like every modulator, as well as its drawing
  in the lower pane; a second click closes both. This undoes "A Curve modulator opens no popover" from §132: that
  complaint was about a floating dialog, and settings now open inline (D6), so the Curve gets the same amounts, Map to
  knobs and CV out as the others (Trello: "I don't see the same options for the curve").
- **Clips slots: the launch button is a strip down the slot's left side** (canvas board 5, option B), at most
  kSlotLaunchWidth wide, square in a short slot. From kSlotNameRowFrom tall the name sits at the top, right of the
  strip, and the notes fill the room below. Revises the title bar of §188.
- **Everything in the mixer can be automated** except groups (a lane belongs to a track). A Volume, Pan or Send lane
  has a `part` (SendFrom::key()): 0 for the whole track, else a drum lane, an input or the clips. The engine never
  plays part lanes as the track's fader; the audio player evaluates them once a block, plays the clips' own, and
  publishes the others in PartLevels on the output bus, which each output module reads every 32 samples in place of
  its saved level (a mixer drag still wins). Cost: one atomic load per lookup for a slot without lanes; slots are
  cleared only on a snapshot swap.
- **Playhead On is a setting like the others**: in the chip menu it is a submenu (Off / On, then Draw a curve and
  Modulate, automate…), and every playhead setting submenu uses the tags' two words. "Switch it on and off in time"
  is gone (the user: "that language should be unified").
- **No "Draw a curve" anywhere** (the user: "remove completely… we already have modulators"). A setting moves only
  through **Modulate, automate…**; a Curve is a modulator picked like the others. Picking Curve under Modulate with ›
  A new modulator… makes it turn the setting all the way and names it after the setting (animateWithCurve, now for
  any modulator section). The lower pane's "empty curve waiting for a first point" state is gone with it.
- **Enter is Stop** (stopped: back to the start), as the ■ button.
- **DAWproject clips that `reference` another clip's timeline** are read through it (a real project had 38).

## 192. The mix's per-sample work packed for a busy rack (23 Nov)

- **Measured with Rack's meters** on a real patch (9 tracks back on Track Out IN, a drum track's lane INs, synths
  and a reverb between them): Roll 7.2% stopped, 9.0% playing; timers inside it put 1,250 ns of each sample (of
  20,833 at 48 kHz) in the audio player while stopped. Alone (the same song, no output modules) it was 1.8%.
- **Why**: between two of Tessera's samples Rack runs every other module, so the player's state is fetched from
  memory again each sample. A warm cache halves the cost (benchmark: "mixing what comes back on Track Out IN").
- **What changed**: each track's per-sample state comes first in TrackRun (two cache lines), the snapshot carries
  one MixHot line per track with its slots inline, a track without audio clips skips the clip work and its six
  voice records (an `anyVoice` flag), and the delay lines are written only while some track needs a delay.
- **Result**: about 6.2% stopped and 7.3% playing on the same patch (averages of five meter readings on a loaded
  machine); the benchmark went from about 1,600 to 1,000 ns a sample. Further gains need the player's state laid
  out by field across tracks; left for after the release.

## 193. Seven more Arpeggiator patterns, related ones side by side (23 Nov)

- **User request** (a list of patterns from another program): added Converge & diverge, Thumb up, Thumb up-down,
  Pinky up, Pinky up-down, Random other and Shuffle; renamed Up-down full / Down-up full to **Up & down** / **Down &
  up**, and Shuffled to **Random once** (it keeps one order per set of notes; Shuffle mixes again every round).
- The order keeps related patterns together, so the list was reordered: schema 16, and growArpPatterns finds each
  saved pattern by name (lanes, modulators and curves on it too).
- The patterns that keep an order share one function, chain::arpOrderIndex, with the card's picture, so the picture
  always draws what plays.

## 194. Modulators move by drag, copy with Ctrl (23 Nov)

- Agreed from canvas board 4: drag a row (a Macro by its colour dot) to another section to move it, keeping its ID;
  Ctrl+drag copies, with a green "+ Copy" on the dragged row. The section under the pointer lights up; amber with a
  count when moves would go out of reach (modulatorLanding). A copied Curve keeps only moves to things copied with it.

## 195. Idle costs next to nothing: sleeping tracks, listening rests, quiet flags (23 Nov)

- **User**: "Performance on idle is not tolerable." Measured with cycle counters inside Roll and Rack's meters on a
  real patch (9 tracks back on Track Out IN, effect loops, a Track Out on the master).
- **Engine**: stopped, a track's lanes hold still, so once nothing has woken it for kSettleTicks control ticks (past
  the longest slew) a track whose modulators send no CV out sleeps (idleUntil = kAsleep) until wakeAll(). Knob lanes
  are skipped while stopped, and settled modulators run at an eighth of the control rate (their graphs and the knobs
  live notes read; a live note wakes everything).
- **Mixer**: a track rests once its whole sound (clips, INs, what is sent to it) has been under kQuietVolts (1 mV,
  80 dB under 10 V; synths leave a noise floor of a fraction of that) for a block, longer than its delay
  compensation or an effect loop's round trip. Resting, it listens: output modules raise a per-slot "loud" flag on the
  return bus when they write sound, the flags share one cache line, and a resting track wakes on the sample they rise.
  A send counts as feeding its receiver only while it carries sound. With every track resting the track loop is
  skipped; the master's chain rests the same way; stopped with no INs at all, whole samples are skipped inside a
  block. A resting track's delay line is marked empty instead of written, and its OUT frame written only until both
  halves of the double buffer hold silence.
- **Module**: launcher status publishes at 256 samples (about 190 Hz), the MIDI queue is only asked while a device is
  picked, and the scene, launch and reset jacks are only read with a cable.
- **Result**: the patch's Roll went from about 6.2% to 2.3% of a sample stopped, and 7.3% to about 5% playing (Rack's
  meter, five readings each); about the level of a Drum Out on the same machine.
- **Fixed after review**: slowed modulators move by the time that passed (a free LFO, an envelope and a Note
  follower ran 8 times slower while stopped), and a modulator that turns another module's knob keeps the full rate,
  like one that sends CV out (DEVICES.md §3), so the mapped knob moves as smoothly as before.

## 196. A device card folds to a rail; both folds are saved (23 Nov)

- Agreed from canvas board 3: two folds, each with its own arrow. The arrow before a card's power dot folds the whole
  device to a 30 px rail (arrow, power dot, name up the rail, a dot per modulator at its foot; a dot opens that
  modulator's settings beside the rail). The arrow at the top of the DEVICE section folds only the modulators, as
  before. Opening the card brings the section back as it was.
- Both are view settings, not song data, so they never land in undo; unlike the other strip folds they are saved with
  the patch (EditorState foldedDevices, deviceModsOpen), because a long chain is folded on purpose and should stay so.
- Folding a card closes its open modulator's settings, the same as folding a section.

## 197. Parts, sends and receives as rows under a track (23 Nov)

- **User** (Trello): "sub-tracks in the main track header, so the user can mix them without opening the mixer". Agreed
  from canvas board 5: a track opens to its parts (the mixer's lane and input strips), its own sends and the sends it
  receives; a part with sends has its own arrow and opens to them one step further in. 24 px rows. No counts in
  words: a dot per row the fold would open, in that row's colour.
- The rows are TrackRow::Kind::Mix, built by buildTrackRows from a MixRowsSpec (the parts per track, from
  sendActions::sendingParts, and the open folds), so they scroll and line up with the arranger like lane rows.
- **One fold for the headers and the mixer**: EditorState::openMix, (track, part key), saved with the patch. The
  mixer's track strips now start folded too (they started open); the master keeps its own fold.
- A part has the same controls as its mixer strip: level and pan, and M and S on an input (drum lanes have none).
  Input solo moved into sources::toggleInputSolo so both places behave the same. Effect loops stay in the mixer: their
  fader is a Mix, not a level.
- The dots sit three to a line, at most two lines, so a big kit's fold leaves the track name its room in a narrow
  column; the names of the rows under a track line up past the widest fold among its parts.

## 198. A track says where its notes or sound come from, in words (23 Nov)

- **User** (Trello): "If a track has input from another track there should be some kind of visibility in the track."
  Agreed from canvas board 6, option A, after "icons only" was turned down: small grey words with an arrow in the
  source's colour, "← Bass" for a track whose Input is another track's notes, "← 2 sends (Drums, Keys)" for one that
  receives sends. A click opens the menu that sets it (Input, then who sends).
- The default header column (190 px) leaves no room for words after a name, so a track that plays another track's
  notes opens one line taller (like the level line rule: unless the user set its height) and the words get a line of
  their own, under the name or under the level line. Receiving tracks don't grow: their sends already show as mix
  rows and dots (§197); their words show only where there is room.

## 199. Header column width, renaming parts, inputs named after what feeds them (23 Nov)

- **User**: no fader on part rows in the in-panel editor; the headers should resize sideways; parts should be
  renameable and named automatically; input names didn't say which device feeds them.
- A part row keeps its level first: in a narrow column the pan goes (it stays in the mixer), then the name shortens
  to 26 px; the level stays at least 36 px.
- The column's right edge drags its width (100 to 400 px, ViewState::headerWidth, per editor, saved); double-click
  goes back to the usual width.
- A drum lane's or an input's name is edited in place (double-click, or Rename… in its menu), through the same
  commands as the piano roll lane and the mixer strip.
- An input with no name given is named after the module whose cable goes into its IN (sources::patchedFrom), else IN;
  an unnamed drum lane after the module patched into its lane IN. The name follows the cable, so swapping a synth
  renames it; a typed name stays.
- **User**: no automation in a part row's right-click menu. A part's menu now has Automate its level / its pan in the
  timeline (the part lanes of §191); a part's or send's row follows its lane while it plays and wears the lane's ring,
  as the mixer strip does.
- **User**: meters on every header row, without much cost. A part row reads the meter its mixer strip reads (lane IN
  and input meters the audio thread keeps anyway); a send row shows its sender's (or part's) level times the send's
  gain, worked out on the UI thread, so the audio thread does no new work. An estimate for a send, not a measurement.

## 200. Old tile velocity scales go into the notes (23 Nov)

- **Found** replaying songs saved by 2.0.0-2.0.10 in main's engine and this branch's: tiles with a velocity scale
  (§160 dropped it, and "velScale" was ignored) played louder or softer than before. **User** agreed to convert them.
- On load, each scale is multiplied into the velocities of the notes the tile plays (clamped to 0..1, as main did).
  The clip itself takes it when no use plays the clip at 100%; tiles with another scale, or sharing the clip with a
  launcher slot or a 100% tile, get a copy (as Make unique makes), one per scale. Copies are taken before any clip is
  scaled. The three real songs that had scales now play note for note as on main.

## 201. One arrow per track: lanes, parts and sends in one tree (23 Nov)

- **User**: "when i expand a track for subtrack i should be able to view automations in the same view (because right
  now is confusing with two different expansions)". Agreed with my suggestion: one arrow, lanes under what they move.
- The arrow after the track number (the mix fold of §197, still shared with the mixer) opens, in order: the track's
  own lanes, each part (behind its own arrow: the part's Volume and Pan lanes, then its sends, each send with its
  Send lane right under it), the track's sends (each with its Send lane), the sends it receives, "+ Add automation
  lane". A lane whose part or send went sits with the track's own lanes, so nothing hides.
- The lanes arrow between Arm and M is gone; Arm moves next to M. The track's arrow is always drawn, dim while only
  the add-lane row is under it. Dots count lanes too.
- Every way of making or showing a lane opens the track, and the part when the lane is a part's
  (EditorState::showLaneRows). The track menu's "Show automation lanes" is "Show lanes, parts and sends".
- The Master row keeps its own lanes button. A patch saved with a track's lanes open opens that track once.

## 202. A Motion's moved notes show whatever moves its settings (23 Nov)

- **User**: a lane on a Motion setting, then an LFO on it, moved the sound but not the note in the piano roll;
  "this should be generalized. I don't want to go back to this issue".
- One model function draws every moved note, render::motionMoveLive, mirroring Engine::motionKnob: the Motion's knob
  (lanes, every modulator except "Per pass" ones) plus its "Per pass" modulators at the note's pass, through the Motion
  in the chain the clip plays through (its own chain while it plays one).
- When playheads may read the note at any moment, the knob is the engine's own right now (TesseraModule::knobNow), so
  anything that moves it shows. Otherwise it is worked out for when the note plays: track lanes at the song tick,
  the clip's own lanes at the note's place, and modulators that depend on the song alone (Curve, synced LFO not
  restarting per note, Steps, Ramp, Random with the engine's roll, Macro) read then with their settings as the engine
  holds them now; the others (free LFO, LFO restarting per note, Envelope, Note) give their output now.
- A new modulator type must be sorted into one of those groups in movesWithSong / mods::perPass; the test "the piano
  roll moves a Motion's note as the engine does, whatever moves its settings" walks through every type.

## 203. Branch devices have modulators of their own (27 Nov)

- **User**: "I can't add modulators to a device inside a playhead's chain". The branch card already drew a DEVICE
  section with a **+**, but the modulator it added could not be found, never ran, and was dropped on load.
- A branch device's modulators are Device-level modulators like any other: they reach only that device's knobs and
  restart with the track's notes. Every walk over a chain's modulators (lookup, forEachModulator, the song's repair,
  copies, paste, export with devices applied) now visits each device's playheads' branches too.
- Copying a branch device or a playhead renews its modulators' ids and points their routes at the copy.

## 204. Tuplet grids, and quintuplet and septuplet lengths in devices (27 Nov)

- **User**: a GitHub user asked for a grid "based on an arbitrary subdivision of any tuplet" (5s and 7s, even 11s),
  since writing tuplet grooves otherwise means chopping or squashing notes. The user also missed speeds and
  divisions in devices (a playhead's Rate). Asked to research other apps and "do your best on both".
- **What other apps do** (researched, not named here): the usual shape is a note value plus a fixed group of 3, 5 or 7;
  only one lets you type any number. None keeps the grid per clip. So the tuplet is part of the editor's one snap
  setting, and any number 3–32 can be typed.
- **Snap: a Tuplet submenu** replaces the Triplet switch (3, 5, 6, 7, 9, 11, 13, a typed number). N steps fit in the
  time of the power of two below N, as written music counts (3:2, 5:4, 7:4, 9:8), so 1/16 with 7 is seven a beat and
  1/8 with 3 is the old triplet grid. Triplet stays its own feel (GridFeel::Triplet), with Ctrl+3 and saved patches.
- **Fractional steps, not a finer tick.** A beat is 960 ticks; 3s and 5s divide it, 7s and 11s don't. Changing kPpq
  would touch every saved song. Instead the grid step is a double and line k sits at round(k × step) (gridLine,
  snapPosition, nextGridLine, gridLineBefore): under half a tick off (0.26 ms at 120 BPM), never growing, and every
  beat exact. Anything that walked the grid by adding the step (drawing, painting, step input, nudges, the grid lines,
  automation steps) now walks line by line; a note one step long ends on the next line, so notes in a row meet.
  Nudge and Lengthen move the selection's first note to the next line and keep the others' distance from it.
- **Quantize and select by grid** take a fractional grid too; their dialog adds 1/8 and 1/16 quintuplets and
  septuplets after the old choices. Arpeggiate, Connect and Euclidean keep whole-tick grids (they lay notes one after
  another, which a fractional step would let drift without the per-line rounding).
- **The length scale** (§156) gains quintuplets (5:4) and septuplets (7:4) from 1/64 to 1/4, and 1/64 T and 1/64 D. The
  picker shows them as two more rows; typing "1/16 7:4", "1/16 sept" or "1/28" finds them. Note devices' and modulators'
  rates are no longer rounded to whole ticks (rateTicks returns a double), so a 1/16 7:4 Arpeggiator stays on the beat.
- **A playhead's Rate** gains fives (1/5x and 5x, 2/5x and 5/2x, 3/5x and 5/3x), sevens (1/7x and 7x, 4/7x and 7/4x),
  and 1/48x, 48x, 1/64x, 64x. Long rows wrap onto a second row in the picker. Reading a step of the song at 64x can
  wrap a short Piece hundreds of times, so MIDI export and the heard-notes check read up to 256 sweeps a step
  (the engine reads one sample at a time and stays at 16).
- **Drum lanes** offer only steps that are whole ticks: quintuplets yes, septuplets no (a lane saves its step in ticks
  and its loop would drift). Septuplet hits can be drawn with the tuplet snap grid.
- **Schema 17.** Saved choices keep their length by name (growTupletLengths), lanes and curves on them too, in track and
  clip chains and branches. Songs before 11 already map into today's lists in unifyLengths.

## 205. Tempo changes, time signature changes, and the song pane's grid and key (27 Nov)

- **User**: asked for tempo automation, checked against DAWproject, and time signature changes in the same piece of
  work; and noticed the grid and the key chip were only in the piano roll ("in the timeline the scale selector should
  pick the scale for the whole song"). Chose: turning the TEMPO knob shifts the lane; the timeline gets its own grid,
  as other apps give each panel its own; the chips go where they look best.
- **The tempo lane is a Master lane** (LaneDrive::Tempo), beside the master's Volume lane, so drawing, curves, steps,
  copy, undo and saving come from automation lanes. Its range is BPM added to the TEMPO knob (±5 to ±160, symmetric,
  so the lane's middle adds nothing). DECISIONS §1 stands: tempo stays a Rack param, CV and MIDI mapping still work,
  and the lane rides on top. A master with a tempo lane shows its row even in a song without sound.
- **The engine reads the lane at the control rate** (every 32 samples) at the song position, only in Timeline mode
  and with no CLOCK cable (setTempoLaneOn). No allocation: the points come in the snapshot. Clips mode and scene
  tempos work as before. The BPM field shows the tempo playing; a drag still turns the knob.
- **TempoMap** (model) turns ticks into seconds exactly for files: straight lines in BPM between nodes, curves traced
  every 1/32. MIDI export writes steps, a ramp as one every 1/16 lasting exactly that stretch's time; DAWproject
  writes TempoAutomation (RealPoints in beats, unit bpm, hold or linear, Target = Transport Tempo). Both importers
  read every change back (tempoLaneOf: the knob takes the first tempo, the range the smallest that holds them).
  Envelopes and hertz LFOs in exported notes still time at the knob's tempo.
- **Audio clips** need no new code: renders already follow the tempo once it has held for half a second (§5.2 of the
  audio design), so steady stretches play clean and ramps play the quick, tape-like version.
- **Time signature changes** are `Song::meterChanges` (tick, signature), after `Song::timeSig`. A change starts a new
  bar where it is (one inside a bar cuts it short), so later edits never leave a change off a bar line. `Meter` reads
  the bars. Only the song's timeline follows them: the ruler, the grid, bar snapping, the metronome, launch lines
  (a grid of N bars counts N bars of each section), song positions, MIDI (time signature events) and DAWproject
  (TimeSignatureAutomation). Clips, devices and lengths in bars keep counting in the first signature, so a clip looks
  the same wherever it plays.
- **On the ruler**: right-click → "Time signature from bar N" (common ones, or beats and unit); a chip per change
  (and one at bar 1 while there are changes) to click for its menu or drag to another bar line.
- **The song pane's grid** is `EditorState::songSnap` with a chip in the corner. TimeGrid snaps each stretch of one
  signature from its own start, and every change is a line. Ctrl+1–4 act on the pane under the mouse. "Snap to other
  notes" isn't offered there: clips always stick to edges, markers and the loop.
- **The corner gets a second row** (it is 54 px tall and the tools are 18): **Snap ▾** and the **song key** chip,
  which opens the key picker for the song alone (no clip tab, no row switches: those are about the piano roll's
  rows). The piano roll's key chip stays: it shows the key the clip plays in.
- **Revised the same day: the chips moved to the top bar** in the full editor, after 4/4 (**Key A Minor ▾**,
  **Snap Adaptive ▾**). In the corner nobody found them; the bar already holds the song's tempo and meter. They hide
  after undo and redo when the window is narrow.
- **The in-panel editor** has no bar. A second corner row was tried and rejected; it shows them as two icons after
  the tools (a grid, a sharp sign), one row, with the current setting in the tooltip. To make room its transport
  buttons are 16 px like the tools, and the panel's default track column is 168 px (patches saved with the old
  150 get 168). A column dragged narrower puts them in the ▾ menu.

## 206. More drum kits, and imported drum lanes named by the kit that fits (28 Nov)

- **User** asked for more industry-standard drum kits, after exporting a large library of played drum grooves to
  MIDI for use in Tessera.
- **Five kits join Standard 8 and 16 GM-ish**, all on General MIDI notes so files and samplers line up: Acoustic 16
  (a rock kit with articulations, the e-drum and acoustic-sampler layout: two rack toms, two floor toms, rimshot,
  side stick, pedal hat, two crashes, China, ride and bell), Classic machine 16 and Dance machine 11 (the voices of
  the two classic drum machines, on the notes their MIDI versions use), Pads 36-51 (a 4×4 pad grid, one lane per
  pad) and Percussion 16 (the General MIDI Latin percussion). Each fits the 16-lane limit. The names describe the
  sound, never a product. Kits stay lane lists, so nothing is saved differently.
- **MIDI import** used to name lanes from 16 GM-ish only and call the rest "Note N". Now the kit with lanes for the
  most of the file's notes gives the names, order and choke groups (Acoustic 16 on a tie, since grooves are mostly
  played on a kit), the rest get General MIDI names (`gmDrumName`, notes 27-87 with the GM2 extras), every hat
  chokes the others, and each lane gets its own colour as kits do.

## 207. Import MIDI into a track's first empty space (28 Nov)

- **User** asked for "Import MIDI" on a track's right-click menu that puts the file in the earliest empty space of
  that track, for dropping grooves in one after another.
- **Import MIDI file…** in the track menu (note and drum tracks, one track clicked). `arrange::firstFreeBar` finds
  the first bar line from bar 1 where the whole clip fits without touching another clip; after the last clip when no
  gap is long enough. Bar lines follow the song's time signature changes. A file with several parts asks which, as
  the other imports do. A toast names the bar, since the spot may be off screen. One undo step.
- The empty-row item **Import MIDI file here…** stays: it places at the click.

## 208. The time signature is two numbers to drag, scroll or type; swing gets its own chip (28 Nov)

- **User** asked for a better way to change the time signature than nested menus, as other apps do it. Chose, from a
  mockup: two number cells in the top bar, the same cells on the ruler's chips, and swing on its own chip.
- **Top bar** (`MeterField`): **4 / 4** with no menu. Up or down on the top number steps the beats (1-32), on the
  bottom one the beat unit (1, 2, 4, 8, 16, 32), one step per 10 px; the wheel steps once per notch; double-click
  types ("7/8", "7 8", or a lone number for the beats; `parseTimeSig`). A drag previews and commits on release, so
  each drag, notch or typed value is one undo step. The half under the pointer is lit.
- **Ruler chips** work the same way: a press that goes up or down changes the number pressed, one that goes sideways
  moves the change (the song's own chip at bar 1 never moves); the wheel steps; double-click types; right-click has
  **Type a time signature…** and **Remove this change**. Double-click in the time row stays "play from here", so a
  new change comes from the ruler's right-click: one flat item, **Time signature from bar N…**, which opens the typed
  field at the pointer, like renaming a marker.
- **Swing ▾** is a chip of its own after the time signature, with the same menu as before, saying **Swing 66%** when
  on. One control per idea: the old chip mixed both.

## 209. Ghost clips: a track that takes another track's notes shows that track's clips in its row (29 Nov)

- **User** asked for an indicator on the timeline for a track whose Input is another track's notes. Chose, from a
  mockup: a faint copy with notes, and double-click to open the source clip.
- **Drawn** under the row's own clips and only where it has none (`drawGhost`, its `covered` spans): a faint body
  and a dashed border in the source clip's colour, its notes at low strength, and "From <track>: <clip>" at the
  start of the first stretch wide enough. Every timeline clip of the source shows, whether the track listens before
  or after the source's devices, so after devices (an arpeggio) the notes drawn are the ones written. Only the
  direct source shows, not what that track listens to in turn. Audio clips have no notes and draw no ghost.
- **Not a clip**: not hit-tested, selected, moved or cut. Clicks and drags fall through to the empty row, so own
  clips are drawn over a ghost as anywhere. A double-click opens the source clip (`ghostAt`) in place of creating a
  one-bar clip there; Draw and **Create clip here** still make one. A tooltip says so.
- The clip layer already redraws on every song change, so ghosts follow the source's edits.

## 210. A synced LFO on Restart: Free keeps going across the song loop (19 Dec)

Seen in 2.1.x: a 16-bar synced sine in a shorter song loop jumped back to its start at every
wrap, though Restart was Free. A synced LFO took its phase from the song position, which jumps back at the wrap.
- **Free means free**: a synced LFO on Restart: Free counts from the song position as if the loop never jumped back
  (`Clock::unlooped`, the engine's `loopShift`). A seek or reset starts the count again from the song position, so
  it still lines up with the bars.
- **Unchanged**: Each bar and Each note, free (Hz) LFOs, the other modulators, and offline renders (export, bounce),
  which never loop. An LFO whose length divides the loop plays exactly as before.
- Old songs: only a synced, Free LFO longer than the loop (or not dividing it) sounds different while the song loop
  is on, and that difference is the jump this removes.

## 211. Modulators on automation lanes: every output goes through a lane (20 Dec)

Seen in 2.1.x: a user looked for the LFOs ("Where is everything?"), gave up and used an automation lane with
"Automate a knob", which worked well; finding modulators took much longer, and then
"Map to knobs" turned out to mean Tessera's own settings, not their filter. Rack users move the patch through jacks,
knob mapping and recordings, so the lane is where they look. Agreed with the user from a mockup; built so the
modulator set doesn't grow (no new kinds, panes or modules).
- **Add a lane moved by a modulator**: the add-lane menu has **Modulator ›** LFO, Steps, Random, Curve, Ramp
  (track lanes, not the Master). One undo step makes the lane on the next free AUTO channel and a track modulator
  routed to it (`addLaneModulator`: an LFO made unipolar at full amount, so it sweeps an empty lane; a Curve at half
  amount over a lane with one point in the middle, so a point's height is the channel's value). Its settings open
  in the strip. The lane is named after the modulator. It does not start a knob learn: the user found being sent to
  the rack unasked wrong (20 Dec), so mapping stays a choice, **Map a knob** in the lane menu (it says Map another
  knob once the lane has one).
- **No new link**: a lane's modulators are the ones with an AutoChannel route to its track and channel
  (`laneModulators`); the engine already added them onto the channel, and knobs a lane turns already followed the
  channel. Only fix: a lane with no points now turns its knobs when a modulator moves its channel.
- **Seen where it plays**: the lane header shows a chip per modulator that opens it (`showModulator`); the lane
  draws the channel (points plus modulators that follow the song, `render::modulationAt`) every 3 px, live like the
  rest of the lane; Auto Out says what drives each jack ("drawn", "~ LFO 1", both).
- **Lane menu**: Modulators on this lane (open, delete, or take off this lane when it moves more), **Convert to
  points** (samples lane plus modulators over the song, at least 16 bars, thins at 1%, deletes the modulators; clip
  lanes on the channel stay out of it), **Add a modulator** (its start: §252).
- **One way to the patch**: CV out lists the track's lanes and New lane, and reaches a Rack knob only through a new
  lane. "Map to knobs" became **Map to settings**. Old songs keep any direct RackKnob route working and listed in
  Moves; nothing is converted on load.
- **A lane owns its modulators' link to its channel** (found in testing, 20 Dec: a deleted LFO lane's LFO showed up
  on the next lane on that channel). **Delete lane** (`deleteLane`) takes the modulators with it: one that moves
  nothing else is deleted, one that does keeps its other moves. **Output** (`setLaneOutput`) moves their routes to
  the new channel with their amounts. Both leave the modulators alone while another lane of the track stays on the
  old channel, and both are one undo step. A new lane (also a recorded MIDI control's) takes a channel no modulator
  moves (`freeLaneOutput`), so routes kept from before this change, sent to an AUTO channel with no lane, don't
  land on a new lane unless every other channel is taken. Nothing is cleaned up on load.
- **Not now**: clip lanes with their own modulators; scenes that capture knob positions.
- **After a UX check (21 Dec)**: the lane menu's **Bipolar** is now **Rests in the middle**, so it is not mistaken for
  a modulator's Bipolar on the same lane. **Learn** became **Learn what to record**, so it reads apart from **Map a
  knob**, which also says "touch". The point tools grey out on a lane with no points. The device strip shows an
  open modulator's settings only on its own track or clip. The modulator browser's descriptions now say what each
  modulator is, in the manual's words, not how it feels. **Convert to points** fits curved segments
  (`autoEdits::fitCurves`: plain, bent or S-shaped, within 1%, cut at each peak first), so a sine takes about two
  points a cycle, not eight. The lane's volt labels get a backing so a wave can't hide them. Auto Out leaves out the
  "~ LFO" line on a lane named after its only modulator. An in-note curve lane with nothing drawn yet says "Drag
  from a note's line to draw its curve", as an empty automation lane says how to add a point.

## 212. Note curves: more curves inside each note, sent per voice (20 Dec, issue #24)

- **The ask**: more per-note curves than Timbre and Pressure, each on its own output, so one chord can sweep a
  filter per voice. Mockup: https://claude.ai/artifact/3qLFmsrYWeDVHKYnbRBGWN.
- **Model**: a track holds up to 8 note curves (`Track::noteCurves`, `NoteCurveDef{slot, name, outputIndex}`). Each
  note keeps its points by slot (`Note::curves`); a missing or empty slot is flat 0, and `sameCurves` treats them as
  equal, so a note with no curves stays cheap. Slots are kept when a curve is deleted, and a new curve on a slot
  starts by clearing that slot's points (in the same undo step), so old points never come back.
- **Channels**: a note curve takes an AUTO channel no lane drives (`autoChannelTaken`); lanes, recorded MIDI lanes
  and Output menus skip channels a note curve holds. A note curve's channel ignores modulators: they move lanes.
- **Output**: Auto Out sends a note curve's jack as poly, one channel per voice (drums: per drum output), and draws a
  thin bar per voice. Track Out's poly AUTO jack has one channel per AUTO channel, so it carries the note that
  started last (drums: the lane hit last).
- **Editing**: managed in the piano roll's lower lane menu (Add note curve, then Rename…, Output, Delete note curve
  while one is shown), not as new header rows in the song pane as the mockup drew: the curves live inside notes,
  like Timbre, so they sit with Timbre. Adding one shows its lane and asks for nothing more (no rename field opens).
  Drum hits get an inspector row for the shown curve; regular notes don't, as they have none for Timbre either.
- **Note modulator**: Follows gains Curve 1..8 after Pressure; the menu lists only the track's curves by name.
  Schema 18 moves saved Follows choices to the longer list by name (`growNoteFollows`). Timbre, Pressure and the
  note curves are read along the note while it plays, then hold their end (they were read at the note's start, so a
  drawn sweep was one step). The engine samples the curves 32 times across the note at its start, on the stack; each
  modulator keeps only the curve it follows (`State::shape`, 130 bytes a slot, about 0.6 MB for all slots). A
  Follows change mid-note reads the start value until the next note.
- **Paste**: copied notes carry the names of their track's note curves; pasting puts each curve's points on the
  target track's curve of the same name (the same slot first, for two curves with one name) and drops the rest.
- **No Auto Out**: the curve's menu says "No Auto Out follows this track" when none does, since nothing else would
  show that the curve goes nowhere. A per-voice jack on a mono input gives voice 1, as Rack's poly rules say.
- **Export**: MIDI with MPE writes each note curve as its AUTO channel's CC on the note's channel. Flatten and Off
  leave them out (a shared channel can't hold one value per note). DAWproject has no place for them.

## 213. Curves rest at 0 V, and note curves get a range (21 Dec)

Step 1 of [docs/design/CURVES.md](design/CURVES.md) (one curve toolbox everywhere). Mockups:
https://claude.ai/artifact/FrqNb3JXzRoSCSfyk8XE7g.

- **Rest**: a curve with nothing drawn sends 0 V, or the end of its range nearest 0 V (`restInRange`). "Rests in the
  middle" (`AutomationEnvelope::bipolar`) is gone: with Range as Top and Bottom it was a second way to say where the
  middle is, and users read it as a modulator's Bipolar. The tempo lane (±BPM) and MIDI pitch-bend lanes were
  already centred on 0, so they rest where they did. Knob lanes (0..1) rest at the bottom, as before.
- **Old files**: every older file saved "bipolar" for every lane, and new files never do, so the key itself marks an
  older lane. An older lane with no points whose rest moved gets one point at its old rest, so it sends what it did
  (an empty 0..10 V lane that rested in the middle keeps sending 5 V). An older lane with points sends the same; only
  a later edit that fills a span with the rest (clear, paste) uses 0 V. Schema 19, so an older build warns: it would
  read new lanes as resting at the bottom.
- **Note curves**: `NoteCurveDef` gains `rangeMin`/`rangeMax` (default 0..10 V, written to files only when changed,
  so existing files load as they played). The engine sends `lo + value * (hi − lo)`, and the rest volts for a voice
  or drum hit with nothing drawn (`DrumCurve::drawn` says which slots a hit has). Points keep their 0..1 height when
  the range changes. MPE export sends the rest as the CC at the same height (64 on −5..5 V). The Note modulator
  still follows the 0..1 height.
- **Range menu**: one `appendVoltageRangeItems` for lanes and note curves: the presets, Top and Bottom fields (−12 to
  12 V, a Unicode minus is read too; a bottom not below the top is ignored), and a line saying what nothing drawn
  sends. Each change is one undo step.
- **Points are easier to grab**: in the lower lane a point now wins within 8 px, as far as a press reaches to add a
  point (it was 5 px, so a press 6 to 8 px from the first point of a note added a new point instead). Bend handles
  keep 5 px, and win only when nearer than the nearest point.
- **Readouts**: dragging a note curve shows volts ("Cutoff 2.50 V"), not %. The inspector's note-curve field still
  shows the start height in %; that moves with the step 4 work on notes.

## 214. The curve toolbox on automation lanes (21 Dec)

Step 2 of [docs/design/CURVES.md](design/CURVES.md).

- **When it shows**: a press on a lane, or on its name, makes it the edited lane (`AutoSelection::lane`). In the song
  pane the corner's tools (tool switch, snap, key, launch quantize, stop all) then give way to the toolbox, which
  also takes the clips' top row when the clips show. In the piano roll a clip lane's toolbox takes the note tools'
  place and keeps the snap button, since Quantize and part picking use its grid. **Clips** / **Notes** at its left
  goes back. Esc first lets go of the picked part and points, then leaves the toolbox. Hidden while the clips cover
  the timeline, since no lane shows then.
- **Icons**: `ToolButton` draws line icons from short SVG paths on a 20 × 20 grid (`draw::linePaths`), the same
  drawings as the mockup. No image files and no per-frame allocation besides the path parse.
- **Part, not box**: Select's drag from empty space picks a time part (`curveEdits::Part`, snapped; Alt free) and the
  points in it. Shift+drag still boxes points. Every Change acts on the part, or the whole lane with none picked.
  The model cuts the curve at the part's edges and joins it back, so the curve outside never moves (tested for every
  change, Scale and Offset). The transform box hides while a part is picked, so there is one set of handles.
- **Smooth** first evens out wiggles shorter than a grid step, then makes each segment between two turns (a peak or
  a dip) ease in and out. Averaging each point with its neighbours, as tried first, flattened a drawn zigzag into a
  line: a user asking to soften corners expects the wave to stay.
- **Copy shape / Paste shape** keep the shape's times as fractions of its length, so it fits any part on any lane.
  With a part picked, Ctrl+C / Ctrl+V do this; without one they copy points as before.
- **Line**: a tool of its own (`EditorState::lineTool`, with Draw), and Shift while drawing. Alt still works.
- **Menu**: the lane menu lists the same actions under "Curve: the picked part" or "Curve: the whole lane", with
  Randomize and Stamp a shape kept until step 3 replaces them with Jitter and the shapes. Quantize in the menu uses
  the editor's grid, not a fixed beat.
- **Paint** (held steps) has no button: it stays on P until step 3's Steps shape.
- **Cost**: on a 2,000-point lane the slowest edit takes about 1.3 ms, a Scale or Offset drag step 0.1 ms, copy and
  paste 0.15 ms (-O3, 21 Dec).

## 215. Shapes with live handles on curves (22 Dec)

Step 3 of [docs/design/CURVES.md](design/CURVES.md).

- **Five shapes** (`curveEdits::ShapeKind`): Wobble, Ramp, Swell, Steps, Jitter. Each adds to the curve under it
  (`shapeAt`), so a wobble rides a filter sweep instead of replacing it. Steps add stairs on top of the curve, so on a
  sloping curve the stairs slope too.
- **Live until kept**: a placed shape is `EditorState::liveShape`, never in the song, so its handles change nothing
  that plays and need no undo step. Keep (the pill, a click outside the part, any other toolbox button, another
  tool or key, another lane, leaving the lane) turns it into points with `bakeShape`, one undo step named after the
  shape. ✕ or Esc drops it. A press inside the part but off a handle does nothing, so a stray click never edits.
- **Handles**: Depth (up and down, Shift fine, below zero the other way), the speed pill (sideways: cycles, steps or
  changes), Keep and ✕ in a row from the part's left, kept inside the lane. The fade grips sit low on the part on the
  line that shows how the shape grows, clear of the pills; they hide on parts under 16 px or lanes under 30 px. The
  design said narrow parts move the handles into the tool strip; the pills simply run past the part's right edge
  instead, which keeps them next to what they change. Handles use the queue colour (amber), the part band too.
- **One way on end-resting ranges**: when the range rests at its bottom (0 to 10 V) Wobble and Jitter go up only, at
  its top down only. A one-way wobble is a raised cosine, so it leaves and rejoins the curve smoothly.
- **Starting speed**: about a cycle a beat for Wobble (2 to 16) and two changes a beat for Jitter (4 to 32). The
  mockup's 1.5 a beat made 37 cycles on a six-bar lane part.
- **Placing**: a Shape button acts on the picked part; with none, it arms the shape and the next drag across the lane
  places it. Clicking another shape while one is live swaps it, keeping part, fades and depth.
- **Removed**: the lane menu's Stamp a shape (and the armed `stampShape`) and Randomize (±10%), which Jitter
  replaces. The menu has a Shape submenu with the five. `autoEdits::stampShape` stays in the model, unused by the UI.
- **Kept points**: sampled densely (32 a wobble cycle, plus every corner of the shape and of the curve under it) and
  fitted with `fitCurves` at 0.4%, so the points stay within 1% of what the handles showed (tested for every shape,
  with and without fades, across a point). Keeping a 64-cycle wobble over a 2,000-point lane takes 5 to 9 ms, once.
- **Picking only some**: a live shape changes only what was picked. On lanes that is the part; on notes (step 4) it
  will be the picked notes, so one note of many can take a shape alone.

## 216. Curves on the notes (22 Dec)

Step 4 of [docs/design/CURVES.md](design/CURVES.md). The piano roll edits note curves on the notes, for the whole
clip at once, with the same toolbox as lanes.

- **Way in**: a **Curves** button (a wave) after Snap in the note tools opens "Edit on every note": Pitch, Timbre,
  Pressure, the track's note curves, Add note curve. Picking a curve in the lower pane does the same, so the old way
  in still works. The toolbox shows the curve's name after **Notes**; its menu picks another curve and holds a note
  curve's Rename, Output, Voltage range and Delete. **Notes** or Esc goes back. The curve stays drawn, faint; a press
  on its line where it leaves the notes only switches back to the toolbox, so a stray click changes nothing.
- **State**: `EditorState::noteCurve` (`NoteCurvePick`: the curve, `editing`, the clip and its picked part), session
  only. A live shape on notes is a `LiveCurveShape` with `noteCurve` and the notes it reaches set, so every place
  that keeps a lane's live shape (tools, keys, Esc, another lane, leaving) keeps it too.
- **Picked notes limit an edit**: the reached notes are the note selection, or every note when none is selected.
  A click on a note picks it alone (Shift adds or takes away); Ctrl-drag still box-selects. The part limits in time,
  the selection by note, and both together intersect. This answers "with several notes I might want only one".
- **Drawing**: a curve rests on its note's row; one scale for every note (3 rows by
  default, 1 to 24), changed by a grip on the hovered note's range box. Alt + scroll was planned for it but already
  zooms the roll vertically, so it stays that and the grip is the only control. Pitch keeps its rows (`drawBends`),
  no box, no grip; Offset on Pitch moves by whole semitones (Alt free).
- **Draw** writes each reached note under the stroke between its edges (`noteCurves::strokeNotes`). The value at
  each moment comes from the reached note sounding there whose row is nearest the pointer, so over a chord every note
  gets the same curve; between notes, from the nearest in time, so a fast stroke still reaches across a gap.
- **Shapes across notes**: one shape over the part; each note takes the slice that crosses it
  (`curveEdits::bakeShapeIn`), so a slow wobble carries on from note to note. With notes picked and no part, a shape
  goes across the picked notes. Paste shape fits each picked note's length with no part.
- **Point kinds on notes**: `ExprPoint` gains a kind (Hold, Straight, Curved), saved as a fourth number only when it
  isn't Straight; `expressionAt` plays it, the project export writes a held point as a jump and a curved one as steps.
  Schema 20; an older build plays such points straight. `CurveType` moved to `Types.hpp` for this.
- **Offset rests where the curve rests**: `curveEdits::offset` takes the rest value, as Scale does. Before, an
  Offset on a part of a −5..5 V lane cut the curve as if it rested at the bottom.
- **Keys while editing**: Q quantizes, Ctrl+C / Ctrl+V copy and paste a shape, Delete clears the part or the picked
  notes' curves; Cut, Duplicate and Delete never touch notes there. Double-click doesn't add notes.
- **Removed**: the timbre and pressure strips above the selection (§63–66), and pressing notes to bend them merely
  because the lower pane shows Pitch: bending is now part of editing Pitch on the notes.
- **Cost**, on 384 notes with curves (a six-note chord on every 16th for four bars): drawing every curve and point
  0.34 ms a frame in the hidden Rack (1.5 ms before the lines and points were batched into four paths); at -O3,
  Smooth 1 ms, Simplify 11 to 18 ms, a stroke or Scale step 1 ms, keeping a wobble 4 ms (33 ms before a note's slice
  took only its share of the samples).

## 217. The Curve modulator and drum hits take the curve toolbox (22 Dec)

Step 5 of [docs/design/CURVES.md](design/CURVES.md).

- **One canvas for the lower pane's curve editors**: `CurveCanvas` (`src/ui/editing/`) holds what a single curve
  editor shares: Select's drag across to pick a part, Draw strokes, Line, Erase, the part's Scale and Offset, live
  shapes with their handles, and the toolbox's actions. A host says how times and values map to the screen, what the
  points are and how an edit is kept; picking and moving points stay with the host. The Curve modulator's pane
  (`CurveView`) and the zoomed drum hit (`ExpressionLane`) use it. Lanes and the curve on the notes keep their own
  code, built earlier; they behave the same, and the readouts and undo names match.
- **Where the toolbox sits**: in the editor's own header, not in the piano roll's tool strip, because the notes above
  stay editable while the lower pane shows a curve. The Curve modulator's header has no back button (it is always a
  curve editor; its ✕ still puts the note lane back); the zoomed hit's first button is **Back**, in place of
  "← Back". The tool (Select, Draw, Erase) is the editor's one tool, shared with the notes.
- **The Curve modulator**: the toolbox replaces Step | Ramp and the four ready shapes (Rise, Fall, Up and down, Two
  steps), which Ramp, Swell, Wobble and Steps cover with handles. Points are Hold, Straight or Curved, the names the
  rest of Tessera uses; the stored kinds are the same (`CurveType::Hold` and `Linear`, plus `SCurve`, which the
  modulator already played), so nothing changes in saved songs and the modulator's output is what it was. The
  drawing rests at 0.5 (the knob as set). A new shape starts a quarter of the rows shown high, not a quarter of
  everything the setting can reach (a quarter of Key steps' range was a 14-step wobble). Depth and Offset read in the
  setting's units ("+4 steps"). A plain drag in empty space now picks a part; Shift+drag still boxes points. Its
  undo steps are named after the edit ("Wobble curve"): `setCurve` takes a name.
- **The zoomed drum hit**: its curve is edited as clip-time points (`noteCurves::toCurve` / `fromCurve`), so a live
  shape there is a note-curve shape on that one hit and is kept by the same code. The grid inside a hit is an
  eighth of the hit at most, since a hit is often a sixteenth long. A shape on Pitch starts at a quarter of the
  pitch window shown.
- **Stems stay values**: a hit's stem is one value per hit with the velocity lane's gestures (§88); the toolbox comes
  in where there is a curve to shape, on the zoomed hit.
- **One picked part** for the lower pane (`EditorState::canvasPart`): it goes when the shown curve changes or neither
  editor shows. Esc now drops a live shape (or disarms one), then lets go of that part, before leaving a zoomed hit,
  so a shape on a hit is never kept by mistake on the way out. Leaving a zoomed hit keeps a shape still live on it.
- **Keys**: with the curve pane clicked, or a hit zoomed, Delete clears the picked part (or the modulator's picked
  points), Q quantizes, Ctrl+C / Ctrl+V copy and paste a shape; Cut and Duplicate never touch the zoomed hit.
- **Checked**: a test keeps a wobble on a Curve's drawing and reads it back within 1% of the shape at every 1/64; a
  curved point eases; a hit's curve goes to points and back unchanged, kinds and tension included.

## 218. The curve work with fresh eyes (22 Dec)

Step 6 of [docs/design/CURVES.md](design/CURVES.md).

- **One set of words**: a lane point's right-click menu now names the kinds as the toolbox does: **Hold**,
  **Straight**, **Curved**, plus **Slow, then fast** (the exponential kind, which has no button). It said Linear,
  Exponential and S-curve. The Select tooltip says "the curve", not "the lane", since the toolbox now edits notes,
  Curve modulators and drum hits too.
- **One way to read a change**: Scale reads "Scale 120% toward …" everywhere, ending with where that curve rests:
  "0 V" on a lane, "the note" on notes and drum hits, "the knob as set" on a Curve modulator (the notes said
  "Scale ×1.20"). Depth and Offset on a drum hit read like the notes' (`noteCurveActions::unitText`): semitones,
  volts for a note curve, else percent.
- **No other programs named**: the project export's comment, its import test data and their DECISIONS and QA
  entries now describe the files instead of naming the program that wrote them.
- **Checked**: the audio-thread audit (the LD_PRELOAD shim) ran while notes with curves played for half a minute:
  no allocation or lock on the audio thread. The full test suite ran once.
- **Still open**: the outside review the plan asks for (a person who has not seen the work, with a release build and
  the three walkthroughs). That needs a person; it is left for before the release.

## 219. One note of a chord at a time (22 Dec)

Changes §216 after the user's test: a stroke over a chord wrote on every note of it.

- **Draw, Line and Erase work on the note under the pointer.** At each moment of the stroke, the note is the
  nearest row at or below the pointer (a curve rises from its row; within half a row, so the note's own body
  counts), Pitch the nearest row (`NoteGrid::noteForCurve`). The stroke is written run by run: each stretch spent on
  one note goes on that note alone, so moving up onto another note of the chord carries on there. A Line is sampled
  along its length for the same reason. To draw high values on a lower chord note, click it first: picked notes
  limit the stroke.
- **A click on a flat curve picks the note.** A curve with nothing drawn lies along its note's middle, so a click on
  a note's body hit the line and never picked the note. A plain click on a line or arch handle now picks the note;
  only a drag shapes the line.
- **Parts stay whole-time.** Select across the notes, and shapes placed across them, still reach every note under
  the part, chords included: a part is a stretch of time across the clip. Clicking a note limits them.

## 220. The toolbox sits on the lane, and one set of handles everywhere (22 Dec)

Changes §214 to §217 after the user's test: the toolbox in the song pane's corner was easy to miss, shapes on a track
lane turned into points at once with no handles, and a part could no longer be picked on notes.

- **Why the handles vanished.** The in-panel editor stays alive behind the full editor, and each had its own idea of
  what was being edited. The one behind saw "no lane is edited" and kept the live shape one frame after it landed.
  What is being edited (`EditorState::songTarget`, `clipLaneFocus`) is now shared, and only the editor in use
  (`EditorContext::drivesView`) keeps a shape because its lane was left. Test editor changes with both editors alive.
- **The toolbox is a strip on top of the lane being edited** (`LaneStrip`). (Under it since §253, and the row no
  longer grows.) The corner's clip tools stay where they
  are. The lane's row grows by the strip, and a low lane to at least 72 px of curve; the saved height does not change.
  Opening and closing keeps the curve where it is on screen, except when the lane would be out of sight. The strip
  waits at the pane's top while its lane is partly scrolled out. **Done** or Esc closes it.
- **A short hint after the icons**, in every toolbox with room for it: what to do next. Whole or not at all.
- **One set of handles** (`ShapeHandles`) for lanes, notes, Curve modulators and drum hits, in place of three copies.
  New on all of them: the edges of a part and of a shape drag, a shape's body moves it in time, and the fades have
  labels when there is room.
- **Sideways picks, up or down shapes** (`DragEitherWay`): a drag that starts on a note's line or on a segment's
  handle decides by its first pixels. A curve with nothing drawn lies on its note, so without this a part could only
  be picked from empty space. On an automation lane a press on a point still moves the point.
- **Leaving a lane lets go of its part**, or its handles would stay with no tools to use them.
- **Pitch shapes.** A quarter of Pitch's range is 24 semitones, so Wobble and Jitter now start at one semitone and the
  rest at two. The live shape is drawn on the notes (it was missing). Keep and Simplify work to a finer tolerance on
  Pitch (`noteCurves::detailOf`), since 1% of its range is a whole semitone.

## 221. Clip automation is a view, and curve tools are one right-click away (22 Dec)

Replaces "Add clip lane" (§12, EDITOR_UX §6.6). Before, a clip's automation was a lane made from a menu, one clip at a
time, and the user could not find it.

- **A bar on the lower lane** (`LaneBar`): two icons switch note values and clip automation (key **A**), then one name
  per thing that view can show. `EditorState::clipControl` keeps what is shown by what it moves, not by lane ID, so
  opening another clip shows the same knob there.
- **The list is the track's, not the clip's** (`clipControls`): the track's lanes, what only its other clips move, this
  clip's own, then Volume and Pan when the track has sound. Every clip shows it in the same order.
- **The lane is made by the first curve.** Until then it is `EditorState::pendingLane`, outside the song.
  `AutomationEditor::laneAt` and `storeLane` hide the difference, and the lane and its curve are one undo step.
- **Nothing drawn means hands off.** A clip lane with no points, and a track lane that only maps a knob, no longer play
  their 0 V rest (`leavesAlone` in Snapshot.cpp). Before, adding an empty lane to a clip dropped the value to 0. A
  mapped track lane with a modulator on its channel still plays its rest, for the modulator to move around.
- **A mapped knob is written only while something plays on its channel** (`TrackState::autoPlays`). A clip that stops
  leaves the knob where it was; it is not pulled to a stale value.
- **Knob learn for clips** (`startLearnForClip`) makes nothing until a knob is touched. It then maps the knob to a lane
  on the track with no points, on a channel no clip uses, since mapped knobs belong to track lanes.
- **Recording**: a clip's Volume and Pan lanes now record, as its device knob lanes did. When both the clip and the
  track have a lane for the same thing, only the clip's records. The Record dot arms the track, launches the clip and
  toggles recording. It leaves the track armed: arming is the user's to undo.
- **Curve tools in every right-click menu** (`appendCurveTools`), from the one list the toolbox uses (`curveTools`),
  as icons with the name under them (`ToolGrid`, replaced by rows in §222). A shape chosen there with nothing picked
  lands on what was clicked (`ShapeSpot`) instead of waiting for the next drag. On notes, and on a drum hit's curve,
  right-click used to delete a point: double-click does that on every curve now, and the menu has **Delete point**.
- **One icon set** (`Icons.hpp`): a note icon in place of the word Notes in the toolbox.
- **Left out**: a lane with its own loop length; clip automation on audio clips (their editor has no lower lane).

## 222. One style of menu for the whole editor (22 Dec)

Replaces Rack's own menus inside the editor, and the icon grid of §221 (icons above text rows read as two menus glued
together).

- **`tessera::menus`** (`src/ui/widgets/Menus.hpp`): every row is an icon, a name, and its key or state on the right.
  Groups have a divider, a menu for one thing has its name and colour as a title, colours are swatches. Same colours as
  the editor's scheme. A row added to one of Rack's own menus still draws as Rack's: the module's right-click menu keeps
  Rack's look, since it belongs to the rack.
- **One order**: play or open it; the thing itself (rename, colour, duplicate, delete); how it plays; what is in it;
  where it goes. Long groups became submenus: **Files ▸** on clips, **Output ▸** on tracks, and **Lane settings ▸**,
  **Recording ▸**, **Modulators ▸** and **Mapped knobs ▸** on lanes.
- **A button's menu drops from the button** (`menus::Anchor`), above it with no room below. A menu always stays inside
  the window.
- **The arrow keys work in every menu.** A row is picked only when the mouse moves over it, so a menu that opens under
  a resting mouse picks nothing and doesn't fight the keys.

## 223. The inspector has three tabs that follow the selection (22 Dec)

One long list mixed the notes', the track's and the clip's settings, and what the user had just clicked was often below
the fold. Now: **Note**, **Clip**, **Track** (EDITOR_UX §4.7).

- **Only the user's selection changes the tab** (`InspectorFocus`). The clip or track the editor shows can change by
  itself (a launch, undo, a deleted clip), and a tab that jumps then would be worse than one that stays.
- Views say what was clicked (`InspectorFocus::show`). Notes are watched instead, because many gestures select them:
  `notes(count, mark)` compares the selection with the last frame. The mark is a sum over the note IDs, since `IdSet`
  has no order.
- **"Only when…" and its four buttons became one list, Play.** A note has one such condition at a time, so a list says
  it better than buttons.
- Start, length and offset of a timeline copy are read-only here: they are set by dragging on the timeline.
- The in-panel editor still has no inspector: there is no width for it.

## 224. One key per view, and the same key goes back (22 Dec)

Replaces the separate toggles of §190. F2 Clips, F6 Timeline, F3 Notes, F4 Devices, F5 Mixer.

- **Pressing a view's key again restores the whole layout** from before (`ViewLayout`: focus, maximized pane, wide clips,
  mixer, device strip), not only that view. So a look at the mixer never costs the user their place.
- **Focus follows the mouse, but a key's choice holds** until the mouse moves 24 px (`followMouse`). Before, every key
  press gave focus back to the pane under the mouse, so Tab did nothing useful.
- **The clips panel has its own keys** (`Scope::Clips`, `SongTarget::Slots`): arrows, and Enter to launch. Enter
  stays Stop everywhere else, and Num Enter is Stop everywhere. With a slot selected, Delete acts on its clip; it used to
  delete the track.
- **Keys are checked by a test** (`keyConflicts`, `isRackKey`): no two bindings on one key in one place, none on a key
  Rack uses. Pairs that share a key on purpose are listed there.
- Holding a view, transport or launch key does it once (`repeatsWhileHeld`).

## 225. Clips keep their view, and jumps glide (22 Dec)

- Each clip opens at the zoom, scroll and lower lane it was left at (`EditorState::clipViews`, saved with the patch, at
  most 512). A clip seen for the first time is zoomed to fit. An audio clip still opens zoomed to fit.
- Jumps glide for 120 ms (`TimeAxis::glideTo`, `PitchAxis::glideTo`, `ScrollGlide`). Hit tests use the axis as it is
  drawn, and a press stops the glide, so what is clicked is what is seen.

## 226. Find (22 Dec)

Ctrl/Cmd+P opens one search over clips, tracks, commands, devices, modulators and automation lanes
(`editing/FindAnything.cpp`), on the same list widget as the device browser.

- The commands come from the shortcut table, so a new shortcut is findable without more work. Keys that are held, act at
  the mouse, or are small arrow steps are left out.
- Every word typed must match. The best fit is on top, and its group with it, so Enter picks it.
- Picking a clip shows it in both panes: open below, scrolled into view above.

## 227. Icons in the bars, words only for values (22 Dec)

- An icon says what a control is; words stay where they are a value ("A Minor", "Adaptive", "1 bar") or a name.
  Every icon has a tooltip with its key.
- The clip chip shows the clip's name only. Its track, length, own devices and playheads stand beside it, quieter.
- (Gone in §248.) Under a track's lanes, a row of icons adds a lane; under the tracks, a row adds a track. The menu with everything is on
  a right-click. In a narrow column the "⋯" goes first, then the words Volume and Pan.
- Volume and Pan show there only on tracks with sound, where a lane for them does something.
- There is no full-size button in the top bar: each pane has its own, and a second one would leave open which pane it
  means.

## 228. Curves on the notes: the notes step back (22 Dec)

Before, notes looked the same while their curves were edited, and Pitch with nothing drawn showed nothing at all. People
tried to move notes there.

- **The mode shows on the notes.** While curves are edited, notes are pale boxes without names, badges or tags. Every
  note shows its curve over its whole length: a thin flat line when nothing is drawn, else a thick line with a fill.
  Notes the edit doesn't reach are fainter, their points too. It fades over 0.14 s (`curveFocus`).
- **One switch, one key.** Notes and Curves sit side by side after the clip's name, at the same place in both modes, and N
  goes back and forth. The old Curves button opened a menu first. Its icon is note blocks, not the double note of the
  Notes view button beside it. Curves opens the last curve, else Pitch.
- **The note tool comes back.** Each side starts where it should: curves with Select, notes with the tool from before, so
  a pencil picked for a curve never draws notes (`NoteCurvePick::noteTool`).
- **A click on another note keeps a live shape and goes on with that note**, so shaping a chord is one click per note. A
  drag still moves the shape. It only counts for shapes on picked notes.
- **A picked note outside the picked part lets go of the part.** Else the next shape landed where the last one was, on
  nothing.
- The speed pill counts up both when dragged up, like Depth, and to the right.

## 229. One box around what is picked, chips for the numbers (22 Dec)

Changes §216 and §220 after the user's test: the band over the pane's full height looked like it changed everything in
it, Scale and Offset were two buttons to learn, and Keep, ✕ and the fade diamonds were easy to miss.

- **The box hugs the curves it changes.** Its height is the curve's own (over several notes: from the lowest curve to the
  highest), so nothing runs across the whole pane.
- **Dragging the box does what a box does everywhere**: top and bottom, sides, corners, inside. It came from the lane's
  old transform box, which only showed for single points and never for a picked part. Tilt moved to Ctrl + a top corner,
  so that every corner first does what people expect. Offset is gone: the inside does it.
- **A curve that swings around its rest is scaled around its rest**, not from the box's other side. Else making a vibrato
  taller from the top puts it out of tune.
- **A shape put on picked notes leaves its box too** when it is kept, though no part was dragged. That box goes with the
  notes (`NoteCurvePick::partNotes`): pick another note and the next shape takes that note's whole length.
- **Scale stays, as a chip.** The box scales from its other side; Scale goes toward the curve's rest, and it is the one
  way to scale many notes at once, each from its own line.
- **A live shape is set with chips, not with the box's top.** A depth chip (up-down arrow and value) and a speed chip
  (the shape's icon and a number) work the same for one note and for twenty. Keep is green with a check mark, Discard has
  its name. The fades are two round dots on the box, with a dashed line showing how the shape grows.
- **Over several notes the box can't stretch time**, because a point can't leave its note. There the sides change how
  long the part is, and no squares are drawn.
- **The box's sides win over points.** A picked part always has points on its sides, and they took the drag.
- One edit does it all: `curveEdits::Reshape`. When a part moves away, the curve goes straight on from its edge.
- Keeping a shape stays final: a kept wobble is plain points.

## 230. The lower lane shows a note curve's volts (22 Dec)

After the user could not find the negative half of a −5 to 5 V curve: the lane had no scale, so −5 V at the bottom looked
like 0 V.

- The lane shows the range's top and bottom volts, and 0 V when the range crosses it, as automation lanes show theirs.
- A line at 0 V, and the curve filled from it, for every curve in the lane.
- `N` opens the curve the lane shows. After a patch was opened it always went to Pitch.

## 231. A shape plays before Keep, fewer and quieter points, and one pitch line for tied notes (22 Dec)

- **A live shape is heard at once.** `publishSnapshot` applies the edit Keep would make (`bakeLiveShape`), builds the
  snapshot and takes the edit back, at most every 40 ms. The song, undo, saving and exports never see it.
- **A new voltage range keeps the volts of the points**, clamped, on lanes and note curves. Keeping their height changed
  every value the user had set.
- **A kept wobble has one point per peak and dip**, joined by S-curves (2 a cycle; it was 10 or more). Each swing is
  the closest S-curve or bent line. Plain swings stay within 1% of the wobble's depth; the quarter cycle at each end,
  and swings under a fade, within about 10% of it. The user asked for points that are easy to control, and the peaks
  are exact. Bezier handles were not needed:
  a segment's bend already does that job with one handle in place of two.
- **Points are small beads on the line** in every curve editor, smaller where they stand close, larger under the
  pointer or picked. The hollow bend handle shows only on the segment under the pointer.
- **A stroke that ends a few pixels short of a note's edge goes on to it.** The curve used to drop back to the note
  just before its end, which clicked.
- **The faint line runs over the note's whole length** in the notes view, for every note with a curve. Leaving out the
  resting part looked like a broken line. The note's name is drawn over the line.
- **One line moves the pitch of tied notes** (changes §176, where a note's own curve played on top of the glide and two
  lines showed). `ties::oneLine` runs on every note edit: a glide with no drawn curve near it stays on its tie, still
  joined when a note is transposed; a glide next to a drawn curve is written into the curve. While the pitch curve is
  open the editor works on `ties::glidesAsCurves`, and lines the edit left alone go back to their ties. A glide dragged
  open over a drawn curve replaces the curve across it. Old songs sound the same: their two lines become one at the
  first edit of the clip.
- Given up (until §270): once a glide is points, transposing one of the two notes no longer moves the line with it. A glide round a
  clip's loop still stays with its tie, and still adds to a drawn curve.
- Tying notes takes a drawn curve back as the tie's glide only when it runs like one. It used to erase any curve that met
  at the joint.
- **While another curve is edited, the pitch line is thin, grey and behind it**, with no points or handles. It stays
  because it tells where the note sounds, but it stood out as much as the curve being edited.

## 232. The panel editor: keys without a click, and a header with no empty room (22 Dec)

- **The panel editor takes the keyboard when the mouse comes over it.** Before, only a click did that, so until then
  Rack's own F3 (CPU meters) and F4 (zoom to the modules) ran instead of Notes and Devices. A text field being typed in
  keeps the keys.
- **With the lower pane maximized, the play buttons and Full editor sit in the thin bar above it** (changes §52). The
  header kept room for them that stood empty.
- **A note curve's name in the lower lane's bar** opens its menu on right-click and renames on double-click, like the
  names elsewhere. Before, only the ⋯ menu did.

## 233. Shapes start as they were last set, Ctrl drags finely, and double-click adds a point (22 Dec)

- **Each kind of shape remembers its depth, speed and fades** (`ShapeMemory`), in the plugin's settings, so it holds for
  every patch. It takes over a setting when its handle is dragged, not on Keep: what was never touched keeps the starting
  value, which depends on the part's length.
- The speed is remembered per beat and the fades as shares, so they carry over to parts of another length. A whole number
  of cycles stays whole there; a speed set in tenths stays in tenths. Steps keep their count.
- The notes' pitch, their other curves, and lanes (with the Curve modulator) remember apart. With one memory for all, a
  slow sweep on a lane turned the next vibrato into a single cycle.
- **Ctrl or Shift on a live shape's handles, the Scale chip and the box's edges is fine** (a tenth), as on the mixer and
  on Rack's knobs. Pressing or letting go of the key moves nothing. On the notes, Ctrl on a handle no longer starts a
  selection box. Ctrl on a top corner still tilts.
- A Wobble may have tenths of a cycle, so it can end part of the way through one.
- **Jitter has a dice**, and each new one starts with its own random values. Its values used to come from where the part
  was, so the same place always gave the same movement.
- **Double-click adds a point, on every curve; double-click a point deletes it.** On the notes a click picks the note, so
  points only came from an exact up-or-down drag, and not at all inside a box. On lanes and in the Curve modulator the
  first click of a double-click added a point and the second deleted it. A Draw click on the notes now adds one too.
- **Fade** scales what is on the curve toward its rest at the part's ends, with the shapes' two dots. It sits with Smooth
  and Reverse, since it works on what is there, and it never swaps with a live shape: the shape is kept first. A wobble
  that is faded keeps one point per peak and dip.

## 234. Calm points, and the lower lane decides what the notes show (22 Dec)

- **A curve's points are beads hardly wider than its line, and open into rings near the pointer** (`draw::CurvePoints`,
  one drawing for every curve editor; replaces the points of §231). Full-size points with dark edges, all along a drawn
  curve, hid the curve itself. Nothing is lost to grab: the rings open well before the pointer reaches them.
- Notes an edit doesn't reach show no points at all.
- **Picking a note value (Velocity, Chance...) in the lower lane brings the notes back**, and picking a curve edits it on
  the notes. The faint line of a curve on the notes only shows with a curve in the lower lane: next to Velocity it was
  left over from before.
- **The velocity lane on drums always has something to grab.** With nothing selected it changes the hits of the lane last
  clicked, but a faded stem of another lane can be dragged too and goes to that lane, and a lane without hits gives way to
  all hits. Before, a click on an empty lane left every stem locked.

## 235. One box picks notes and time, and a click on a line adds a point (22 Dec)

- **A drag over the notes' curves is a box: it picks the notes it touches and the time it covers.** Before, it picked only
  time, for every note of a chord, and limiting it to one note took a click first. A box touching a note's row picks that
  note, whatever other notes' curves reach into it; one that touches no row picks the notes whose curve runs through it.
  Nothing touched, nothing picked.
- **A click on a curve's line adds a point, in every editor**, with a part picked too. On the notes it used to pick the
  note, while the pointer showed "add a point". Beside the line a click still picks the note.
- A point on a flat line is kept, though it changes nothing yet. It used to be cleaned away at once, so nothing seemed to
  happen.
- The middle of a segment (the bend handle) takes a click too, and points standing close leave the line between them free
  (`pointReach`). A new point on a note that wasn't picked picks that note, since the others hide their points.
- A press outside a live shape keeps it, as before, and the same press can now draw the next box.
- **Ramp and Steps can fall** (`LiveShape::falling`, the flip chip, remembered per shape). A depth below 0 already went down,
  but from the curve: on a curve resting at the bottom of its range that has nowhere to go. A falling shape starts at its
  full depth and comes back.
- **The height grip sets one curve of one track** (`EditorState::noteCurveRows`, saved with the view). It used to be one
  height for all: curves have different ranges, so a height that suits one hides or stretches another.
- **Wobble and Jitter look at the curve, not at the lane's rest, to know which way they can swing** (changes "One way on
  end-resting ranges"). A lane of 0 to 10 V rests at 0 V, so a wobble on a line at 5 V only went up. Now they swing both ways,
  and turn over smoothly to one way as the curve nears an end of the range.
- **The box on a hovered note goes around its curve**, not the curve's whole range: with a curve that uses a tenth of its
  range, the full box stood far above everything with nothing to say why. With Draw and Line it is the whole range, with the
  values at its top and bottom, since that is when it helps to know how high a stroke can go.

## 236. A quality pass over the curve tools (22 Dec)

Each task was done from start to end on notes, lanes, drum hits, the Curve modulator and the panel editor. Changed:

- **Enter keeps the shape on show**, as in every small panel. It used to stop playback. Space still stops, and Enter still
  launches clips over the clips panel.
- **Ctrl+Z drops the shape on show** before it undoes older steps. It used to undo an edit hidden under the shape.
- **Draw, Line and Erase on a faded note pick that note.** They used to do nothing there, without a word.
- **The height grip stays in view** when its box runs past the top or bottom of the pane.
- The help line names Enter, talks of the fade dots only for shapes that have them, and over notes says to drag a box.

## 237. The lower lane: any height, and its curve tools on top of it (22 Dec)

- **A divider above the lower lane drags it to any height**, for note values, note curves, clip automation, Curve modulators
  and a drum hit's curve. It is the same divider as between the song and the notes, and lights up under the mouse. The lane
  used to be 72 px, always; only the Curve modulator could be resized, by a thin edge nothing pointed at.
  Double-click: the default height.
- **Three heights are saved with the patch** (`ViewState`), for the full editor and the panel each: the lane itself, a Curve
  modulator, and a drum hit's curve. The last two need more room, and never open lower than the lane already is.
- **A drum hit's curve opens taller.** It was as low as the stems' lane, about 45 px. It now grows over 0.14 s, keeps the
  hit's row in view, and Back or Esc puts the height and the rows back.
- **The curve toolbox sits on top of the lower lane**, as on track lanes (§220). Clip automation's used to replace the note
  tools at the top of the pane, far from the curve. In a pane too short for the strip it still does. The strip is above
  the row of lane names, not under it: under it, the names moved up as it opened, and the second click of a double-click
  on "Timbre" landed on Reverse.
- **On a note curve the tools follow the hand.** A press in the lower lane brings the toolbox, the box and a shape's
  handles down there; a press on the notes takes them back up. They are never in both places. Both show the same curve,
  picked part and live shape.
- **The lower lane takes every tool** (ExpressionLaneTools.cpp): it only moved points before. All notes share one scale
  there, so a stroke or a part changes every note of a chord, or only the picked ones.

## 238. The curve buttons change what is lit up (23 Dec)

- **The bug.** On the curves on notes, Hold, Straight and Curved ignored a picked point and changed every note's whole curve.
  Lanes honoured picked points for four buttons only; the others changed the whole lane.
- **One rule on every curve** (`curveEdits::applyTo`): picked points, else the picked part, else the whole curve. All
  nine Change buttons follow it, and Copy, Paste and the shapes. A test checks that nothing outside changes.
- **No new tool.** Click picks a point, Shift+click adds or takes one out, and a dragged part lights up its points, so
  Shift+click works there too and turns the part into points. A plain press on a point lets go of the part. A "select
  points" mode would have to be switched on and off all the time.
- **Hold, Straight and Curved belong to a line, not a point.** One point: the line after it. Neighbours: only the lines
  between them, since two points picked for Hold mean the line between them. The last point: the line that leads to it.
- **Smooth, Simplify and Copy need a stretch**: from the first picked point to the last, or around a single one to its
  neighbours. Never the whole curve, which would break the rule. Reverse is off with one point.
- **It shows before the click.** With the mouse over a button, the lines it would change light up (`reachOf`,
  `drawReach`), and the hint names them.
- **A click beside the curve lets go of two or more points**, not of one: a new point is picked as it is added, and
  the next click must add the next one. Esc lets go of any.
- **The first and last picked points sit on the box's sides**, under its handles. A drag there is the box's; a click is
  the point's, or those points could never be taken out.

## 239. Each clip opens on its notes or its curves, as it was left (23 Dec)

- **The bug.** Curve mode was one switch for the whole editor. Leaving a clip in it and opening another left the
  notes there faded, and Draw drew a curve instead of notes.
- **The mode belongs to the clip**, with the curve that was up and where its toolbox was (`ClipView`). A clip not opened
  before shows its notes, with the note tool that was in use.
- **Not saved with the patch.** A patch always opens on notes, so the first pencil stroke draws a note.

## 240. Devices are low, flat blocks with a title row (23 Dec)

- **The complaint.** The strip was 216 px tall, with round cards, pill tags and a glow: bigger and softer than anything
  else in the editor. It is now 105 px, built from the same flat blocks, small boxes and thin lines as the rest. This
  replaces the look of §154, §163, §167 and §196, not what they do.
- **A device is three rows** (`theme::metrics::kDevice…`): a title row of 22 px, a band of pictures of 42 px, and its
  settings in a row of 25 px. The pictures stay: they are what makes a chain readable at a glance.
- **Every action is in sight.** Smaller must not mean hidden, so nothing waits for a hover: grip dots, power, name, the
  wave button (its own modulators), the dice where it applies, and ⋯. Fold lives on a double-click of the title and in
  the menu. ⋯ and a right-click open the same menu, with every action, its icon and its key.
- **No × in the title row.** It was there for one build. The user clicked it by accident and lost a device: a button that
  removes something should not sit beside the one used most. Delete is in ⋯ and the right-click menu, and on the Delete
  key, with an Undo button in the message.
- **Boxes hold still.** A box is as wide as its longest value, so a drag never moves its neighbours.
- **A caption gives way to controls.** What the device does, in words, fills what is left of the title row. The other
  pictures' captions are tooltips on the pictures.
- **A device's own modulators are behind its wave button**, closed until asked for. The rail that stood on every card
  cost 28 px each to say "nothing here". The number on the button says how many there are.
- **A modulator's settings lie on their side.** `ModulatorPopover` fills columns of three rows, then lists what it moves,
  so the strip never grows for them. They open beside the section or the rows (§250), never over the notes, and the strip
  scrolls to them.
- **The strip grows only for the Pattern grid**, to 142 px for four note rows and 11 px for each more, up to eight. It
  counts the notes in the clips. Notes heard while playing thin the rows instead: the pane must not jump during a take.
- **The upright bars on the left stay** (§167), with square corners. Words or icons, all of them the same.

## 241. Dots on the notes that came from another module (23 Dec)

- **The bug.** With the full editor open, two rows of small teal dots showed on the notes. They sat exactly where the Auto
  Out module behind the editor draws one bar per voice.
- **Why.** NanoVG fills an uneven shape in two passes: it marks the shape's pixels, then paints and wipes the marks over the
  shape's bounds. A box with no width (a bar at 0 V) has no bounds, so its marks stay. The next fill of that kind that
  covers the spot, here the edges of a playhead's segment, paints them in its own colour.
- **Two fixes.** `draw::roundedRect` draws nothing for a box without a width or height. And the editor wipes leftover marks
  before it draws (`draw::clearFillMarks`), since any plugin in the patch can leave them.

## 242. A narrow slot always shows its notes (23 Dec)

- **The bug.** A one-line slot drew its notes in the room right of its name, and nothing when the name left less than 16 px.
  "Clip 1" showed its chords and "Clip 3", 3 px longer, only its automation curve, which looked like a clip without notes.
- **The name goes on top and the notes under it**, over the slot's full width, in slots narrower than 110 px right of
  the launch strip. The slot's width decides, not the name's length, so the names along a row stay on one line. The
  automation curve runs over the notes, as in a tall slot. Wide slots keep the notes beside the name.

## 243. The notes show under the devices in a much shorter pane (23 Dec)

- **The bug.** The strip became low (§240), but the notes still asked for 110 px under it. With less, the devices took the
  whole pane and left up to 109 px of it empty: in the in-panel editor, a third of the lower pane.
- **The notes now need 66 px**: the bar numbers and about four rows.
- **The ruler gives way first.** Where the notes would get less than 48 px, it drops its overview, then the playhead
  segments, the loop and the markers, one at a time. The bar numbers always stay. A taller pane brings the rows back.
- **With less than 66 px left** the devices still take the whole pane, with the blocks in its middle. Growing their
  pictures was tried: they scale with their height, so the last shapes were cut at the side.

## 244. Notes follow their Motion device between a clip's chain and its track's (23 Dec)

- **The bug.** A clip's own chain is a copy with new IDs, and making it moved the clip's notes to the copy's Motion. Going
  back to TRACK didn't move them back: the track's Motion said "0 notes" and nothing moved. Deleting the clip's own
  devices and using them for the track left notes behind too.
- **Every switch now moves the notes** to the matching Motion device of the chain that plays, in the same undo step. A match
  has the same name, else the same place among the Motion devices. With no match the note stays with its own Motion, so
  it moves again when that chain plays.
- **Songs saved in that state are left alone** when they load, so no old song changes its sound by itself. Switching to
  CLIP and back to TRACK repairs the clip.
- **What a modulator moves has a ⋯ with "Remove modulation"**, not a ×. The × sat right under the ◂ that closes the settings,
  so closing them could remove the modulation instead.

## 245. The box moves points, and Hold is a point you can see (23 Dec)

- **The box made a gate.** It cut the curve at its two sides, carried that piece away and drew a straight line over the
  hole. Moving a step to the middle of a line gave a small gate there, and four new points.
- **It now moves the points in it**, in time and value, and the lines beside it stretch or get shorter. No new points. This
  replaces the cut of §214 and §229 for the box on every curve: lanes, notes, drum hits and Curve modulators.
- **Points keep their order.** The box and dragged points stop at the first point that stays. Lanes used to let a point
  pass others; the other curves never did.
- **After landing beside another point**, the box lets go of its part and the points it had stay picked, so the next drag
  doesn't take the neighbour along.
- **A plain piece of line has no points to move.** Raising or lowering it still makes a plateau, with points at its ends.
- **Hold already did "flat, then a step"**, but on a step made of two points at one time it set the upright line between
  them, which changed nothing. Points at one time now count as one place, and Hold turns the two into one point when the
  line before them is level or held. Playback is the same. One point then moves the step.
- **The name stays Hold.** It is the usual word for it, and the shape named Steps is something else.
- **Hold points are square in every editor**, picked and hovered too. The button of the picked points' kind is lit, and
  none is when they differ.
- **A new point keeps the kind of the line it is put on.** On an empty curve the kind buttons choose it; Straight at
  first. The Bend tool has no kind buttons, so it always draws straight glides.
- **On a part, the kind buttons change the points in it** and add none at its sides.
- **In a narrow toolbox the point kinds stay in view longer than the changes** (Smooth, Simplify and so on).

## 246. A note moved in key counts in key steps (23 Dec)

- A Motion's **Pitch** at −2 with **In key** on took C5 to A4 in D minor, and the note said "−3 st". The setting, its curve
  and the rows of a folded piano roll all count −2, so the label looked wrong.
- The label now says "−2 key steps". Semitones stay for a Motion without In key. "Steps" alone is the Time setting's word
  on that label. On a short note only the number shows.

## 247. A Curve's Moves menu sets the amounts too (23 Dec)

- **Moves ▾** over a Curve's drawing has what its settings have: the amount of each further setting is a slider there,
  then **Map to settings** and **CV out…**. The first setting follows the drawing, so it has no amount.

## 248. One button adds automation (23 Dec)

- The row of icons that added a lane (§227) put six unlabelled icons under every open track. The user saw little value
  in it. Taking it away with nothing in its place was wrong too: then no track showed how to add automation.
- **"+ Add automation" is one row with words** under an open track's lanes. It opens the menu.
- **A track with nothing under it has the automation icon where the arrow goes.** An arrow there would open an empty
  space; this goes straight to the menu, so a new track shows how to start. The first lane turns it into the arrow. Both
  are as wide, so the names line up.
- **The menu starts with what is used most**: volume, pan, a knob. The empty lane is last. The track menu and an
  **Automation** section on the inspector's Track tab open the same one. That section also lists the track's lanes, and
  **Edit curve** opens one, even under a folded track.

## 249. The shortcut sheet grows with the window (23 Dec)

- The "?" screen flowed every shortcut into columns of 11 px text, as tall as the window. On a wide screen that was two
  narrow columns with most of the screen empty, too small to read.
- **The sheet takes the biggest text (1 to 1.5 times the usual) with which everything shows at once**, and as many columns
  as that needs. A group is never split over two columns. A window too small for that scrolls, with text no smaller.
- **Keys are drawn as key caps**, in a line down the right of each column.
- **A pair of keys shares a row**: "Nudge ← →", "Octave up / down". That makes the list a third shorter. The rows have
  shorter words than the tooltips where those explain more than the sheet needs.
- **The groups never move.** The keys of the pane under the mouse used to come first, so the same key was in another
  place each time. A key that works in one pane only now has that pane's name beside it.
- **Edit was one group of 40.** The keys that move and change notes and clips are now their own group. Showing takes,
  drum lanes and the key's rows went from View to Views, and View is now called Zoom and grid.
- **No search field on the sheet**: Find (Ctrl+P) already lists every command with its key. The sheet names that key,
  and it works from there.
- **Cost**: the layout is worked out once per window size; a frame draws only the blocks in view.

## 250. A modulator's settings open beside its row (23 Dec)

- On a device they opened after the block's right edge (§240), so that nothing on the block moved. The row that opens
  them is at the block's left edge, up to 600 px away, with the device's own pictures between the two. It was not clear
  what they belonged to.
- **They now stand right beside the rows, inside the block**, and the pictures move over. The title row keeps its left
  side. The panel is as tall as the rows, so its settings take two rows and more columns.
- **Opening them scrolls no further than the rows**: the row you clicked stays in view.
- A track's, a clip's and the song's settings already stood beside their section.

## 251. A lane a modulator plays has no curve toolbox (23 Dec)

- A click on an LFO's lane opened the curve toolbox and added a point. There was no drawing to shape, and the point
  lifted the line, so the top of the LFO was cut flat.
- **A lane with nothing drawn, moved by a modulator, opens the modulator's settings** with a click on its name or its
  wave. Its menu starts with those settings instead of the shapes. A Curve's lane counts too: its one point is where it
  rests.
- **Draw points** in that menu opens the toolbox, for points under the modulator (§211). With points of its own the lane
  opens the toolbox like any other.
- **A right-click never opens the toolbox**, on any lane, and neither do a chip or **M**. The toolbox makes the lane
  taller, so the rows moved under the menu that had just opened. A shape picked in the menu still opens it, for its
  handles.
- **A lane's row is 44 px tall** unless it was dragged. It was 1.2 times a track's row, and tracks got lower in §188, so
  the chip and the value under the name were cut at the bottom. In a row dragged lower they move up, and under 38 px
  they hide.

## 252. A modulator added to a lane that already plays something starts gently (23 Dec)

- **Add a modulator** on a drawn lane put it on at 100%, going only up. Over a curve at half height the top was cut flat,
  and the curve could not be recognised. The item was taken out for that, and came back the same day: moving around a
  drawn curve is useful, only the start was wrong.
- **Over a drawing or another modulator a new one starts at 20% and goes both ways** (LFO, Steps and Random get Bipolar;
  a Ramp only goes up). Alone on an empty lane it still fills the range (§211).
- **Modulators still add, they don't multiply.** A choice to follow the curve's height was thought about and left out:
  one more setting on every route, for few uses. Songs saved before play the same.

## 253. Clicking a lane moves nothing (23 Dec)

- The lane being edited grew by the toolbox's strip, and to at least 72 px (§220). So one click changed the height of a
  row and pushed every track under it, and leaving the lane did it again. The user found it unreliable: the place you
  were about to click was no longer there.
- **A lane keeps its height, and every row its place.** The strip lies over the rows, right under the lane. There it
  usually covers only the empty timeline beside **+ Add automation**, and that row is as tall as the strip (24 px).
  Above the lane it would hide the track's own clips, which you draw the curve to. It goes there only when the pane has
  no room under the lane.
- **The view scrolls only for a lane that is out of sight**, opened from a menu or the inspector.
- The handles and chips fit in the usual 44 px. For more room, drag the lane's edge: that height is yours and stays.

## 254. Menu items are names, not explanations (23 Dec)

- "Volume (the fader)", "Automate a knob: touch it in the rack", "Empty lane (draw it)" and others explained themselves
  in the menu. The user asked for plain names. They are **Volume**, **Automate a knob…**, **Empty lane** now. What to do
  next is said after the click, by the message that was there already.

## 255. A pan rests in the centre, and a cached drawing ends at its edges while a pane is dragged (23 Dec)

- Scale, Fade and the box's top and bottom work around where a lane rests. That was where 0 V falls in its range. A pan
  and a device setting have no volts: their range is 0 to 1, so they rested at the bottom, hard left. Scaling a pan that
  swings around the centre then moved it one way only.
- **A pan rests at 0.5 (`restValue`), and a setting that goes below and above zero at its 0 (`laneRest`)**, on screen and in
  playback. So a Pan lane with no points plays the centre now, not hard left.
- **`CachedLayer` cuts its drawing off at its own edges.** A texture did that by itself, but while a size changes the
  layer draws straight to the screen (§168), and a clip that starts left of the timeline showed over the track headers.

## 256. Copied notes can be pasted at their original time, also on a track with no clip (23 Dec)

- The user could not copy notes to another, empty track at the same time. Ctrl+V did nothing there and said nothing,
  since there was no clip to paste into. In a clip it pasted at the playhead. In the song pane it pasted clips only.
- **A copy remembers where the notes were** (`pasteNotes::Origin`): their song time when they came from a timeline clip,
  else their scene, and the clip's length and loop.
- **Paste on a track with no clip makes one**: same place, length, loop, transpose and stretch as the one they left.
- **Paste notes at original time (Ctrl/Cmd+Alt+V)** does this in any clip. Plain Ctrl+V in a clip still means the
  playhead.
- **In the song pane, Ctrl+V pastes what was copied last**, notes or clips. Notes go on the selected track at their
  original time, or into the picked slot.
- **Ctrl+V works after a click on a track's name.** The click gives the keys to the tracks, and Paste was only listened
  to while a timeline clip had them, so copied clips could not be pasted on another track that way either.
- A clip already at that time takes the notes. A new clip is cut to the free space, so it never changes another clip.
- Pasting onto the very notes that were copied would double them unseen, so it does nothing and says why.

## 257. The piano roll's playhead moves on an empty track and in an empty clip (23 Dec)

- The user could not move the playhead in an empty clip. While the timeline plays, a clip made in the piano roll went
  into a slot of the clips panel, which the timeline doesn't play: no playhead, and a click on the time row did nothing.
- **A track with no clip shows the song's time while the timeline plays**: bars, playhead and seeking are the song's.
- **A clip made there goes on the timeline** (`clipActions::createWherePlayed`), 4 bars long, at the bar that was
  double-clicked, or the playhead's bar from the Inspector and the clip menu. While the clips play it still takes the
  first empty slot.
- **An empty clip, or one without a loop, has a playhead all along its timeline clip** (`shownTimeAt`), and a click past
  what it plays goes to the nearest point inside (`seekTickAt`) instead of being ignored.
- A clip that is only in the clips panel says why it has no playhead, with **Place on timeline**. This replaces "Nothing
  happens" in §61.

## 258. More cycles on long parts, and number keys for the curve tools (26 Dec)

- A shape stopped at 64 cycles, steps or changes, however long its part: on 16 bars that is one a beat. **The limit now
  grows with the part**: 16 a beat (a cycle per 1/64 note), never under 64, and 1,024 at most. Keep makes two points a
  cycle, so 1,024 is about 2,000 points. Making a part shorter lowers a speed that no longer fits.
- **The speed handle speeds up as it is dragged** (`curveEdits::draggedRate`): one more per 16 px up to about 7, then
  double every 80 px. At one per 16 px, 1,024 would have been a drag of ten screens. Ctrl still moves a tenth as far.
- **A fast curve is drawn as the band it fills.** Lines were sampled every 2 px, which drew a 1,024-cycle wobble as a
  slow one; where the curve turns faster than that, the drawing takes its lowest and highest value there. Points under
  3 px apart are not drawn, picked or not: they hid the line. They show when you zoom in.
- **The curve tools have keys**: 1 to 5 the shapes, 6 Fade, 7 Smooth, 8 Simplify, 9 Reverse, 0 Invert, in the toolbox's
  order. Quantize keeps Q. Digits were free, and letters are not: W, R, S and J mean other things.
- A key is a click on its button (`runCurveShortcut`), so it works the same in every curve editor, and a greyed-out
  button's key does nothing. The keys are on the tooltips, in the menus and on the shortcut sheet.
- They go by the key's place, not by what it types: on a French keyboard the digits need Shift.
- Held down, a key acts once: Invert would flicker. The keys are not in Find, which has no curve to act on.

## 259. A tie stays on the note it was made with (26 Dec)

- The user selected two notes and pressed J, and the tie went to a third. The tie command did pick the selected note,
  but a tie was only a mark on the later note, and its partner was looked up again each time as the nearest in pitch
  (§176). In a chord that was often another note.
- **`Note::tieStep` says which note**: how many semitones it is from the tied one. The partner is the note nearest that
  pitch. It is a step and not an ID, so copies of the two notes stay tied to each other. 0 is the old rule, so songs
  saved before play the same.
- **An edit keeps ties on their notes** (`ties::keepPartners`, part of every note edit and of a drag's preview): when a
  transposed note would make the rule pick another partner, the steps are set again. When the two no longer meet, the
  tie finds another note or shows an empty dot, as before.
- The engine's voices, export and bounce look up the partner by the same rule.
- J on two notes whose tie goes to a third moves it to the selected one; before, it untied.

## 260. Connect is called Fill gaps (26 Dec)

- The user took **Connect** for a way to tie notes. It adds notes in the gaps, stepping through the key, so it is now
  called **Fill gaps…**. What it does has not changed.

## 261. A setting an old file didn't have keeps its default (30 Dec)

- When a list of lengths grows, a loaded song's choices are found again by name (§156, §204). Settings the file didn't
  have were filled in with today's defaults first, and then moved as if they were places on the old list: an Echo saved
  without a Time loaded at 1/64.
- The loader now counts the settings each device, playhead and modulator had in the file, and moves only those.

## 262. Every file opens by its UTF-8 name on Windows (30 Dec, issue 27)

- Windows reads a plain `fopen` path in the computer's own code page, so a name with an ö failed. That was not only
  imports: with such a letter in the user's folder name, takes, renders and exports could not be written either.
- **`openFile` (src/model/OpenFile.hpp) or ghc::filesystem opens every file.** The audio decoders use their wide-path
  functions on Windows. Don't call `std::fopen` or `std::ifstream` with a path.

## 263. Level sliders catch less at 0 dB (30 Dec)

- The catch at 0 dB was 6 px each way whatever the slider's length. On a 55 px slider in a track header that is a
  fifth of it, so levels near 0 dB could not be set; in a fine drag (Shift) it took 60 px of mouse to get out.
- **`catches` (src/ui/interaction/Detent.hpp)**: 2% of the travel each way, at most 6 px, and a tenth of that in a fine
  drag. The mixer, the track headers and the inspector share it. A pan's catch at the centre shrinks in a fine drag too.
- **The fader's curve stays** (0 dB at three quarters, fourth power below). Volume lanes save fader positions, so a new
  curve would change the sound of saved songs unless they are converted.

## 264. A crowd of points doesn't stand in the way of picking a part (31 Dec)

- On a lane with 195 points about 1.4 px apart, a drag along the curve always landed on a point and moved it. A part
  could only be picked by starting above or below the curve. The dots of such points aren't even drawn.
- **In a crowd, sideways picks a part (or moves the box) and up or down moves the point.** A click still picks the
  point, and a picked point drags every way. Draw starts a stroke there instead of moving the point.
- A crowd is `crowding` (src/ui/interaction/PointReach.hpp), the rule that already hid the dots, below 8 px
  (`kCurveCrowdGrab`). A few points close together are no crowd, and neither is a step.
- The same on lanes, clip lanes, the Curve modulator, zoomed drum hits and curves on notes.
- On notes, a flat drag along the top or bottom of a curve gave a box too thin to touch any note, and picked nothing.
  It now picks the note whose curve was pressed.

## 265. "+ Add automation" stands right after the lanes (31 Dec)

- It was the last row under an open track, so on a track with parts and sends it came after "→ Reverb". There it looked
  like it added something to the send. The user found it confusing.
- **The row comes right after the track's own lanes**, above its parts, sends and the sends it receives. On a track with
  no lanes of its own yet, it is the first row: where its first lane will be. This changes the order in §201.

## 266. In the device strip every picture owns its row of controls (31 Dec)

- The settings of a modulator were wide rows of words, and a device's settings were boxes of many widths that didn't line
  up with the pictures they change. The user wanted icons and a clear structure; three drafts were turned down as
  scattered. This one was agreed step by step. It replaces the looks of §163, §240 and §250; what each part does stays.
- **One pattern everywhere**: a dark picture, and under it a joined row of cells exactly as wide. Cells come in fixed
  widths (units of 34 px), so nothing moves when a value changes.
- **Icons carry the meaning, with words on hover.** A square cell in the device's colour is a choice shown by its icon; a
  wide one is a grey icon and a white value; a switch lights up. The hover note always gives the name and the value, and
  the panels and menus show icon and name together.
- **A setting that does nothing now is faint, not hidden.** A row that changes its cells would move the others.
- **Modulators open at the device's left end, never at its right**, in the same outline: list, settings, Moves. Clicking
  the picked modulator again closes its settings and leaves the list. The device's title stands only over its own part;
  over the whole block it read as the title of the modulator.
- **Song, track and clip modulators use the same three columns.** Folded, a section shows its modulators' icons, or their
  number when there are more than two.
- **Map keeps the settings open** (it closed them), so Moves shows what was added. Esc ends mapping first, and closes the
  settings on a second press. A click on a lit setting that another modulator moves now maps it too; it did nothing.
- **One seed button** for the dice, the number and New: its icon says new each pass or fixed, and its menu has
  **New each pass**, **Fixed**, **Randomize** and **Set seed…**.
- **Labels are the standard terms**: Polarity (Bipolar, Unipolar), Random seed, Tempo sync. The first build said "Range: Up
  and down / Only up" and "The same every pass"; the user turned that down.
- **A Pattern row's name is a setting like any other**: it drags, scrolls and opens a panel. What Move counts became a
  cell beside Hold. A change to either writes the line first, as an edit of a step does: before that the line made from
  the held notes ignores them.
- Icons are plain path strings, drawn by `draw::linePaths`. The colours come from the scheme in `theme::deviceColors()`.

## 267. One icon size, and nothing over the timeline's ruler (31 Dec)

- Find, help and the inspector's button were drawn 16 px, undo and redo 10 px, and the rest between. The size came from the
  button's height, so a taller button had a bigger icon.
- **An icon alone is as big as an icon beside a text**, at most 16. Undo and redo are line icons now.
- **The top bar's icons are 14** (`theme::metrics::kBarIcon`), like those in the panes. The whole bar looked too big beside the
  rest of the editor; a taller button is only easier to hit.
- **The song's maximize button is in the full editor's top bar**, beside the inspector's. It lay over the ruler and covered a bar number.
  The song pane has no header to put it in.
- The in-panel editor has no top bar. Its maximize and Full editor buttons stay in the corner, on a ground of their own.

## 268. The curve toolbox stands on top of a track's lane (31 Dec)

- It stood under the lane (§253) to keep the track's clip in view. Every other curve editor has it on top, so the user looked for it
  there.
- **It lies over the row above the lane**: the track's clips for the first lane, the lane before for the others. Rows still don't move
  or grow for it. A lane at the pane's top has no room above it, so there the toolbox goes under it.

## 269. Note curves move at the lanes' rate (31 Dec)

- The user saw Roll at 14% while a song played, in 2.1.3. Its chords had two recorded note curves, 1,570 points in all. On every
  sample the engine walked each voice's curves from the first point and wrote all the track's outputs again. That was a third of
  Roll's cost.
- **Timbre, pressure and note curves are read every 32 samples**, about 1,500 times a second, as automation lanes always were. A pitch
  curve and a glide still move on every sample, because steps there could be heard. Drum hits are as before.
- **A bend writes only the pitch** (`writePitch`). One bending voice used to make the engine write all of the track's outputs on every
  sample, and these chords bend too.
- **A curve stops costing anything once its note is over.** A voice used to count as moving until its next note, also while stopped.
- `expressionAt` searches for the place on the curve. It walked there from the first point.
- **Result** on that song: the engine went from about 425 to 140 ns a sample, and Rack's meter for Roll from about 11% to 7%, measured one
  after the other. What is left is mostly the mixer, which mixes eight sources there.

## 270. A bend between tied notes follows when one of them moves up or down (31 Dec)

- A glide next to a drawn pitch curve is points in the two notes' curves (§231). Transposing one note moved its half only, so the line
  broke at the joint and showed as a spike. That was a known limit, and the user ran into it.
- **`ties::keepLines`** runs on every note edit and on a drag's preview. Where the two curves met at the joint and one note moved, each
  side's bend stretches from its far end so they meet again, at the same share of the way. The bend keeps its points and its shape.
- A bend is the run of points that keeps rising, or falling, up to the joint. What is drawn before it stays as it is.
- Left alone: notes that move together, a joint where the curves did not meet, and an edit of the curve itself.

## 271. Zoom to fit shows every note, at the height of its own pane (31 Dec)

Changes §71, which kept rows at least 12 px tall in the piano roll so note names show.

- The user pressed F in the in-panel editor and got the full editor's zoom: in a pane 201 px tall, chords over two and a half octaves
  lost their lowest and highest notes. Fitting matters more than names here, and Alt+wheel makes the rows taller again.
- **Every note shows** (`PitchAxis::fitPitches`), with rows as thin as the lowest zoom (6 px). Only a range too wide for that is
  centred on its median pitch.
- **An octave's room around a few close notes is given only while rows stay 12 px tall.** That squeeze was the reason for §71.
- **The range is counted in rows, not semitones.** With Fold to scale on, notes were cut off that would have fitted.
- The same fit opens a clip for the first time, in both editors.

## 272. Notes take their clip's colour (1 Jan)

- §89 kept notes in the track's colour. The user gave a second clip on a track its own colour and expected its notes to have it, as they
  already did on the timeline.
- **Everything drawn for a clip in the lower pane wears the clip's colour**: notes, their curves, value stems, clip lanes with no colour
  of their own, lit keys, ghosts of other clips, the clip chip and the panel's small display. One place decides: `PianoRollView::noteColor`.
- A drum lane with a colour of its own keeps it. A note's channel still shifts the shade, now of the clip's colour.

## 273. A tied note only takes the voice of the note it is tied to (1 Jan)

- The user cut a tied line out of a clip and pasted it into a new clip over the same track, while the song played. For a few rounds
  they heard nothing of it. The engine gave a tied note the voice nearest in pitch. With no note of the line sounding, that was a chord
  note of the other clip: the chord lost a note, and the whole line played on without a gate until the song looped.
- **The snapshot now says which note each tie continues** (`ties::partners`, as everywhere else), and only a voice playing that note is
  taken over. When it isn't sounding (cut away, muted, skipped by chance, play started after it), the tied note starts a gate of its own,
  as `docs/design/TIES_VOICES.md` always said.
- A playhead going backwards still ties: there the voice may also be that of the note which continues this one.

## 274. Notes follow a solo through the sends too (1 Jan)

- The user bounced a track that only receives sends and got silence. A bounce solos its track. The mixer kept the sending tracks'
  sends on (§4.5 of `AUDIO_MIXER.md`), but the note engine silenced their notes, so their synths had nothing to play. Soloing a
  reverb by hand failed the same way.
- **A track whose sends reach a soloed track keeps its notes and lanes**, directly or through other tracks
  (`tracksFeedingSolo`). The mixer still keeps it out of MAIN. A muted track stays silent.
- **A bounce ignores a mute on the bounced track itself**, as it already did for the tracks feeding it. "Mute the original
  afterwards" leaves that mute on, so a second bounce of the same track was silent.

## 275. Ctrl+Enter for the full editor, Alt+F and Alt+C for the tracks (1 Jan)

- The user asked for a key for the full editor, and for one action that puts all tracks back to their usual height or collapses them.
- **Ctrl+Enter opens the full editor and closes it.** It works with the mouse anywhere on the panel. It closes at once: Esc asks twice
  because it has other uses, this has none. It does nothing during a drag or while a knob is being mapped. It was F7 at first, but the
  user's keyboard (60%) has no function keys within easy reach.
- **Alt+F resets the heights of all tracks and lanes. Alt+C closes the rows under all tracks.** They are two actions, because closing lanes
  is not wanted each time the heights are tidied. The same key again goes back (as in §224), since heights set by hand are not in undo.
- The track at the top of the pane stays there, so the view doesn't jump to other tracks.
- Groups keep their fold: collapsing them too would hide tracks.
- No new button: the corner is full. Both are in the song pane's tool menu, under Tracks.
