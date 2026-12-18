# Handover: "F--k you, Piano Roll!" (Bitwig notation plugin)

Updated December 18, 2026, evening (Berlin), for moving to another account. This replaces the Dec 8 and Dec 12 handovers. It is written for whoever continues the work, such as a new Claude chat, a new account, or a developer. The reader needs no earlier memory: everything is in this file, the repo's `README.md`, and `docs/`.

**How to use it:** attach this file (or point to it in the repo) and say: "Read HANDOVER.md first. It is the full brief and your working rules for this project."

**Starting in a new account:**
1. Give Claude this file, or the whole zip `fkypr-handover-2026-12-13.zip`.
2. Connect GitHub (login `grahamthaxtoncomposer-crypto`) and add the repo `grahamthaxtoncomposer-crypto/speedy-entry`. The branch is `claude/project-thread-irbo3j`.
3. If GitHub can't be connected, the zip holds the code as of Dec 13 (d38cf2f, without the Dec 18 curve bend) with its history in `files/speedy-entry.bundle`: `git clone -b claude/project-thread-3935ch speedy-entry.bundle speedy-entry`.
4. To build and install on the Mac, Claude needs to run on that Mac (Part 1.4). The checkout is already there in `~/Developer/speedy-entry`.
5. Use one account at a time on that checkout. Pull before starting, push when done.

---

## Part 0: Where things stand (read this first)

This part wins wherever the text further down differs.

**Branch:** `claude/project-thread-irbo3j` is the newest code and contains every other branch. To see the newest commit: `git log -1 origin/claude/project-thread-irbo3j`.

**The handover lives here:** this file in the repo, on that branch, is the current handover. Update it and push after every install, so a new account only needs to pull the repo. Copies elsewhere (Desktop, Downloads, zips) are older snapshots.

**Installed on Graham's Mac:** 341995d (Dec 18, 22:46, branch `claude/project-thread-irbo3j`), which is also the newest code. Before it: d38cf2f (Dec 13, 11:04), kept in `~/Developer/replaced-plugins-2026-12-18/224631/`.

After an Xcode or macOS update, run `cmake --build build --target clean` before building: object files from two SDK versions made the link fail on Dec 18 ("linking with album file").

### Dec 18: curve bend follows the mouse (branch `claude/project-thread-irbo3j`, 341995d, installed)

