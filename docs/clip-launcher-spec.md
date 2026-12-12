# Clip launcher: design and behaviour spec (for porting to the iPad AUv3 piano roll)

Source: the Bitwig notation plugin "F--k you, Piano Roll!" (repo `speedy-entry`, branch `claude/project-thread-3935ch`, commit c27370f, which holds the loop bracket from c2ba098). Written December 12, 2026.

**How to use this file.** Give it to the Claude or developer working on the iPad app and say: "This describes a clip launcher from another of my apps. Rebuild the same idea in this piano roll app. Section 12 says what changes on iPad and in AUv3." Sections 1 to 10 describe what the person sees and what happens. Section 11 explains how the code is built, so it can be ported. File and function names in brackets, like (`ClipView.cpp`), point into the original repo. You don't need the repo to follow this file.

**Words used here**

| Word | Meaning |
| --- | --- |
| Track | One instance of the plugin. In the Bitwig app each track is a separate plugin instance, and they all see each other. |
| Clip | A piece of music the track can play. In the original it is a notated score; in the iPad app it will be a piano roll pattern. A track has 1 or more clips. |
| Shown clip | The clip open in the editor (the selected clip). It is not always the playing clip. |
| Launch | Ask a clip to start. It starts at the next launch quantize step. |
| Cue | A launch that is waiting. The clip blinks until it starts. |
| Song clip | One clip per track that follows the host's timeline when nothing is launched. |
| Own transport | A track's own play/stop and tempo, separate from the host. "Unsynced" means the track uses it. |
| Synced | The track follows the host's play/stop and tempo. |
| Pass | One time through a clip, or through the loop bracket. |
| Beat | A quarter note. All timing is counted in quarter-note beats (PPQ position). |

---

## 1. What it is in one paragraph

A single horizontal row of clip slots, like one track of Bitwig's clip launcher turned on its side. Each slot is a clip with its own play button. Clips start on a quantize grid, and each clip has a play mode: **Loop**, **Once** or **Next** (go on to another clip, which chains clips into a song). Next clips can say where to go on each pass ("Go to"), and clips can be **linked** so launching one starts clips on other tracks. A **SONG** box returns the track to its song clip, which follows the host timeline. At the top of the window, **All play / All stop** start and stop every track. A **loop bracket** over the staff (here: over the piano roll's bar ruler) makes playback jump back from the end of some bars to their start, for a set number of passes or until it is switched off, and it can be switched on and off while playing. Every track has a numbered colour, and the clips, playhead, selection and loop bracket take colours derived from it.

---

## 2. Screen layout

