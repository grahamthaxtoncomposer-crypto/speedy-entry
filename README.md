# F--k you, Piano Roll!

A note-effect plugin for Bitwig (CLAP, plus VST3) that lets you write music on a
staff with a classic keyboard entry workflow: arrow keys place the pitch,
number keys enter the note. It plays the notes as MIDI into the instrument after
it on the track, in time with Bitwig.

Inspired by the keyboard entry workflow of a discontinued notation program. It
is an independent re-implementation and contains no code, artwork or fonts from
that product. Music symbols use the free Bravura font (SIL Open Font Licence,
see `resources/fonts/OFL.txt`).

## What it does

- Single staff or grand staff, any clef on any staff, clef changes at a measure
  or before any note. Staves move apart to make room for very high or low notes
  when you leave the entry frame.
- **Grand staff** button (Cmd+Shift+G) splits a single staff at middle C
  (middle C goes on the top staff); turning it off brings the notes back up.
  **Move to staff** buttons (Cmd+Shift+Up / Down) move a note, or the
  selection, to the other staff. **Clef** button: treble, alto, tenor, bass at
  the insertion bar (Cmd+Option+Shift+1-4).
- A note that doesn't fit in the measure opens a choice window: 1 push it into
  the next measure (tied; asks again if that one gets too full), 2 push
  everything along to the end of the clip, 3 type a time signature for this
  measure (one that fits is filled in), 4 leave it too full, Esc cancel, with
  "do this every time" (also in Settings). Writing on past the end of a full
  measure, or pressing Right past the end, adds measures.
- Octave lines: notes always sound where they are; past 3 ledger lines they
  are written under an automatic 8va / 8vb / 15ma / 15mb line. Click a line to
  pick it: dotted lines show its first and last note, drag those ends to other
  notes, or press Delete to write the notes at concert pitch (the line doesn't
  come back). The Octaves palette puts lines on the selection by hand and has
  the octave clefs. All of it is saved with the clip.
- Full score: every copy of the plug-in shows the other tracks that use it as
  staves, like a score (oldest track on top). The Tracks button and the staff
  names hide, show and reorder them. Click another track's staff to edit its
  clip from this window; the changes go straight to that track. The clip
  strip then shows that track's clips and everything works on them as in
  its own window (play, stop, cue, play modes, rename, New, Delete,
  Duplicate, Split...), and the notes you type sound on its instrument.
  The toolbar and Playback settings then belong to that track too: tempo,
  sync, time signature follow, Start mode, the hear buttons, MIDI through,
  the song clip's start bar and the playback lengths and velocities. Next /
  previous clip, MusicXML export and import also work on the track shown.
  Copies find
  each other through a small block of shared memory, also across separate
  plug-in processes and between the CLAP and VST3 builds.
- Delete keys: forward delete turns a note into a rest; back delete removes it
  and closes the gap in the measure. Cmd+Delete, the Delete... buttons and
  Delete in the Select tool ask how: turn into rests, close the gap in the
  measure (rests fill its end), or close the gap in the whole clip (the music
  after moves back and is barred again), or Cancel. "Do this every time" and
  Settings make the choice stick. Enter adds the crossbar's pitch to the note
  under the bar.
- Every command has a button in a palette. Tooltips show the keys.
- Keyboard entry with the Mac keys: number keys 1-8 (64th to double whole),
  arrows for pitch, `.` dot, `+`/`-` half steps, `9` respell, `*` accidental,
  `=`/`T` tie, Option+number tuplets (Option+1 any ratio), Option+Shift+number
  rests, Enter chord note, `;` grace, `` ` `` slashed grace, `/` beams, `L` stem,
  Shift+Up/Down staff, `[` `]` measures, Esc leaves and re-enters the frame,
  Shift+I insert mode
- Four layers (voices): `'` switches layer 1/2, Cmd+Option+1-4, or the 1-4
  buttons. Other layers are greyed while you type.
- Entry and Select tools, each with its own second row: Entry has Insert and
  the entry palettes (Notes, Rests, Pitch, Ties & beams), Select has the grid and
  its own palettes for the selected music (Select, Edit, Transpose, Rhythm,
  Stems & beams: transpose by step, half step or octave, double or halve the
  note values, flip stems, join beams); Articulations, Octaves, Dynamics and
  Move are in both and act on every selected note.
  Leaving a measure you were writing in fills the rest of it with rests.
- Selecting: Select by dragging (snaps to the grid: free, 128th
  to double whole, or whole measures), Shift+arrows, Cmd+A. Cmd+C / Cmd+X /
  Cmd+V copy, cut and paste, also between clips.
- Dynamics pppp to ffff (Option+D or the measure menu), each a fixed velocity
- Velocity lane under the staff, like Bitwig's: drag dots to change velocity;
  selecting notes selects their dots
- Staccato, tenuto, accent, slurs (`(` and `)`), all change playback,
  Classical-style defaults, adjustable in Settings