- Graham's ask: with the velocity lane's Curve tool, holding Option while dragging bends the curve **through the mouse**. Both ends stay put; left and right move the bend along the curve (how soon it rises or falls), up and down set its depth. Above or below both ends, the mouse point is the curve's peak (flat there); between them, the curve passes through it. It never overshoots (monotone cubic through three points, `StaffView::curveY`). A small ring marks the bend point. Without Option the curve tool works as before (wheel and Shift still set its power shape).
- Resonance (Graham's second ask): add Shift while Option-bending and the bend point stays; the mouse sets a bell at it, like an EQ band. Up = bump up (louder), down = dip, left = narrower (higher Q), right = wider. It keeps the ends fixed and stays inside the lane. Releasing Shift goes back to moving the bend, keeping the bump. Each new curve starts with none.
- Checked off-screen (Xvfb: peak dragged left and right; bump raised and narrowed on 32 quarters). Not checked in Bitwig.

### New in d38cf2f

- Two loop bracket keys moved because Bitwig uses them: new bracket is Cmd+Option+N (was Cmd+Option+L, Bitwig's fixed length), number of passes is Cmd+Option+Shift+P (was Cmd+Shift+P, Bitwig's insert silence).
- How Bitwig's keys were read: Graham's saved key map, `~/Library/Application Support/Bitwig/Bitwig Studio/keyboard-shortcuts/*.bwkeymap` (modifier byte: 1 Shift, 2 Control, 8 Option; Command is its own field). He says he uses the defaults. Check new keys against it.
- Older plug-in keys that Bitwig also uses, left alone: Cmd+L, Cmd+I, Cmd+E, Cmd+=, Cmd+Shift+G, Cmd+Option+V, and the Cmd+Shift / Cmd+Option arrows.

### New in 7ef3e1c (asked by Graham on Dec 12, waiting for his feedback)

- The hint line at the bottom left names the bracket part under the mouse with its key: play mode button, x, the bracket, its ends, the free room beside it, and the loop button.
- The Commands window has a "Loop brackets" group. Keys: Cmd+Shift+L show or hide, Cmd+Option+N new, Cmd+Option+O on / off, Cmd+Option+P next play mode, Cmd+Option+Shift+P number of passes, Cmd+Option+Backspace delete. They work on the bracket under the mouse, else the one at the insertion bar or selection, else the clip's only one. Their buttons can be put in a custom bar.

Checked off-screen: every hint, every key, the Commands window. Not checked inside Bitwig, nor whether Bitwig keeps any of these keys for itself.

### New in b3d3b1c (asked by Graham on Dec 12, waiting for his feedback)

- The Passes menus of brackets and custom loops (clips too) list 1 to 10, then Custom…, which opens a small window for any number up to 9999. "Until switched off" / "Until it is stopped" stays on top.
- The custom loop button shows its passes in parentheses, "(4)", or "(∞)" without an end: inside the button on a bracket, above the icon on a clip. A bracket too short for it shows only the icon.

Checked off-screen: the menu items, the window, saving and the labels. Not checked inside Bitwig.

### New in 7718505 (all asked by Graham on Dec 12, waiting for his feedback)

- Colour pickers for track, playhead and loop bracket at the top of the settings.
- The loop button hides every bracket of the clip and none plays; on brings them back as they were.
- A drag in the free room beside a bracket draws another one. Brackets may touch but never overlap.
- A small x above a bracket's end deletes it. A click on a bracket switches it off or on.
- Each bracket's button cycles Loop, Loop backwards, Loop ping-pong, Once, Next, Custom.
- Custom loop, on brackets and on clips, with its own icon: a right-click sets direction, passes and what happens after them (can differ each time).

Checked: `core_tests` pass; live playback equals the written-out order in 9,000 random cases; the bracket mouse actions, the mode button, the loop button and saving were run in an off-screen window. Not checked: the right-click menus by hand, and anything inside Bitwig itself.

Projects saved with this build use newer format numbers (project and score), so the older builds can't open them.

### Nothing is half done

Everything Graham asked for so far is built, installed and pushed. What's open is his feedback on the items above, and the questions below.

### Next idea: the modification bracket

Graham wants a second kind of bracket, in another colour, that develops the music under it without changing it (rotate, retrograde, mirror and more), with a Set button that makes it permanent. The research and a suggested first version are in `docs/modification-bracket-ideas.md`. **He hasn't answered yet** whether to start on that first version. Don't build it before he does.

Also unanswered: whether a new bracket on the Free grid should begin exactly at the insertion bar (it begins at the measure now).

---

## Part 1: Working rules

### 1.1 Who you work for and how

- The owner is **Graham**, a composer who used Finale for 25 years. Finale has been discontinued, and he prefers Bitwig to Dorico, so he is building his own staff-entry plugin for Bitwig.
- He is not a programmer. He tests in Bitwig and reports back in short, quickly typed messages, and typos are normal. Read for intent.
- Reply in plain, friendly sentences. Lead with what changed and what he should try. Don't talk about code unless he asks.
- His rules in 2.4 are decisions he has already made, so don't ask him about them again. When a new ask can be read more than one way, start on the most likely reading and say which one you chose.
- Never merge a pull request or delete a branch unless he asks.
- He sometimes sends a message meant for another of his projects (vii°/V, AUv3:2) by mistake. If a request doesn't fit this plugin, ask before building it. "Do the thing" means the Mac install described in 1.4; in AUv3:2 it means an iPad install.
- He declined screen access (computer use) for Claude. Don't ask again.

### 1.2 Repository

- GitHub: `grahamthaxtoncomposer-crypto/speedy-entry` (private).
- Stack: C++17, CMake 3.22+, **JUCE** and **clap-juce-extensions** (both fetched by CMake), and the Bravura font (SIL OFL) for music symbols.
- Formats: CLAP (his default), VST3 and a standalone app. Keep all three identical. When Graham says "VST", he means CLAP too.
- The display name is set once, in `PLUGIN_DISPLAY_NAME` in `CMakeLists.txt`.

### 1.3 Branches, pull requests and what is installed

- **`claude/project-thread-irbo3j` is the newest code (see Part 0), and it contains every other branch** (`claude/project-thread-bg3qm0` stands at d757dcc). It includes `first-build`, `claude/project-thread-67gdah`, `claude/project-thread-gp9mnd` (PR #2), the palette branch `claude/project-thread-ghh0ku` (f1ec91d) and the grand-staff branch `claude/project-thread-48gzyu` (e013893). Nothing on any remote branch is missing from it.
- What is installed: see Part 0. Graham installs a newer build by saying "do the thing".
- Builds that Graham replaced are kept on his Mac in `~/Developer/replaced-plugins-<date>/<time>/`. The newest is `replaced-plugins-2026-12-18/224631/` (d38cf2f).
- Open PRs: **#1** `first-build` → `main` and **#2** `claude/project-thread-gp9mnd` → `first-build`. Both are long out of date, because irbo3j contains them. Keep them open until Graham decides. Sensible next steps are to open one PR from `claude/project-thread-irbo3j` into `first-build` (or straight into `main`) and to start new work on a fresh branch from its newest commit.
- `main` holds only the initial commit. `staff-tool-wip` and `wip-mark-handles` are old and already folded in, so leave them alone.

**Other open threads (not finished, may have newer work on their own branches):**
- **"Rework tool palette hierarchy and look"** is waiting for Graham to review the new My tools icon and the command palette design. Its last pushed state (f1ec91d) is already in 3935ch. Anything after that is not.
- **"Change clefs on grand staff"** is waiting for Graham's answer about the grand staff clefs. Its last pushed state (e013893) is already in 3935ch. Anything after that is not.

Check those two branches for newer commits before treating their features as done.

### 1.4 Building and installing on Graham's Mac ("do the thing")

His Mac is a **Mac mini M1 (Apple Silicon)** running macOS and **Bitwig 6.2 Beta 2** (Dec 13), with a **German Magic Keyboard** layout.

**Build only in `~/Developer/speedy-entry`, never in `~/Documents`.** `~/Documents` syncs to iCloud Drive, which created " 2" duplicate files in the build and broke the installed plugin. After every install, check that the bundles contain no " 2" duplicates.

"Do the thing" means: build, run core_tests, replace the .clap and .vst3, ad-hoc codesign, remove the quarantine flag, and check for duplicates. In this project it ran through a Remote Control session on his Mac (folder `~/Documents`, building in `~/Developer`). That session also keeps a running brief at `~/Documents/speedy-entry-brief.md` and records each install there.

cmake isn't on the PATH there: use `~/Documents/tools/cmake-4.5.1-macos-universal/CMake.app/Contents/bin/cmake`. `gh` isn't installed.

```sh
cd ~/Developer/speedy-entry
git status                                       # commit or ask before the checkout below: it must be clean
git fetch origin
git checkout -B claude/project-thread-irbo3j origin/claude/project-thread-irbo3j
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build --config Release --parallel 4 \
      --target core_tests StaffPaper_CLAP StaffPaper_VST3 StaffPaper_Standalone
./build/core_tests                               # must print "all core tests passed"

ART=build/StaffPaper_artefacts/Release
KEEP=~/Developer/replaced-plugins-$(date +%F)/$(date +%H%M%S); mkdir -p "$KEEP"
mv ~/Library/Audio/Plug-Ins/CLAP/*Piano\ Roll*.clap "$KEEP"/ 2>/dev/null
mv ~/Library/Audio/Plug-Ins/VST3/*Piano\ Roll*.vst3 "$KEEP"/ 2>/dev/null
cp -R "$ART"/CLAP/*.clap ~/Library/Audio/Plug-Ins/CLAP/
cp -R "$ART"/VST3/*.vst3 ~/Library/Audio/Plug-Ins/VST3/
codesign --force --deep --sign - ~/Library/Audio/Plug-Ins/CLAP/*Piano\ Roll*.clap ~/Library/Audio/Plug-Ins/VST3/*Piano\ Roll*.vst3
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/CLAP/*.clap ~/Library/Audio/Plug-Ins/VST3/*.vst3
find ~/Library/Audio/Plug-Ins -name "* 2*"       # must print nothing
```

Graham then restarts Bitwig or rescans plugins. Tell him which commit is installed and what to try.

**Checking without a Mac (Linux):**
- Build and test: `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build --target core_tests StaffPaper_Standalone && ./build/core_tests`.
- Two-window tests: run two standalones under Xvfb, each with its own `HOME` and `STAFFPAPER_TRACK=Piano` or `Bass`, and with `FKYPR_FAKE_AUDIO=1`, which drives the audio from a timer. Use `xdotool` to click and `import` to screenshot. They find each other through shared memory, as in Bitwig.
- Transport and loop tests: write a small console app (`juce_add_console_app`) that links the plugin sources and calls `processBlock` with a fake `AudioPlayHead`. Add it to CMake only temporarily and don't commit it.
- CI (`.github/workflows/build.yml`) builds ad-hoc-signed Apple Silicon bundles and Linux core tests with notation renders.
- clang gotcha: a string like `"\x92"` followed by a hex digit is rejected, so split the string.

### 1.5 Code map

| Path | What it holds |
| --- | --- |
| `core/` | The notation model, with no JUCE. `Score` (measures, notes, layers, marks, octave lines, **loop bracket**), `Editor` (all entry and editing commands, cursor, selection), `KeyMap` (key bindings, command traits), `Layout`, `Playback` (articulations, `playbackOrder`, `loopRange`), `Project` (clips, play modes, Go to passes, links, settings, **follow track**, file format), `MusicXml`/`MusicXmlImport`, `MidiImport`. Unit tests are in `tests/core_tests.cpp`. |
| `plugin/PluginProcessor.*` | The audio and MIDI side: own transport and clock, sync, clip launching (Loop / Once / Next, passes, links), loop bracket playback, following a leader track, settings from other windows, MIDI out, saving state. |
| `plugin/PluginEditor.*` | The window: top bar, tools, palettes, settings panel, dialogs, staff name menu, editing another track's clip (`remote`), and settings of the track shown (`settingsOf`/`changeSettings`). |
| `plugin/StaffView.*` | Drawing the staves (and other tracks' staves) and handling the mouse, playheads and loop brackets. |
| `plugin/ClipView.*` | The clip launcher strip (own track's or another track's clips). |
| `plugin/TrackStrip.h` | The numbered track buttons above the clips. |
| `plugin/ClipBus.*` | POSIX shared memory (`/fkypr.clipbus.5`) through which all instances, CLAP and VST3 and across processes, share status, project text, seeks, mail (clip edits, clip lists, settings) and auditions. |
| `plugin/HouseLook.*`, `Widgets.*`, `NumberedColours.h`, `Glyphs.*` | The look (his house style), widgets and icons, the 19 numbered colours, Bravura glyphs. |
| `tools/RenderCheck.cpp` | Renders sample scores to PNG. |

**Format numbers (raise them when saved data changes, and keep reading older versions):** project format **10** (playhead and loop bracket colours, custom loops; installed), score format **11** (loop button, bracket modes, custom loops; installed). Older ones still read. The shared-memory name is `/fkypr.clipbus.5`. Raise its number whenever the shared layout changes.

**How other windows reach a track** (ClipBus seek codes and mail):
- Seek codes: kToggleAlone -4, kStopClips -5, kCancelCue -6, kBackToSong -7, kSetColour -200-n, kSetSelection -300-n, kSetPlayheadColour -500-n, kSetLoopColour -600-n, kSetSync -400 (minus 1 means synced), and kLaunchMail -1000-(id*4 + start + 2*withLinks).
- Mail codes: clip edits (clip index ≥ 0), kNewClipMail -2, kClipsMail -3 (the whole clip list), kSettingsMail -4 (tempo, start mode, meter follow, hear buttons, MIDI through, song clip offset, follow track).

Cleanup still open: split the editor constructor, `resized()` and `drawEntry`, and replace the hard-coded layout pixels.

### 1.6 Legal guardrail (important)

Never use Finale's name, branding, wording, artwork, fonts or code anywhere visible in the product. Reproduce the workflow from public knowledge only. The tool is called **Entry**, not "Speedy". Button pictures are original drawings, never copied artwork. For an exact shortcut check, Finale's keymap is on his Mac at `/Applications/Finale.app/Contents/Resources/defaults.speedyentrykeymap.plist`. Read it for reference only and never ship it.

---

## Part 2: The brief

### 2.1 What it is

A CLAP/VST3 note-effect plugin for Bitwig. You write music on a staff with Finale-style keyboard entry (arrow keys for pitch, number keys for durations). The plugin plays it as MIDI into Graham's own instruments on the same track, in time with Bitwig or on its own clock. Each track with the plugin is one instance. All instances see each other as one full score, and any window can work on any track. It is built for **Bitwig only**: other hosts may run it, but anything that only works in Bitwig must be hidden there (`juce::PluginHostType`).

Name: **"F--k you, Piano Roll!"**

### 2.2 How Graham works

- He enters pitches with **arrow keys and number keys only**, no MIDI keyboard. He used Finale's **default** keys and never customised them, so the defaults must match exactly (Mac, Finale 27). The German keyboard affects `+ = * /` and Shift+digit.
- Muscle memory is the acceptance test.
- His taste in playback is Classical-era practice ("how Mozart would use them") for slurs, staccato, accents and tenuto, with adjustable settings.
- His goal for the full score: "it should feel like one program instead of a bunch of them chained together". Every control should work on whichever track is selected, from any window.

### 2.3 What it does today

Everything below is installed. The newest additions are in Part 0.

| Area | What's in |
| --- | --- |
| Tools | Three tools: **Entry**, **Selection**, and **My tools** (a wrench). Each has its own palette row. Palettes include notes (durations with a rest switch, dot, ties, tuplets, graces), accidentals, articulations, lines, dynamics, stems & beams, staff (clef, key, grand staff) and measure (including Delete measure). Graham's picks from the button picker are in the basics. |
| Entry | Mac default Finale-style keys: 1-8 durations, arrows for pitch, `.` dot, `+`/`-` half steps, `9` respell, `*` accidental, `=`/`T` tie, Option+number tuplets, Option+Shift+number rests, Enter chord note, `;` grace, `` ` `` slashed grace, `/` beams, `L` stem, `[` `]` measures, Esc leaves or enters the entry frame, Shift+I insert. Four layers. The commands list is Cmd+K, and the key map is an editable text file. |
| Staves | Any clef including octave clefs, single or grand staff (each staff's clef can be changed; turning the grand staff off and on again restores both staves), clef changes anywhere, notes crossing staves, a note spacing setting. |
| Measures | Too-full box, adding measures past the end, compound and additive meters (the time signature box shows a live preview), key changes, Delete measure, and three ways to split a clip. |
| Marks | Slurs, ties, staccato, tenuto, accent, dynamics, octave lines, and clef, key and time changes. Click to pick one, drag its handles, and press Delete to remove it. |
| Selecting | Drag (snaps to the grid), Shift+arrows (extend by the grid step, or a measure on the measure grid), Cmd+A, copy, cut and paste, also between clips. |
| Playback | Classical-style articulations (adjustable), dynamics set the starting velocity, a velocity lane with draw, line and curve tools, and hearing notes on entry and on move. |
| Clips | A Bitwig-style launcher. Each clip's ▶ starts it (quantized), and pressing it again stops it. A click shows a clip, and a second click cues it. Play modes are **Loop / Once / Next** (song mode). **Go to with passes** sends each pass to a clip, the next clip, or Stop. **Links** start clips on other tracks together. Clips can also be renamed, reordered by hold-drag, moved or copied to another track, dragged out as MIDI (repeats and Next routes unrolled), and given a song clip. |
| Full score | Every instance shows all tracks' staves. Clicking a staff (or a track button) edits that track from this window, with its clip strip, clip buttons, Split, colour, sync, tempo, settings, hear buttons, import/export and next/previous clip. Notes typed on another track sound on that track's instrument. |
| Transport | **All play / All stop** for all instances. The first start anywhere is instant and starts the clock, and later starts wait for the next quantize step. All play starts each track from its playhead. Each track has its own sync (Bitwig's transport and tempo, or its own), settable from any window. Meter follow is separate. Playheads can be dragged, and a click on one starts or stops that track alone. The default quantize is a measure. |
| Follow track | In the staff name menu, "Follow track (tempo, play and stop)": a track takes a leader track's tempo and starts and stops with it, apart from Bitwig, while its meter stays its own. Leaders can form chains, and the menu prevents circles. |
| Loop brackets | Any number per clip, side by side (they may touch, never overlap). The loop button hides them all (none plays) and shows them again as they were; a clip without any gets one over the selection, else 4 measures from the insertion bar. A drag in the free room beside a bracket draws another. A click on a bracket switches it on or off (off = outline, keeps its place); drag the ends to stretch, the middle to move (snaps to the grid; the free grid goes anywhere). The small x above its end deletes it. The small button above its start cycles Loop, Loop backwards, Loop ping-pong, Once, Next, Custom; a right-click gives the menu. Passes: until switched off, 1 to 10, or Custom… for any number up to 9999. Custom loop: direction, passes and what happens after them, with the passes in parentheses on the button. Ping-pong counts each direction as a pass. All of it is live while playing. Names and keys show in the hint line, and the commands are in the Commands window (keys in Part 0). MIDI drag-out writes them out. |
| Clip direction | The play mode button on the clip's tile cycles Loop, Loop backwards, Loop ping-pong, Once, Next, Custom (one button, Graham, Dec 12: no separate direction button); also in the clip menu, and staff name menu > Whole clip plays. A bracket that is on overrides the clip's way inside it; past it, or switched off, the clip's way counts. A change while playing goes on from the same place in the music. |
| Import/Export | MusicXML (.musicxml/.xml/.mxl) and MIDI in; a file with several parts gives one clip per part (into the track shown). MusicXML, .mxl and MIDI out (the clip shown). |
| Colours | 19 numbered colours per track, settable from any window. The selection colour is the track's number + 12, the playhead's the track's + 12, and the loop bracket's the track's - 6. Light and dark modes. |

### 2.4 Graham's rules and preferences (already decided)

**Look and layout**
- House style from his **vii°/V** app: the Apple system font (SF Pro); body 15 px, small labels 10-11 px at weight 650-700, tabular figures. Dark palette: page #171916, panel #20231F, soft #2A2D28, lines #41443D, ink #F2F0E9, muted #A4A69C. 1 px borders, 10-14 px corners, controls 36-40 px tall. Light and dark modes.
- Colours come from his **AUv3:2** app: 19 numbered colours, colour 1 = #B9EE73. Pickers are a circular strip of numbered swatches. Name colours by number ("Colour 7"), never by name.
- Use the space well and keep margins even. No wasted empty bands and no divider lines.
- Every command has a button, and each command sits in exactly one palette. Buttons are small pictures, never word icons. No pop-up tooltips: a hint line at the bottom left shows the button's name and shortcut.
- Wording: "Delete", "time signature", "insertion bar", "measure". Use one wording throughout.

**Colours**
- A new instance takes the newest one's number + 3, else the next free one. No two instances ever share a colour. Bitwig's own track colour is ignored.
- Selection is shown by colour only. Beams are coloured per note "like a flag".

**Entry and editing**
- The grid runs from free through 128th up to double whole, plus measure. Free is the classic Finale cursor. Any other grid gives a Dorico-style insertion bar that steps by the grid.
- Too-full box: 1 tie into the next measure, 2 push to the end of the clip, 3 type a time signature, Esc to cancel. Leaving a measure fills it with rests.
- Delete box: 1 turn into rests, 2 close the gap in the measure, 3 close the gap in the whole clip, Esc to cancel.
- Shift+Up/Down moves through this track's staves and on into the next visible track's.
- The accidentals palette has only Enharmonic, ♯, ♭, 𝄪, 𝄫 and ♮. Enharmonic never gives triple accidentals.
- Octave lines change only the written position. They are added automatically past 3 ledger lines, and a deleted one isn't re-added.
- Keys: the unsynced scale menu has the seven church modes only. Key sync is disabled because Bitwig doesn't pass its key to plugins.

**Dynamics and velocity**
- Dynamics set only the starting velocity. A velocity drawn in the lane beats a written dynamic. Velocities are copied note by note.

**Clips, score and transport (Dec 8-11 decisions)**
- The top transport is **All play / All stop** only. Rewind, Loop clip and the strip's own stop button were removed. Each clip has its own play/stop.
- A clip's ▶ works without All play. Quantization only applies when something else (another track or Bitwig) is playing. The first play anywhere is instant.
- The layout stays a single clip row that follows the track being edited.
- Any track's clips, colour, sync and settings can be changed from any window.
- Meter sync: a clip that **has music keeps its own time signature**, and only empty clips take Bitwig's. The hint line says so. Graham was offered "rewrite into the new meter" or "ask each time" as alternatives, and he hasn't asked for either.
- Follow track syncs timing, not meter.
- The track, playhead and loop bracket colours have pickers at the top of the settings. The loop bracket defaults to the colour 6 numbers to the left of the track's colour.
- New shortcuts must be free in the plugin, in Finale's defaults and in Bitwig's (see Part 0 for how to check).

### 2.5 Known limits

- The plugin can't see Bitwig's own clips. Its clips live inside the plugin.
- A plugin can't open or close another plugin's window in Bitwig, so editing another track happens in whichever window is open.
- Bitwig doesn't pass its key to plugins, so Key sync is disabled.
- A synced track's playhead can't move Bitwig's playhead. The loop bracket doesn't apply to the song clip on Bitwig's timeline, which follows Bitwig.
- Following works between tracks on the same computer (shared memory). A follower lags its leader by at most a block when started alone, and is caught up from the leader's start time.
- **Bluetooth gotcha:** with Bluetooth headphones as the audio input, macOS drops to 24 kHz and Bitwig keeps reloading plugins. The fix is Bitwig Settings > Audio > Input = None.
- Track colour and name arrive only when Bitwig sends them.

### 2.6 Open work and questions

- **No feedback from Graham yet:** the loop bracket and clip modes, custom loops, passes window, colour pickers, hint line texts and bracket keys. The tests pass, but Claude can't check inside Bitwig.
- Old bug, seen but not fixed: the stop button keeps the track's colour after the track is deselected.
- The two pending threads in 1.3: the My tools icon and command palette review, and the grand staff clef question.
- Unanswered older questions: strip symbols in release builds ("encrypt")? Push or Overwrite as the default for a too-full measure in Dorico mode?
- Ideas not started: hairpins, picking a single note of a chord, selection filters, deleting the opening clef or signatures, diagonal hatching on other tracks' staves, and whether the 3-ledger-line octave point should be a setting.
- **Not wanted:** MIDI-mappable looper or transport controls, and the button highlight/swipe/record/trash/undo-flash ideas. Those were pasted from other projects by mistake.
- Some day: a public installer (signed and notarised). Windows only after the Mac build is fully proven.
- Code cleanup as listed in 1.5.

---

## Part 3: Other files

- `README.md` in the repo lists every key and feature and is kept up to date with each change.
- `docs/INSTALL-mac.txt` is the short manual install, and `docs/examples/` has test files such as a two-part MusicXML file.
- `docs/modification-bracket-ideas.md` holds the research and ideas for the modification bracket (Dec 12).
- `docs/clip-launcher-spec.md` describes the clip launcher (layout, play modes, Go to passes, links, SONG box, All play / All stop, loop bracket, colours, and how the code is built) so it can be rebuilt in Graham's iPad AUv3 piano roll app. It was written from c27370f, before the loop bracket play modes.
- On Graham's Mac: `~/Documents/speedy-entry-brief.md` is the running brief with every install, and `~/Developer/replaced-plugins-*` holds the old builds.
- Older handovers (Dec 1 and Dec 8, with the colour palette spec `auv3-2-palette.md` and screenshots) were uploaded to this project. Where they differ from this file, this file is current.