The window, top to bottom (the clip row sits between the transport bar and the editor):

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ header / tools ...      [ ▶ All play | ■ All stop | ⟲ Loop ]   tempo  sync   │  transport row
├──────────────────────────────────────────────────────────────────────────────┤
│ [1][2][3][4]   numbered track buttons, each in its track's colour             │  20 px track row
├──────────────────────────────────────────────────────────────────────────────┤
│ ┌────┐  ╭────────────────────────────────────────────────────────╮  ┌──────┐ │
│ │SONG│  │ [▶ 1] [▶ 2] [▶ 3] [ + ] [ ▫ ] [ ▫ ] ...   (scrolls →)  │  │ Q ♩ │ │  66 px clip row
│ └────┘  ╰────────────────────────────────────────────────────────╯  └──────┘ │
├──────────────────────────────────────────────────────────────────────────────┤
│   ═══════════ loop bracket (in loop colour) ═══════════                     │
│   staff / piano roll of the shown clip, with playheads                        │
└──────────────────────────────────────────────────────────────────────────────┘
```

- **SONG box** at the left (54 px wide, full row height).
- **Clip lane** in the middle: a recessed rounded strip (8 px corners, a 25% black tint in dark mode, 5% in light mode). The slots sit in it.
- **Q button** at the right (104 × 28 px): the launch quantize. It shows the grid value's note picture.
- There is **one clip row**, and it always shows the clips of the track being edited. Clicking another track's button (or its staff) switches the row to that track's clips. This was a deliberate decision: no grid of rows.
- The strip's own stop button was removed on purpose. Each clip stops from its own play button, and All stop stops everything.

### 2.1 A clip slot

Each slot is 58 px wide, as tall as the row minus 12 px, with 4 px gaps and 6 px padding inside the lane. Corners are 5 px.

```
┌────────────────────────┐
│ ▶                   3  │   play button (22×22, top left)      clip number (top right, 12 px bold)
│                        │
│ Verse A            ⛓ ⟲ │   name (bottom left, up to 2 lines)  link mark   play mode picture (18×16, bottom right)
│ ▓▓▓▓▓▓▓▓░░░░░░░░░░░░░  │   progress bar (only while playing)
└────────────────────────┘
```

- **Body colour**: the clip's own colour, or the track's colour if it has none. Drawn with a soft vertical gradient (12% brighter at the top, 8% darker at the bottom), a 1 px shadow under it, and a faint white highlight line along the top.
- **Not the shown clip**: the colour is slightly muted (saturation × 0.85, brightness × 0.82 in dark mode or × 0.95 in light mode).
- **The shown clip**: a 2 px ring around it, white in dark mode and near-black in light mode.
- **Hovered**: 8% brighter.
- **Text colour** on the body is black or white, whichever reads better on that colour.
- **Number**: the clip's position, 1-based, top right.
- **Name**: shown only if the person gave it a real name. Automatic names ("Clip", "Clip 3") are not drawn. Without a name, a small mark is drawn instead: "song" if it is the song clip, or for a Next clip with passes, where it goes, such as "to 3,5,stop" or "to next".
- **Play mode picture**, bottom right: a loop arrow (Loop), a play-once picture (Once), or a play-next picture (Next). If the clip has links, a small chain picture sits to its left.
- **Progress bar**: only on the playing clip. A 3 px bar along the bottom, 4 px in from the sides. The track is the text colour at 20%, and the filled part is the text colour at 85%. It shows how far through the clip the playhead is (position ÷ clip length, after repeats are unrolled).

### 2.2 The play button's states

| State | What it looks like |
| --- | --- |
| Stopped (idle) | A small right-pointing triangle (8 × 10 px) in the text colour at 70% (95% when hovered). |
| Playing | A green dot (16 px, #3DDC97) behind a black triangle. **When the pointer is over it**, the triangle turns into a black **stop square** (7 × 7 px), which shows what a click will do. |
| Cued (waiting to start) | The triangle **blinks** every 250 ms between filled and outlined. |

### 2.3 Empty slots

After the last clip, the lane is filled with empty slots out to the right edge (always at least one).

- Empty slots are darker cells with a 1 px outline.
- The **first** empty slot shows a **+**. A click on it adds a new clip.
- The other empty slots show a small hollow **stop square** (7 × 7 px), like empty slots in Bitwig's launcher. When hovered, they show the + too, and a click on any empty slot adds a clip.

### 2.4 The SONG box

- A toggle-style button labelled "SONG".
- **Lit** when nothing is launched and the track has a song clip, which means the song clip is (or would be) what plays.
- A click returns to the song clip (section 5.3).

### 2.5 The numbered track buttons

A thin row above the clips with one small button per track (24 px wide, 4 px apart), in the window's track order. Each is filled with that track's colour and shows its place number (1 at the top). The track being edited has a 1.5 px outline. Pointing at one shows the track's name in the hint line. A click edits that track, and the clip row switches to its clips.

---

## 3. Gestures in the clip row

| Gesture | Where | What happens |
| --- | --- | --- |
| Click | Play button of a stopped clip | **Launch** the clip (section 6). If the track's own transport is stopped, this also starts the track (section 6.3). |
| Click | Play button of the playing clip | **Stop** the clip at the next quantize step. |
| Click | Play button of a cued clip | **Take back the cue**. The clip doesn't start after all. |
| Click | A clip's body (not the shown one) | **Show** it in the editor. Nothing about playback changes. |
| Click | The body of the clip already shown | **Cue/launch** it (on mouse up, not down, so a hold-drag doesn't launch it). While stopped it waits for playback to start. |
| Double-click | A clip's body | **Rename** it. An edit box opens over the slot (at least 150 px wide), pre-filled with the name (empty for automatic names, with "Clip n" as grey placeholder text). Return or clicking away keeps it, Esc cancels. An empty name goes back to "Clip n". If the first click of the double-click cued the clip, that cue is taken back. |
| Click | The play mode picture | Cycle **Loop → Once → Next → Loop**. |
| Right-click | A clip | The clip menu (section 4). |
| Click | An empty slot | Add a new clip and show it. |
| Hold 300 ms, then drag along the row | A clip | **Reorder**. The clip fades where it was, a ghost of it follows the pointer, and a 3 px bar shows the gap it will drop into. Near either end of the row, the row scrolls. The hold is on purpose, so a slip of the mouse never moves a clip. |
| Drag up or down out of the row | A clip | Drag the clip out as a MIDI file (with repeats and Next routes unrolled). |
| Mouse wheel (either direction) | The row | Scroll the row sideways. The row also scrolls itself so the shown clip is visible. |
| Click | SONG | Back to the song clip. |
| Click | Q | Choose the launch quantize from a menu with grid pictures. |

A drag only counts as a drag after 8 px of movement.

---

## 4. The clip menu (right-click)

In this order:

1. **Play** / **Stop** (Stop when this clip is playing).
2. **Rename**.
3. **Loop**, **Once (plays, then stops)**, **Next (goes on to another clip)**: the play mode, with a tick on the current one.
4. **Go to ▸** (only meaningful for Next; choosing anything here also sets the mode to Next):
   - "No passes: the next clip in the list"
   - one entry per pass: "1st pass: 3  Chorus", "2nd pass and after: Stop", and so on. Each opens a list of every clip ("(this clip again)" marks itself), then "The next clip in the list", "Stop", and "Remove this pass".
   - "Add pass (3rd)" adds another pass with the same list.
5. **Link ▸**: one submenu per other track, listing its clips. Ticking a clip links it, and launching this clip then starts that clip too. Only one clip per other track can be linked, because a track plays one clip at a time, so ticking a second clip of the same track replaces the first. "Unlink all" clears them.
6. **Song clip (follows the host's timeline)**: a tick toggles whether this is the song clip. Only one clip can be the song clip, or none.
7. **Duplicate**: a copy right after it ("Name copy", or the next automatic name).
8. **Move to track ▸** and **Copy to track ▸**: send the clip to another track, where it arrives as the last clip. Move removes it here.
9. **Move left**, **Move right**.
10. **Colour ▸**: "Track colour" (follow the track) or a fixed colour.
11. **Delete** (disabled when it is the only clip). The Delete button in the header asks for confirmation ("Delete "Verse"? This can't be undone."); the menu item doesn't.

Header buttons outside the row also act on clips: New clip, Duplicate, Delete, three kinds of Split, next/previous clip, and drag-as-MIDI.

**A new clip** copies the shown clip's time signature, key, clefs, grand staff, MIDI channels and playback settings, starts with 4 empty bars, follows the track colour, is named "Clip n", and becomes the shown clip.

---

## 5. Play modes, Go to, links and the song clip

### 5.1 Play modes (what happens at a clip's end)

| Mode | At the clip's end |
| --- | --- |
| **Loop** (default) | Starts again from its beginning, seamlessly. |
| **Once** | Stops. On a track with its own transport, the track stops and its playhead goes back to the start. |
| **Next** | Goes on to another clip, exactly at the end (not quantized). Which one depends on Go to (5.2). |

### 5.2 Go to with passes

A Next clip has a list `goTo` with one entry per pass. Each entry is one of:
- a clip (stored by the clip's lasting id, not its position, so reordering doesn't break it),
- **next**: the next clip in the list (if there is none, it stops),
- **stop**.

The 1st time the clip ends it uses entry 1, the 2nd time entry 2, and so on. **After the last entry, the last one holds.** An empty list means "the next clip in the list" every time. A clip that was deleted counts as Stop.

The pass counters (one per clip) **reset whenever a clip is launched by hand**, and when clips are reordered. They only count automatic endings.

Example: an intro (Next, to 2), a verse (Next: 1st pass to itself, 2nd pass to 3) and a chorus (Next: 1st pass to 2, 2nd pass Stop) play intro, verse, verse, chorus, verse, chorus, then stop. The second time the verse comes round, its counter is already past its last pass, so the last pass (to the chorus) holds and it plays only once. That is how a repeat ends.

The route a clip will play (`Project::route`) is worked out by following Next and passes until a clip stops or loops, and it stops when it finds the same state again (same clip with the same pass counters), so an endless song is written once round. The original uses it to drag a whole song out as MIDI.

### 5.3 The song clip, the SONG box and "cue only"

This only matters when the track is **synced** to the host:

- When nothing is launched, the **song clip** plays, locked to the host's timeline: bar 1 of the clip sits at the host's bar `offsetBars + 1` (a setting). It plays in step with the host's position, including the host's own loop (cycle) region.
- Launching a clip takes over from the song clip. **SONG** asks to go back: at the next quantize step the launched clip stops and the song clip carries on from wherever the host timeline is.
- A clip that was **stopped** (by its play button) leaves the track silent, even though the host is still playing. The song clip does not come back on its own; SONG brings it back.
- **Start: cued clips only** (a toggle, only for synced tracks): when on, the host's Play starts only clips that were cued, and never the song clip.
- The loop bracket does not apply to the song clip on the host timeline (it follows the host).

When the track uses its **own transport**, there is no song clip behaviour: pressing play plays the **shown clip** (section 6.4).

### 5.4 Links

Launching a clip by hand also launches every linked clip on the other tracks, with the same "start" flag (section 6). A linked launch is **not passed on** further, so links can never go round in a circle. Links are stored as (track id, clip id) pairs.

---

## 6. Launching, quantize and timing

### 6.1 Launch quantize

One setting per track, chosen with the Q button. Default: **Measure**.

| Choice | Step length in beats (quarter notes) |
| --- | --- |
| Free (at once) | 0: starts in the same audio block |
| 128th, 64th, 32nd, 16th, 8th | 1/32, 1/16, 1/8, 1/4, 1/2 |
| Quarter, Half, Whole, Double whole | 1, 2, 4, 8 |
| Measure | one bar: numerator × 4 ÷ denominator (the host's time signature; 4/4 if the host gives none) |
| Clip length | when the playing clip reaches the end of its current pass. With nothing playing, it falls back to Measure. |

The formula for the note values is `step = (1/32) × 2^(index−1)` for index 1 (128th) to 9 (double whole).

**Where the grid is:**
- **Synced track**: the grid is the host's timeline. The launch happens at `ceil(hostBeat / step) × step`.
- **Own transport**: the grid is the **shared clock** of the playing tracks (6.3), not the track's own playhead. So two tracks started at different times still launch together.
- **Clip length**: at `clipStart + max(1, ceil(played / length)) × length`, where `played` is how far into the clip it is (the loop bracket's jumps are subtracted). The `max(1, …)` means a launch right at the start of the clip waits for the end of that pass.

A launch exactly on a grid line happens at that line (a tiny tolerance of 1e-9 beats is used), not one step later.

### 6.2 The three kinds of launch

1. **Launch with "start"** (a clip's play button, the menu's Play, All play on a synced track): starts the clip, and on a track whose own transport is stopped, also starts the track.
2. **Cue** (a click on the clip already shown): launches at the next step if playing. **While stopped it waits** and starts exactly when playback starts. It doesn't start the track.
3. **Stop** (the playing clip's play button): at the next step the clip stops. On an own-transport track the track stops and its playhead goes back to the start. On a synced track the track goes silent while the host carries on.

Another launch or stop by hand **replaces** whatever was waiting, including an automatic Next or Once ending.

### 6.3 Starting a stopped track, and the shared clock

These are the person's rules from Dec 8 to 11:

- **A clip's ▶ works on its own.** You never need All play first.
- **The first start anywhere is instant.** If nothing plays anywhere (no track and not the host), the track starts in the same block, and **its start becomes the clock's origin**.
- **Later starts wait for the next quantize step** of what is already playing: the shared clock of the tracks with their own transport (the origin of the one that started first), or else the host's timeline if the host is playing.
- Quantize only applies when something else is playing.

When the start time comes, the track's own transport starts and the clip starts **from its beginning**.

The next start time is `origin + ceil((now − origin) / period) × period`, where `period` is the quantize step in milliseconds at the track's tempo. All tracks measure time with one clock they agree on (milliseconds, the same in every instance).

### 6.4 Play without a launched clip (own transport)

When a track's own transport starts and no clip is launched or cued, the **shown clip** is launched implicitly, **from the playhead's position** (not from the start). From then on it is the playing clip, so showing a different clip in the editor while it plays **does not change what plays**.

- A Once clip whose playhead is at or past its end starts from the top.
- A Once clip played this way stops at its end, and the playhead goes back to the start.

### 6.5 All play and All stop

Two buttons at the top, joined like one control. They act on **every open track**, from any window.

**All play**
- Own-transport tracks start from wherever their playhead is. If nothing is playing anywhere, they all start **together 150 ms from now** (so every instance hears about it in time). If something is playing, each starts at its next quantize step.
- Synced tracks launch the clip they show (with "start"), which is cued until the host plays.

**All stop**
- Own-transport tracks stop. **Pressing All stop again while stopped puts the playhead back at the start.**
- Synced tracks stop their launched clips.

How it reaches every instance: each command carries a generation number one higher than any instance has seen. Every instance publishes its newest generation, and an instance that sees a higher one follows that command. A newly opened instance adopts the current generation without acting on it.

### 6.6 What a stop does to the position (own transport)

When an own-transport track stops (All stop, or this track alone), the playing clip **hands its position to the playhead**: the playhead waits in the shown clip at the same place (folded into the clip's length if it loops; back to 0 if a Once clip had ended). A manual cue that was waiting is **kept** and starts at the next start. An automatic Next/Once ending that was waiting is dropped.

### 6.7 Playheads

- Each track has a playhead, drawn over its own staves (here: lanes) in its playhead colour (section 9). A moving playhead is drawn solid; a stopped one at 55% opacity, showing where playback will start.
- A playhead is only drawn while the clip it is in is the clip shown there.
- Tracks with their own transport have a **handle** on top (a small 12 × 8 px tab with a point aiming down). **Drag** it to move the playhead. It snaps to the grid, and Option/Alt drops it exactly. **Click** it without moving to **start or stop that track alone**.
- A synced track's playhead can't be dragged (it follows the host).

### 6.8 Sync and Follow track

- **Sync** (per track, settable from any window): follow the host's transport and tempo, or use the track's own transport and tempo (20 to 300 BPM in the UI).
- **Time signature follow** is a separate switch. A clip that has notes keeps its own time signature. Only empty clips take the host's.
- **Follow track** (in the track's name menu, "Follow track (tempo, play and stop)"): the track takes another track's tempo and starts and stops when that track does, apart from the host. Its time signature stays its own.
  - The follower is forced onto its own transport. Turning sync on for a track clears its leader.
  - When the leader starts, the follower starts from its playhead. If the leader started less than 1 second ago, the follower catches up to the same moment.
  - When the leader stops, the follower stops.
  - Leaders can form chains. The menu disables any track that would make a circle (it walks up the chain of leaders and checks whether it reaches this track), and shows "(it follows this one)" next to it.

---

## 7. The state machine

### 7.1 Launcher state (per track, owned by the audio thread)

| Variable | Values |
| --- | --- |
| `activeClip` | −1 = nothing launched (song mode / fallback), ≥ 0 = the playing clip |
| `stopped` | true = silenced by a stop (synced track stays silent while the host plays) |
| `pendingClip` | −3 nothing waiting, −2 back to song, −1 stop, ≥ 0 a clip |
| `pendingAt` | the beat when the pending change happens |
| `pendingOnPlay` | true = cued while stopped: happens at the moment playback starts |
| `autoPending` | true = the pending change is a clip's own end (Once/Next), not a person's request |
| `clipStartBeat` | the beat where the active clip's tick 0 sits |
| `loopShift` | total beats the loop bracket has jumped back since the clip started |
| `loopPassesDone` | passes through the loop bracket so far |
| `passes[clip]` | how many times each clip has ended automatically since the last launch by hand |
| `pendingStartMs`, `pendingStartClip` | own transport: when the stopped track will start, and with which clip |

What the UI sees (published by the audio thread, polled about 15 times a second):
- `playingClip`: −2 stopped, −1 nothing launched, ≥ 0 a clip
- `queuedClip`: −2 nothing, −1 a stop is waiting, −3 back-to-song is waiting, ≥ 0 a cued clip (it blinks)
- playhead tick (playing, or where it waits) and which clip it is in
- whether the track is running, its tempo

### 7.2 Requests from the UI

The UI never changes launcher state directly. It writes a request into a single atomic slot that the audio thread reads (and clears) at the start of each block:

| Request | Code |
| --- | --- |
| launch clip i | i (plus a separate "start" flag) |
| stop | −1 |
| back to song | −2 |
| take back the cue | −4 |
| nothing | −3 |

Other single-slot requests: start the own transport (at once / on the clock / at a given time / cancel), rewind, seek to a tick, "clip moved from a to b".

If the person presses twice within one block, the later request wins. That is fine at human speed.

### 7.3 Transitions

| From | Event | To |
| --- | --- | --- |
| Idle, track stopped | ▶ on a clip (own transport) | Track starts at once, or at the next clock step; the clip plays from its start. Clip blinks until then. |
| Idle, track stopped | ▶ on a clip (synced) | Clip cued (blinks); starts the moment the host plays. |
| Idle, track stopped | Click the shown clip | Clip cued; starts when playback starts. |
| Clip A playing | ▶ on clip B, or click B when shown | B waits (blinks) until the next quantize step, then A's notes are cut and B starts from its beginning. |
| Clip A playing | ▶ on A (shows a stop square) | Stop waits for the next step; then silent (synced) or the track stops and rewinds (own transport). |
| Clip cued | ▶ on it again | Cue taken back. An automatic Next that was waiting stays. |
| Loop clip | reaches its end | Starts again (no event). |
| Once clip | reaches its end | Stops (as a stop request, exactly at the end). |
| Next clip | reaches its end | Its pass's Go to target starts exactly at the end; the pass counter goes up. |
| Launched clip (synced) | SONG | At the next step, back to the song clip on the host timeline. |
| Playing (own transport) | All stop / playhead click | Track stops; the clip's position goes to the playhead (6.6). |
| Stopped (own transport) | All stop again | Playhead back to the start. |
| Any | Clip reordered | All indexes follow the clip (playing, pending, playhead); pass counters reset. |
| Any | Clip edited while playing | Playback continues with the new notes from the same position. |
| Any | Playing clip deleted (by another window) | Stop. |

When any clip change happens, every sounding note is turned off at exactly that sample first.

---

## 8. The loop bracket

### 8.1 What it is

A bracket over a track's bars. While it is on, playing that track's clip jumps back **from the end of the bracket's last bar to the start of its first bar**. It does this for a set number of passes, or until it is switched off, and after the passes playback **carries on** past it. It is separate from repeat signs in the music, and from the clip's own play mode.

It is stored **in each clip** (four values): `loopOn`, `loopFrom`, `loopTo` (bar indexes, both included) and `loopPasses` (0 = until switched off).

### 8.2 Turning it on and off

- **The loop button** in the transport row, next to All play / All stop. It acts on the clip shown. It is lit while the bracket is on. Right-click it for the passes menu. Its hint reads "Loop: on, measures 5 to 8, 4 passes" or "Loop: off (click for a loop bracket: over the selection, else 4 measures from the insertion bar)".
- **The name menu of any track** has "Loop bracket" (a tick toggle) and "Loop passes ▸". So any track's bracket can be switched from one window.
- Where it goes when switched on:
  1. Over the **selection's bars**, if there is a selection.
  2. Otherwise, if it was **never set before**, over **4 bars starting at the bar with the insertion point** (here: the cursor or the visible area's first bar).
  3. Otherwise **where it was last time**.
  It is then clamped to the clip's bars.
- **Switching it on or off while playing is allowed** and is seamless. See 8.4.

### 8.3 Passes

The passes menu (right-click the bracket or the loop button): **Until switched off** (default), 2, 3, 4, 5, 6, 8, 12, 16 passes. "N passes" means the bracket's bars play N times in all, then playback goes on past the end. The next time playback reaches the bracket (a Loop clip coming round again), it loops again.

### 8.4 How playback treats it

Inside the audio block, for the clip that is playing:

1. `pos = beat − clipStart − loopShift` (folded into the clip length if the clip loops).
2. The bracket's start and end in beats (`ls`, `le`) are worked out from the bars **with repeats unrolled**: start = the first time bar `loopFrom` plays; end = the end of bar `loopTo` the first time it comes after that (or the end of the clip if it never does).
3. If `le` falls inside this block, the block is split there:
   - Play up to `le`.
   - If passes are unlimited, or `loopPassesDone + 1 < passes`: cut all notes, `loopShift += (le − ls)`, `loopPassesDone += 1`. If the clip's own end was waiting (Once/Next), it moves later by the same amount, so it still happens at the real end of the clip.
   - Otherwise: `loopPassesDone = 0` and play on.
   - Play the rest of the block from the new position.

Because the jump is stored as an offset (`loopShift`) rather than by moving the playhead, switching the bracket off mid-play simply stops further jumps, and the music carries on from where it is. Switching it on when the position is already past its end means it plays on, and catches the bracket the next time round. Switching it on before the bracket means it loops when it gets there.

It applies to launched clips (synced or not) and to the shown clip playing on an own transport. It does **not** apply to the song clip following the host's timeline.

Bars added or deleted before or inside the bracket move or stretch it so it keeps the same music.

### 8.5 How it looks and how to drag it

- A rounded bar 7 px tall, 22 px above the top of that track's staves (here: above its lanes or bar ruler), from the left edge of the first bar to the right edge of the last.
- At each end, a **handle** (8 px wide, 4 px taller than the bar above and below) with a 2 px line down to the top of the staff.
- The bars inside are lightly tinted with the bracket colour (7% opacity) over the staff's full height.
- Colour: the track's colour number **minus 6** (section 9).
- **Drag an end handle** (within 8 px of an end) to stretch or shrink it. **Drag the middle** to move the whole bracket. Both snap to whole bars, and it can't be smaller than one bar or go past the clip's ends.
- The hit area is the bar enlarged by 8 px sideways and 3 px up and down.
- The change is applied when the drag ends (not during it).
- **Right-click** the bracket for the passes menu.
- Every track whose bracket is on shows its own bracket over its own staves in the full score.

---

## 9. Colours

- **19 numbered colours** shared with the person's AUv3:2 app. Always call them by number ("Colour 7"), never by name.

| # | Hex | # | Hex | # | Hex | # | Hex |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | #B9EE73 | 6 | #3A667A | 11 | #7F3391 | 16 | #F07902 |
| 2 | #9ED27B | 7 | #254C75 | 12 | #A23488 | 17 | #EA9A01 |
| 3 | #83B77E | 8 | #14306E | 13 | #C23776 | 18 | #E2B607 |
| 4 | #6A9B7F | 9 | #393283 | 14 | #DB435B | 19 | #D2D32F |
| 5 | #51817E | 10 | #5C338F | 15 | #ED5935 | | |

- Numbers wrap round: `wrap(n) = ((n − 1) mod 19) + 1`, so 0 is 19 and 20 is 1.
- **Track colour**: each track has one. A new track takes **the newest track's number + 3**, or the next free number after that. **No two tracks ever share a colour**: if two do (a duplicated track), the newer one moves on. The host's own track colour is ignored.
- **Clip colour**: the track's colour by default ("Track colour"), or a fixed colour per clip. (The original offers 9 named colours here; for the iPad, offering the numbered colours instead fits the person's rule.)
- **Selection colour** and **playhead colour**: the track's number **+ 12** (as green is to red).
- **Loop bracket colour**: the track's number **− 6**.
- **Playing dot** on a clip's play button: #3DDC97.
- **Text** on any colour: black or white by WCAG contrast.
- House style (dark mode): page #171916, panel #20231F, soft #2A2D28, lines #41443D, ink #F2F0E9, muted #A4A69C. Light and dark modes. System font (SF Pro). No pop-up tooltips: a hint line at the bottom left shows each control's name.

---

## 10. How it works with the editor

- **Showing is not playing.** A click shows a clip. A second click on it launches. The editor always edits the shown clip, whatever plays.
- **Editing while playing is live.** Every edit rebuilds that track's playable data and swaps it in for the audio thread at once. The playing position stays where it was.
- The **playhead** appears in the editor only when the shown clip is the clip that plays (or, stopped, the clip where the playhead waits).
- **Selecting bars** and pressing the loop button puts the bracket over the selection.
- **Other tracks**: clicking another track's staff or number button makes this window edit that track. The clip row then shows that track's clips, and every control (launch, stop, cue, SONG, Q, rename, reorder, menu) acts on that track as if pressed in its own window.
- Keyboard focus goes back to the editor after every button press, so typing notes never stops working.
- Splitting a clip, duplicating, and importing files (one clip per part) all add clips to the row.
- A new track starts with one clip.

---

## 11. How the code is built (for porting)

### 11.1 Data model (no UI, no audio)

```
Project                         // one per track, saved with the host session
  clips: [Clip]
  selectedClip: Int             // the shown clip
  songClip: Int                 // −1 = none
  quantize: LaunchQuantize      // Free, N128 … DoubleWhole, Measure, Clip
  followHostTempo: Bool         // synced
  followHostMeter: Bool
  cueOnly: Bool                 // host Play starts only cued clips
  offsetBars: Double            // where the song clip's bar 1 sits on the host timeline
  colourNumber: Int             // 1…19 (0 = not chosen yet)
  followTrack: TrackID          // 0 = none
  selectNumber: Int             // selection colour override (0 = derived)