- Hear notes: each note plays once, short, as you enter it
- Clips in a left-to-right row of small numbered slots like Bitwig's launcher
  (double-click to rename), New / Duplicate / Delete buttons, a song clip that
  follows Bitwig's timeline, drag-out as MIDI
- Each clip plays from its own play button (press again to stop, with the
  launch quantize). A click on a clip shows it; a click on the clip already
  shown cues it. Each clip's play mode (the picture at its bottom right, or
  the right-click menu): Loop, Once, or Next, which goes on to the next clip
  or to the clips picked in Go to, one per pass, to chain clips into a song.
  Link starts clips in other tracks together with this one.
- All play and All stop at the top reach every open track (All stop again:
  back to the start)
- Tempo and meter follow Bitwig, each switchable; own BPM when the tempo is
  not synced. A clip with music in it keeps its own time signature when the
  track follows Bitwig's (the hint line says so); empty clips take Bitwig's.
- Loop brackets (the loop button, or a staff name's menu, for any track):
  any number per clip, side by side, over that track's staves, in the colour
  six numbers before the track's. The loop button hides them all (none plays)
  and shows them again; a clip without any gets one (over the selection, else
  4 measures from the insertion bar). Drag in the free room beside a bracket
  to draw another. Click a bracket to switch it on or off (one that is off is
  drawn as an outline and keeps its place); its small x deletes it; drag
  either end's handle to stretch it, the middle to move it (it stops at the
  next bracket).
  Both snap to the grid, also inside a measure; with the free grid they
  go anywhere, with the measure grid to the barlines.
  Right-click a bracket for its menu. The small button above its start shows
  how it plays; a click goes on to the next way: Loop, Loop backwards (its
  notes back to front each pass), Loop ping-pong (forwards, then backwards;
  each way is a pass), Once, Next or Custom. Passes are "until switched off"
  (the default), 1 to 10, or Custom... for any number up to 9999. A custom
  loop has its own direction, passes and what happens after them, and shows
  its passes in parentheses. Everything works while playing: when the playhead gets to
  a bracket, it does what the bracket is set to then, and changing it while
  the playhead is inside counts at once; switching one off plays on the clip's
  way from where the playhead is. Brackets work
  apart from repeat signs, and a MIDI file dragged out has them written out.
  The line at the bottom left names the bracket part under the mouse, with its
  key. Keys (they work on the bracket under the mouse, else the one at the
  insertion bar): Cmd+Shift+L shows or hides the brackets, Cmd+Option+N makes
  a new one, Cmd+Option+O switches one on or off, Cmd+Option+P goes to its
  next play mode, Cmd+Option+Shift+P asks for its number of passes,
  Cmd+Option+Backspace deletes it. All are in the Commands window.
- A whole clip can play Forwards, Backwards or Ping-pong too: the play mode
  button on its tile goes through Loop, Loop backwards, Loop ping-pong, Once
  and Next (also in the clip menu; "Whole clip plays" is in the staff name
  menu). Inside a loop bracket that is on, the bracket's own way counts; past
  it the clip goes on its own way.
- Follow track (staff name menu): a track takes another track's tempo and
  starts and stops with it, apart from Bitwig; its time signature stays its
  own. A leader can follow Bitwig or another track, so tracks form a chain;
  the menu never lets two tracks follow each other round in a circle.
- Takes the Bitwig track's colour (or your own pick); light and dark modes
- Export MusicXML (.musicxml or compressed .mxl)
- Drop MIDI files on the window: each track with notes becomes a new clip.
  Notes snap to 16ths, or to triplets where the playing is in thirds (swung
  eighths read as triplet quarter + eighth); notes let go early count as held to the next note,
  long notes tie over bar lines, voices go into layers (highest in layer 1),
  a grand staff when the notes need both clefs, meter and key from the file,
  each note keeps its velocity. High notes get octave lines by themselves.
- Pick a slur, tie, dynamic, staccato, tenuto, accent, octave line, clef
  change, key or time signature change by clicking it: dotted lines and
  handles show its notes (drag a handle to another note), Delete removes it;
  after a deleted clef or signature the one before it carries on
- **Commands** button (Cmd+K) lists every command; the key map is a text file
  you can edit

The full key map is in `core/src/KeyMap.cpp` (`KeyMap::defaultText`).

## Building

Requires CMake 3.22+ and a C++17 compiler. JUCE and clap-juce-extensions are
downloaded automatically.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target StaffPaper_CLAP StaffPaper_VST3 core_tests
./build/core_tests
```

The GitHub Actions workflow builds signed (ad hoc) Apple Silicon bundles on
every push; download them from the run's artifacts. See `docs/INSTALL-mac.txt`.

The plugin's name is set once, in `PLUGIN_DISPLAY_NAME` in `CMakeLists.txt`.

## Layout

- `core/` — notation model, entry editor, key map, playback scheduler,
  save/load, MusicXML export. No JUCE; unit tested in `tests/`.
- `plugin/` — JUCE plugin: processor (MIDI out, transport sync, launcher),
  staff view, clip view, editor window.
- `tools/RenderCheck.cpp` — draws a sample score to PNG for checking notation
  without a DAW.
