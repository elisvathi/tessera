# 3. The editor

The editor is where you write music. This chapter shows its parts, how to move around in it, and how undo works.

## Opening and closing

- Click **EDITOR** on the Roll panel, or right-click the panel and pick **Open editor**.
- Or press **Ctrl+Enter** with the mouse over the panel. The same keys close the editor again.
- The editor covers the whole Rack window. While it is open, the rack behind it doesn't react to the mouse or keys.
  **Ctrl+S** still saves the patch.
- Click **×** in the top-right corner to close it, or press **Esc**. Esc first cancels a drag, then clears the
  selection; once nothing is left to cancel, it says "Press Esc again to close the editor", and a second Esc within
  a moment closes it.

There is also a smaller editor inside the panel itself. See [The editor inside the panel](#the-editor-inside-the-panel).

## The parts of the editor

![The editor with numbered parts](images/editor-overview-numbered.png)

1. **Transport bar.** From the left: the **Roll ▾** menu (files and colour schemes), play ▶, stop ■, record ●
   with its settings ▾, loop ⟳, the song position, the tempo (right-click it for the
   [Tempo lane](06-timeline.md#tempo-changes)), the time signature (**4 / 4**), the **swing**, the song's **key**
   and the timeline's **snap** grid, each an icon with its value (see [The song pane's grid and key](06-timeline.md#the-song-panes-grid-and-key)).

   The **time signature** is two numbers you change like the tempo. Drag the top number up or down to set the beats
   in a bar (1 to 32). Drag the bottom number to set the beat unit: it steps 1, 2, 4, 8, 16, 32. The mouse wheel
   over a number moves it one step. Double-click to type one, such as **7/8**, then press **Enter**. A lone number
   changes only the beats. Each drag, wheel step or typed value is one undo step.

   Click the **swing** (it reads **Off** or a percentage) to set it. It uses the usual scale: 50% is straight, 66% the triplet feel, 75% the hardest; type any value or pick
   one, and choose the **Swing grid** (1/16 or 1/8). The bar says how much swing plays, such as **66%**.
   Turning swing on picks the grid for you: the one most off-beat notes sit on, since a pattern of 1/8s wouldn't move
   on 1/16s. A **Groove** device swings one track its own way. Notes stay where you wrote them; in the piano roll and
   drum editor a note that swing moves gets a small tick where it really starts, and the grid lines between beats are
   drawn swung. Turn **Show swing in the editor** off in the same menu to see everything straight; swing still plays.

   ![The swing menu](images/swing-menu.png)

2. **Plays switch.** What the tracks play: the **clips** you launch (left) or the **timeline** (right). The half that plays is
   lit. See [Clips and scenes](05-clips-and-scenes.md#what-plays-clips-or-timeline).
3. **Undo and redo**, **follow the playhead**, **Find** (the magnifier), **shortcut help** (?), **maximize the song pane**,
   **show the inspector** and **close**. In a narrow window some of these hide; their keys still work.
4. **Track headers.** Above them, the song pane's tools, launch quantize (the clock, **1 bar**) and stop. One row per track: number and colour, the arrow that opens its lanes, parts and sends, name,
   arm for recording, mute (M) and solo (S). See [Tracks](04-tracks.md).
5. **Clips.** Each column is a scene, each row a track. Click ▶ in a slot to launch that clip. See
   [Clips and scenes](05-clips-and-scenes.md).
6. **Timeline.** The song from left to right, with the ruler, markers and the loop on top. See
   [The timeline](06-timeline.md).
7. **Automation lane.** A curve that moves a voltage over time. It opens under its track. See
   [Automation](12-automation.md).
8. **Notes header.** The switch for notes, devices and mixer, the clip's name with its track and length, the tool
   switch, the snap grid, the key, **Change notes** (the wand) and **View** (the eye), the speaker (hear notes while editing) and the maximize button.
9. **Piano roll.** The notes of the selected clip. On a drum track it is the drum editor, with lanes instead of
   keys. See [The piano roll](07-piano-roll.md) and [Drums](09-drums.md).
10. **Lower lane.** Velocity by default. The bar on top of it picks another value or curve, or the clip's automation (**A**).
11. **Inspector.** Settings of what you select, in three tabs: **Note**, **Clip** and **Track**. Press **I** to show or
    hide it. See [The inspector](08-shaping-notes.md#the-inspector).

The top half is the **song pane**. The bottom half is the **notes pane**. Drag the line between them to give one
more room.

## Menus

Right-click almost anything for its menu. Every menu has an icon beside each name and its key on the right, and a line
between groups. The menus of clips and tracks have the same order: play it, then the thing itself (rename, colour,
duplicate, delete), how it plays, what is in it, and where it goes. Rows with **▸** open a second menu.

With a menu open, **Up** and **Down** move through it, **Right** opens a row's second menu and **Left** goes back,
**Enter** picks and **Esc** closes.

## Panes, focus and keys

- **Keys act on the pane under the mouse.** Over the notes, Ctrl+A selects all notes. Over the song pane, it
  selects all clips or tracks. Over the clips panel, the arrows and Enter work on the clips. A blue frame shows
  where the keys go.
- With the mouse outside both panes (on the transport or the inspector), the pane you clicked last keeps the keys.
- **Tab** moves the keys to the next pane, and they stay there until you move the mouse. **Shift+Tab** gives the pane
  with the keys the full size, or restores the panes.
- **Maximize** (two arrows pointing apart) gives one pane the whole editor. The notes pane has the button at the right of
  its header, the song pane in the top bar, beside the inspector's button. Double-clicking the line between the panes does the
  same. The other pane then folds to a thin bar that keeps its icons: notes, devices and mixer at the bottom, or
  clips and timeline at the top. Click one and both panes come back showing it; the arrow at the bar's right
  restores the panes as they were.
- The lower pane's header starts with an icon each for **notes**, **devices** and **mixer** (**audio** and **mixer**
  when an audio track is selected, since it has no devices), the same in both windows. The lower pane shows the clip or the [mixer](18-mixer.md), never
  both, and clicking any clip goes back to it. **Mixer** appears once something makes sound. In a
  narrow pane the switch folds into one button with the icon of what shows.
- One key per view: **F2** clips, **F6** timeline, **F3** notes, **F4** devices, **F5** mixer. A key always shows its
  view and moves the keys there: if its pane is folded, the panes come back first. **Press it again to go back to
  where you were.**
- **F2**, or the small **›** handle on the clips' right edge (in the scene buttons' row), widens the clips (handy when
  performing; the handle then shows **‹** to narrow them again, and it only shows while there are scenes to reveal): they
  take the room their scenes need, and the timeline keeps the rest, so a track sent back to it still shows. With
  more scenes than fit, the timeline folds to a strip at the right: click it to bring it back. Press F2 again to
  go back. Widened clips and a maximized song pane together fill the editor with the clips.
- **F4** (or the devices icon in the switch) opens the device strip above the notes. In a pane too short for both, the
  devices take the whole pane instead. See [Devices](13-devices.md).

- **Every clip opens the way you left it**: the same zoom, the same place, and the same lane under the notes. This is
  saved with the patch. Audio clips open zoomed to fit.
- Zooming, scrolling and jumps move smoothly, for about a tenth of a second. A click never waits for it.

## Find

Press **Ctrl+P**, or click the magnifier in the top bar, and type. **Find** looks through:

- **Clips and tracks**, by name. A clip opens in the lower pane, and the song pane shows where it is.
- **Commands**: everything with a shortcut, with its key beside it, and the note transforms.
- **Devices and automation**: every note device and modulator, to add it to the selected track, and every automation
  lane, to edit it.

![Find, with "verse" typed](images/find.png)

**Up** and **Down** choose, **Enter** opens and **Esc** closes. You can type several words in any order, such as
"chords verse".

## Tools

Each pane has its own tool switch: **Select** (the arrow), **Draw** (the pencil) and a **▾** menu with more tools.
While a tool from the menu is on, the ▾ shows its icon.

| Tool | Key | In the notes pane | In the song pane |
|---|---|---|---|
| **Select** | S or V | Select, move and resize notes. | Select, move and resize clips. |
| **Draw** | D or B | Click to add a note. Right-click to delete. | Drag to make an empty clip; click for a one-bar clip. |
| **Paint** | P | Drag to add a note on every grid step. | — |
| **Erase** | E | Click or drag across notes to delete them. | Click or drag across clips to delete them. |
| **Slice** | C | Click to cut a note in two. | Click to cut a clip in two. |
| **Mute** | T | Click or drag to mute notes. | Click or drag to mute clips. |
| **Velocity** | Y | Drag up or down on a note to change velocity. | — |
| **Range** | Alt+R | — | Select a stretch of time across tracks. |
| **Zoom** | hold Z | Drag a box to zoom into it. Click zooms in, Alt+click out. | Same. |

> **Tip:** With something selected, choosing **Erase** deletes the selection and keeps your current tool.

## Moving around

These work in the piano roll, the drum editor, the timeline and automation lanes.

| To do this | Do this |
|---|---|
| Scroll up and down | Mouse wheel |
| Scroll sideways | Shift + wheel |
| Zoom in time | Ctrl + wheel. The spot under the mouse stays put. |
| Make rows taller or shorter (the row under the mouse stays put) | Alt + wheel |
| Pan (grab and move) | Middle-drag, or hold Space and drag. A short tap of Space still plays. |
| Zoom with the ruler | Drag up or down in the ruler. Drag sideways at the same time to pan. |
| Zoom to fit everything (or the selection). In the piano roll, every note shows. | **F** |
| Zoom to the selection | **Z** (a short tap) |
| Zoom into a box | Hold **Z** and drag a box |
| Zoom in or out a step | **=** and **-** |
| Go back to the previous zoom | **Ctrl+[** (and **Ctrl+]** to go forward again) |
| Jump to the start or end | **Home** / **End** |
| Scroll one screen | **Page Up** / **Page Down** |
| Fit all tracks in the song pane | **Shift+F** |
| Reset the track heights | **Alt+F** |
| Collapse all tracks | **Alt+C** |

While you drag a note or clip near the edge, the view scrolls by itself.

### The ruler, loop and markers

![The timeline with markers, loop strip and ruler](images/timeline.png)

- **Click** the ruler to move the playhead. **Double-click** to move it and start playing from there.
- **While playing**, the jump waits for its beat, so clips on the launcher stay in time with the timeline. Click
  beat 4 of bar 6 while the song is on beat 2, and the song plays on to beat 4 of the bar it is in, then jumps.
  Until then the target blinks on the ruler. The wait follows **Launch quantize** (1 bar by default): with
  **None** the jump happens at once. Clicking again picks a new target, and stopping lands on it. A click on a
  playing clip's ruler in the piano roll works the same way. See
  [Launch quantize](05-clips-and-scenes.md#launch-quantize-when-clips-start).
- The **loop strip** is the thin bar under the markers. Drag in it to draw the loop. Drag the loop to move it, drag
  its ends to resize it. Double-click it to turn the loop on or off. **L** also turns the loop on and off, and
  **Ctrl+L** sets the loop around what is selected.
- **Markers** (Intro, Verse, Chorus above) sit in the top row. Double-click the row to add one (or press
  **Ctrl+M**), drag a marker to move it, click it to jump there. Double-click a marker to rename it. Right-click it
  to rename it, give it a colour, delete it, or **Loop this section** (from it to the next marker).
- **Right-click** the time row, the loop strip or an empty spot in the marker row for a menu with **Play from here**,
  **Add marker here**, **Loop** on or off, and, when there are markers, **Loop this section** (from the marker before
  the spot to the one after it).
- The **overview bar** shows the whole song in small. Drag its window to scroll, drag the window's ends to zoom,
  click to jump, double-click to fit.

### Following the playhead

The follow button in the transport bar (or **Ctrl+F**) keeps the playhead in view while playing. Pick how it moves
in the notes header's **View** menu (the eye): **Page by page** or **Scroll smoothly**. Following pauses while you drag or
right after you scroll, then comes back. While a clip plays through [playheads](13-devices.md#playheads), the notes view never follows:
each playhead reads its own part of the clip, so there is no one place to follow.

## Mouse keys that work everywhere

| While you drag or click | It means |
|---|---|
| **Alt** | No snapping: place freely. |
| **Shift** | Move in one direction only (decided by your first move). On values: fine steps. |
| **Ctrl + drag** | Copy what you drag. You can press Ctrl in the middle of a drag. |
| **Ctrl + click** | Add to or remove from the selection. |
| **Shift + click** | Add to the selection. |
| **Ctrl + drag from empty space** | Draw a selection box, with any tool. |
| **Double-click** | Open, or create (a note, a clip, a marker). On a marker, rename it. |
| **Right-click** | The menu for what you clicked. With Draw in the piano roll, it deletes notes instead. |
| **Esc during a drag** | Cancel the drag. Everything goes back. |

## Undo

- Every change can be undone with **Ctrl+Z** and redone with **Ctrl+Shift+Z** or **Ctrl+Y**. The arrows in the
  transport bar do the same.
- One drag is one undo step, however long it was.
- Undo also brings back what was selected.
- Roll uses Rack's own undo list, so **Edit → Undo** in Rack's menu works too.

## Help

Press **?** (Shift+/) in the editor to see every shortcut on one sheet, or click the **?** in the top bar. The groups are always in
the same place, and the text grows with the window. Small words beside a shortcut (**song pane**, **notes pane**) name
the only pane it works in. In a small window, scroll with the wheel or the arrow keys. Any other key, or a click,
closes the sheet. To look up a command by name instead, press **Ctrl+P**.

![The shortcut sheet](images/help-overlay.png)

Every button shows a tooltip after half a second, with its key in brackets.

## The editor inside the panel

Roll's panel can grow wider to hold a small editor right in the rack. Drag the panel's right edge, or right-click
the panel and choose **Panel editor → 48, 80 or 120 HP**. Modules to the right move out of the way. Narrow it below
about 40 HP and it folds back to 30 HP. One undo restores the width and the neighbours.

![The editor inside an 80 HP panel](images/panel-editor.png)

- It shows the same song and the same editing tools as the full editor, just smaller. Edits in one show at once in
  the other, and so does what you see: what is open, which pane is maximized, zoom and scroll, track heights and open automation lanes.
  Close the full editor and the panel editor is where you left off. Only the header, clips, mixer, curve pane and
  device strip sizes stay separate, since the windows differ.
- The lower pane is short there, so the devices take its place instead of sitting above the notes: switch with
  the notes, devices and mixer icons at the left of its header, as in the full editor.
- Play, stop, record and loop sit at the top left, then the song pane's tools and two icons: the timeline's grid
  and the song's key (see [The song pane's grid and key](06-timeline.md#the-song-panes-grid-and-key)). **Full editor** (a window with an arrow) and **maximize** sit at
  the top right.
- With the notes maximized, play, stop, record, loop and **Full editor** sit at the right of the thin bar above them.
- When the song pane is narrower than 600 px and the timeline plays, the clips fold into a **CLIPS** tab. Click it to
  open them.
- Keys go to the panel editor while the mouse is over it. Delete never deletes the module there.
- Rack modules are always the same height, so the panel editor is small. Zoom the rack in to give it more room.

## Colour schemes

Choose a look in **Roll ▾ → Colour scheme** (or the module menu). The choice applies to every Roll and its
panels.

- **Follow Rack** (the default): **Plaster** (light) when Rack uses light panels, **Slate** (dark) when it uses dark
  panels.
- Light: **Plaster**, **Sand**.
- Dark: **Slate**, **Gruvbox**, **Nord**, **Catppuccin**, **One Dark**, **Monokai**.
- Darker: **Carbon** (Tessera's first look: near black with an orange accent), **Tokyo Night**, **Rosé Pine**,
  **Kanagawa**.

![The editor in the light Plaster scheme](images/editor-light.png)

In **View** (the eye) in the notes header, **Name notes with flats** writes Db instead of C#, everywhere in Roll.

## Editor size

In the full editor, click the **Roll ▾** menu at the top left and pick **Editor size** to make the editor larger or smaller: **Auto** follows Rack's own
zoom, or choose 75% to 200%.