Clip
  id: UInt32                    // lasting id, unique in the project (0 = not given yet)
  name: String                  // "Clip" / "Clip n" = automatic
  colour: UInt32                // 0 = track colour
  mode: Once | Loop | Next
  goTo: [UInt32]                // per pass: a clip id, kGoNext (0xFFFFFFFF) or kGoStop (0)
  links: [(track: UInt64, clip: UInt32)]
  score / pattern               // the music; also holds the loop bracket:
     loopOn: Bool, loopFrom: Int, loopTo: Int, loopPasses: Int   // bars, both included; 0 passes = until off
```

Helper functions:
- `fixIds()`: gives every clip without an id (new, copied, imported) one that no other clip has.
- `indexOfId(id)` → position or −1.
- `nextAfter(clip, pass)` → where a Next clip goes after its (pass+1)th ending: −1 = stop.
- `route(start)` → the list of clips that will play (for export).
- Everything that refers to a clip **across time** (Go to, links) uses ids. Everything **inside one moment** (playing, pending, shown, song) uses positions, and those are remapped when clips move.

Saved format: plain text with a format number, raised whenever saved data changes, and older versions still read.

### 11.2 Threads

```
 UI thread                         audio (render) thread
 ─────────                         ─────────────────────
 Project (edited here only)
     │ on every edit
     ▼
 build PlaySet ──atomic pointer swap──▶ reads current PlaySet each block
 (immutable snapshot)                  (keeps its own launcher state)
     │
 requests ──single atomic slots──────▶ read and cleared at block start
     ▲
 status ◀──────atomics────────────────  playingClip, queuedClip, playhead, running
 (polled ~15 Hz for drawing)
```

- **PlaySet** is an immutable snapshot built on the UI thread after every edit. Per clip: the event sequence, its length in beats, loops yes/no, the loop bracket's start/end beats and passes, and the Go to targets resolved to positions. Plus the song clip, the shown clip, offsetBars, sync and cueOnly.
- It is published with an atomic pointer. The last **16 snapshots are kept alive**, so the audio thread never reads freed memory. No locks and no allocation on the audio thread.
- The audio thread owns all launcher state (7.1). The UI only sends requests (7.2) and reads status.

### 11.3 One audio block, step by step

```
1. Read the transport:
   synced → host playing?, beat position, tempo, time signature, host loop points
   own    → handle rewind / seek requests; playing = ownPlaying; beat = ownBeat; tempo = own tempo
   If own transport just stopped while a clip was launched → hand position to the playhead (6.6).
2. beatsPerSample = tempo / 60 / sampleRate; barBeats = num × 4 / den; blockEnd = beat + n × beatsPerSample.
3. Own transport: take a start request → pendingStartMs = now, or next clock step (6.3).
4. Take "clip moved" → remap activeClip, pendingClip, pendingStartClip, queued, playhead; reset passes.
5. Take the launch request:
   −4 cancel cue → drop a manual pending (and a pending track start with a clip)
   start flag && own transport && stopped → pendingStartMs = startTime(); pendingStartClip = req
   otherwise → pendingClip = req; pendingAt = next quantize step (6.1); pendingOnPlay = !playing && req ≥ 0
   (a launch by hand resets passes and clears autoPending)
6. If pendingStartMs has come → ownPlaying = true; set the clock origin (shared origin or this start);
   catch up if late (< 1 s); if a clip goes with it → pendingClip = it, applied now.
7. Own transport just started with nothing launched → activeClip = shownClip from the playhead (6.4).
8. Active clip doesn't loop and nothing is pending → pendingClip = Go to target (or −1 stop),
   pendingAt = clipStart + length, autoPending = true.
9. Play the block:
   pendingOnPlay && playing          → apply now, play the block
   pendingAt ≤ beat                   → apply now, play the block
   pendingAt inside this block        → play up to the split sample, apply, play the rest
   otherwise                          → play the block
   "apply" = all notes off at that sample; count a pass if autoPending; then
             clip → activeClip = it, clipStart = that beat, loopShift = 0
             −1   → activeClip = −1, stopped = true (own transport: stop and rewind after this block)
             −2   → activeClip = −1, stopped = false (song clip again)
   "play" goes through the loop bracket splitter (8.4), then the note scheduler.
10. Which sequence plays: activeClip if any; else the fallback =
       own transport → the shown clip
       synced        → the song clip (none if cueOnly), offset by offsetBars × barBeats, host loop applied.
11. Advance ownBeat; publish playingClip, queuedClip, playhead tick (folded into the clip length when it loops).
```

The **note scheduler** takes a sequence, an offset (the beat where tick 0 sits), "loops every N beats", and the block's beat range. It emits note-ons and offs with sample offsets, remembers sounding notes so it can end them, and has `allNotesOff(sample)` and `reset()`.

### 11.4 Talking between tracks

In the original, every track is a separate plugin instance (CLAP or VST3, possibly in separate processes), so they share a block of **POSIX shared memory**. Each instance publishes a status record a few times a second (colour, playing clip, cued clip, playhead, synced, running, clock origin, tempo, All play generation, start time) and its project as text. Small numeric "seek" codes carry commands to a single instance (stop clips, cancel cue, back to song, launch clip id, set colour, set sync, toggle play alone), and a mailbox carries larger edits (a clip's notes, a whole clip list, settings). Each instance has a lasting 64-bit id kept in its saved state.

The iPad app may not need any of this. See 12.3.

---

## 12. What changes on iPad (touch) and in an AUv3 host

### 12.1 Touch instead of mouse

| Desktop | iPad suggestion |
| --- | --- |
| Hover shows a stop square on the playing clip's ▶ | No hover on touch. **Always draw the stop square on the playing clip's button** (on the green dot), so the next tap's meaning is visible. |
| 22 px play button | Too small for a finger. Make each slot at least **~64 × 64 pt** and give the play button a **44 × 44 pt** touch area (it can still look small). Or make the left third of the slot the play zone. |
| Right-click menu | **Long-press** (about 0.5 s) without moving opens the clip menu (a context menu or popover). |
| Hold 300 ms then drag to reorder | **Long-press then move** reorders (lift the clip and show the drop bar). Long-press and release without moving opens the menu. This matches how iPadOS context menus with drag work. |
| Double-click to rename | "Rename" in the long-press menu. A double-tap is also fine, but a double-tap's first tap must not leave a cue behind (the original takes it back). |
| Click the shown clip to cue | **Tap the shown clip** to cue/launch. Same rule. |
| Mouse wheel scroll | **Swipe the row sideways** (a scroll view). Keep auto-scroll to the shown clip. |
| Drag out of the row as MIDI | Optional: iPadOS drag and drop of a .mid file to Files or another app. |
| Loop bracket handles 8 px | Give the handles a **44 pt touch area** each. A tap on the bracket opens the passes menu (no right-click). |
| Playhead handle (click = play/stop alone, drag = move) | Same, with a bigger touch target. |
| Hint line on pointing | No hover hints on touch. Show the name and state briefly in a status line on touch-down, or rely on clear pictures. |
| Option/Alt-drag for no snapping | A second finger held down, or a "snap" toggle. |

Keep these exactly the same, because they are the heart of the design: a tap on ▶ launches or stops, the shown clip is separate from the playing clip, a second tap on the shown clip cues it, the clip shows its state by blinking and by the green dot, and the loop bracket's on/off and passes can change during playback.

### 12.2 Inside an AUv3 host

- **Transport and tempo**: read them in the render block from the host's **musical context block** (current beat position, tempo, time signature) and **transport state block** (playing, cycling, and the cycle start/end beats). These match what the original reads from the host's play head. Hosts differ in what they give, so treat each value as optional, as the original does (it falls back to 120 BPM and 4/4).
- **Sample-accurate MIDI out**: emit MIDI events with the sample offset inside the buffer, as the original does. An AUv3 piano roll is usually a MIDI processor (`aumi`) or an instrument with MIDI output, and sends through the MIDI output event block.
- **Own transport**: an AUv3 can't start the host's transport. The own transport counts samples in the render block, as the original does. For a clock shared between instances, use the render timestamp's host time (`mHostTime`, in mach absolute time units), which every instance in the same process sees the same way.
- **Real-time rules**: the same as the original. No locks, no allocation, no Objective-C/Swift messaging on the render thread. Use an atomic pointer to an immutable snapshot (11.2), single atomic request slots, and atomics for status. Keep old snapshots alive for a while (the original keeps 16), or free them on the main thread later.
- **Saving**: the project (all clips, settings, colour, lasting id) goes into the AU's `fullState` (or `fullStateForDocument`) as data, with a format number.
- **Host-only behaviour**: the original hides things that only work in Bitwig. In AUv3, the song clip following the host timeline works in any host that reports its beat position. Check each host (AUM, Cubasis, Logic for iPad, Loopy Pro, GarageBand).

### 12.3 Several tracks on iPad

The original's "every track sees every track" (links, All play/All stop for all tracks, follow track, one shared clock, editing another track's clips, unique track colours) needs instances to talk to each other.

- On iOS, instances of the same AUv3 extension loaded by **one host** normally run in **one extension process**. A shared registry in memory (a singleton with atomics, holding each instance's status and an inbox) can replace the original's shared memory.
- Instances in **different hosts** are in different processes. An App Group container can carry slow things (settings, clip lists), but it isn't fast enough for timing. Keep timing per host.
- If the iPad app is a **single instance with several lanes or tracks inside it**, the whole multi-track part becomes simpler: all of it is one Project with several tracks in one process, and All play, links, follow and the shared clock are ordinary in-memory calls.

**Recommendation**: build the launcher for one track first (sections 2 to 10 without links, follow track and multi-track All play), with the data model and audio-thread design from section 11. Add the multi-track parts once the app's track model is decided.

---

## 13. Edge cases worth copying

- The only clip can't be deleted.
- Deleting a clip before the song clip moves the song clip's index down. Deleting the song clip leaves none.
- Reordering, Move left/right, and receiving a new clip list all keep the shown clip, the playing clip and the song clip on the same clip (matched by id), not on the same position.
- A clip that another window deletes while it plays stops.
- A Go to target that was deleted counts as Stop.
- A Next clip whose "next in the list" is past the last clip stops.
- A clip with length 0 never ends by itself (avoids endless instant loops).
- Pass counters cap at 60000.
- A cue on a stopped synced track waits for the host's Play, and starts right at the host's start position, not at the next step after it.
- On a track with its own transport, if the host is stopped and nothing else plays, "Measure" quantize doesn't make a first start wait: the first start is instant.
- Bar length for Measure quantize comes from the host's time signature (or 4/4 when there is none), not from the clip's own. (On iPad it may be nicer to use the playing clip's time signature when the track isn't synced; this would be a change from the original.)
- A clip's time signature never changes behind your back: when following the host's meter, only empty clips take it.
- Every jump (clip change, loop bracket jump, stop) cuts sounding notes at that exact sample, so nothing hangs.
- When a launch and a loop bracket jump fall in the same block, the bracket jump also delays a waiting Once/Next end by the same amount.

---

## 14. Short acceptance checklist

1. With nothing playing, tap ▶ on clip 2: it starts at once and loops.
2. While it plays, tap ▶ on clip 3: it blinks, then starts on the next bar line; clip 2's notes stop exactly there.
3. Tap clip 3's ▶ again (it shows a stop square): it stops on the next bar line, and the playhead goes back to the start.
4. Tap clip 1 (shows it), tap it again (it blinks while stopped), press All play: it starts at once.
5. Set clip 1 to Next with Go to "1st pass: 1, 2nd pass: 2": it plays 1, 1, 2, then whatever 2 does.
6. Set Q to "Clip length": a launch waits for the end of the playing clip's pass.
7. Select bars 5 to 8 and press the loop button: the bracket appears over 5 to 8 in the colour 6 below the track's. Playback loops there. Set 2 passes: it plays them twice, then goes on.
8. Switch the bracket off while it loops: playback carries on smoothly without a jump.
9. Drag the bracket's right handle to bar 10 and the middle one bar left: it snaps to whole bars.
10. Synced: Play in the host plays the song clip; launch clip 2; SONG brings the song clip back at the next step, in its place on the timeline.
11. Edit notes in the playing clip: you hear the change at once and the position doesn't jump.
12. Reorder the playing clip by long-press and drag: it keeps playing, and its Go to and links still point to the right clips.
