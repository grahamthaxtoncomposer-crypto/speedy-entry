# Modification bracket: ideas

Dec 12, 2026. Nothing here is built yet. The original is a Claude Doc in Graham's account: https://claude.ai/artifact/VbFF4xYh8caRZnfMLCYF2J

## The idea

A second kind of bracket develops the music under it instead of looping it. You click through developments (rotate, retrograde, mirror and so on), hear and see each one, and the written notes stay untouched until you press **Set**.

**Suggested first version:** four developments (Rotate, Retrograde, Mirror, Retrograde mirror), a switch for what they act on (notes, rhythm or both), and Set. Everything else in this document can be added later without changing how the bracket works.

## How the bracket works

It handles like the loop bracket: drag the ends, move the middle, follow the grid, click to switch it on or off.

- **Colour:** the track's number + 6. The loop bracket is the track's number − 6, so the two always differ.
- **Cycle button:** a small picture above the bracket shows the current development. A click goes to the next one, and a right-click lists them all with their settings.
- **On the staff:** the developed notes are drawn in the bracket's colour, with the original notes faint behind them.
- **Off:** you hear and see the original, so switching it on and off compares the two.
- **Set:** writes the developed notes into the score as one undo step. The bracket then returns to Original with the new notes as its material, so you can develop those further.
- **Set to a new clip:** does the same in a copy, and the original clip stays as it was.

### Three options that multiply the results

- **Acts on:** notes, rhythm, both, or dynamics. Rotating only the rhythm is a different development from rotating only the notes.
- **In key or chromatic:** in key, a mirror stays in the clip's scale. Chromatic keeps the exact intervals.
- **Next on every pass:** with a loop bracket over the same music, each pass plays the next development. A four-note rotation comes back to the original after four passes.

## The developments

Every example starts from the same four notes: **C D E G**.

### Order: same notes, new sequence

| Development | What it does | C D E G becomes | Known from |
| --- | --- | --- | --- |
| Rotate | The first note goes to the end; each click rotates one more | D E G C | [Berg, Lyric Suite](<https://en.wikipedia.org/wiki/Permutation_(music)>) |
| Retrograde | Back to front | G E D C | [Twelve-tone technique](https://en.wikipedia.org/wiki/Twelve-tone_technique) |
| Middle outwards | Reads from the middle to the edges; repeated, it returns after 3 steps | E D G C | [Messiaen's symmetrical permutations](https://ar5iv.labs.arxiv.org/html/1407.5757) |
| Bell changes | Neighbours swap places, a new pattern each pass; returns after 8 | D C G E | [Change ringing](https://en.wikipedia.org/wiki/Change_ringing) |
| Shuffle | Random order; each click is a new one | any order | [Ableton Live's Recombine](https://www.ableton.com/en/live-manual/12/midi-tools/) |

### Pitch: same rhythm, new notes

| Development | What it does | C D E G becomes | Known from |
| --- | --- | --- | --- |
| Mirror, in key | Up becomes down, by scale steps | C B A F | [Inversion](<https://en.wikipedia.org/wiki/Inversion_(music)>) |
| Mirror, chromatic | Up becomes down, exact intervals | C B♭ A♭ F | [Inversion](<https://en.wikipedia.org/wiki/Inversion_(music)>) |
| Retrograde mirror | Mirror, then back to front | F A B C | [Twelve-tone technique](https://en.wikipedia.org/wiki/Twelve-tone_technique) |
| Negative harmony | Mirrors around the middle of C and G; major turns minor | G F E♭ C | [Ernst Levy, Steve Coleman](https://en.wikipedia.org/wiki/Negative_harmony) |
| Stretch or squeeze | Every interval larger or smaller (here doubled) | C E G♯ D | [Bartók](<https://en.wikipedia.org/wiki/Multiplication_(music)>) |
| Multiply by 5 | Swaps semitones and fourths; keeps all 12 notes distinct | C B♭ A♭ B | [Set theory, M5](<https://en.wikipedia.org/wiki/Multiplication_(music)>) |
| Multiply by 7 | Swaps semitones and fifths | C D E C♯ | [Set theory, M7](<https://en.wikipedia.org/wiki/Multiplication_(music)>) |
| Rotate and return | Rotates, then moves it back to the first note | C D F B♭ | [Late Stravinsky, after Krenek](https://en.wikipedia.org/wiki/A_Sermon,_a_Narrative_and_a_Prayer) |

### Rhythm: same notes, new timing

| Development | What it does | Example | Known from |
| --- | --- | --- | --- |
| Rotate or reverse rhythm | The durations move and the notes stay | ♩ ♪ ♪ 𝅗𝅥 becomes ♪ ♪ 𝅗𝅥 ♩ | [Live's Recombine](https://www.ableton.com/en/live-manual/12/midi-tools/) |
| Twice as fast, twice as slow | Halves the values and plays it twice, or doubles them | ♩ becomes ♪, or 𝅗𝅥 | [Diminution and augmentation](https://en.wikipedia.org/wiki/Diminution) |
| Isorhythm | A rhythm and a melody of different lengths cycle against each other | 4 notes over 3 durations meet again after 12 notes | [Machaut](https://en.wikipedia.org/wiki/Isorhythm) |
| Spread evenly | Places the notes as evenly as possible over the steps | 3 notes over 8 steps: 3 + 3 + 2 | [Euclidean rhythm](https://en.wikipedia.org/wiki/Euclidean_rhythm) |
| Phase | Each pass shifts a little further against the other tracks | one 16th later per pass | [Phase music](https://en.wikipedia.org/wiki/Phase_music) |

### Harmony: chords and added voices

| Development | What it does | Example | Known from |
| --- | --- | --- | --- |
| P, L, R | Moves one note of a triad by a step to reach a neighbouring chord | C major becomes C minor, E minor or A minor | [Neo-Riemannian theory](https://en.wikipedia.org/wiki/Neo-Riemannian_theory) |
| Chord × chord | Builds one chord on every note of another | C–G × C–E gives C E G B | [Boulez's chord multiplication](https://tanders.github.io/tot/reference/sources/pitch.html) |
| Bell voice | Adds the nearest lower note of the tonic triad to each melody note | under C D E G: G C C E | [Pärt's tintinnabuli](https://en.wikipedia.org/wiki/Tintinnabuli) |
| Verticalise | Turns a line into a chord, or a chord into a line | C D E G as one chord | Set theory |
| Complement | Uses only the scale notes you didn't use | F A B | Set theory |

Set theory also gives a useful readout: the bracket could name its material, such as **(0247)** for C D E G, and show which developments leave it unchanged.

## Suggested order of building

1. **The bracket itself:** its colour, cycle button, faint originals and Set, with Rotate, Retrograde, Mirror and Retrograde mirror on notes, rhythm or both.
2. **Next on every pass**, plus Middle outwards, Bell changes and Shuffle. These suit loops best.
3. **Pitch colours:** negative harmony, stretch, multiply by 5 and 7, rotate and return.
4. **Rhythm:** twice as fast or slow, isorhythm, spread evenly, phase.
5. **Harmony:** P, L, R, bell voice, chord × chord, complement.

### Proposed rules

- The music under the bracket keeps its total length, so nothing after it moves.
- A chord counts as one event and moves as a whole.
- Articulations and dynamics travel with their note.
- A tuplet stays together as one group.
- A note that is only partly under the bracket is left alone.

### Open questions

- [ ] Should rests rotate along with the notes, or stay where they are?
- [ ] Should the mirror turn around the first note, the middle of the range, or a note you choose?
- [ ] Should two developments stack in one bracket, such as Rotate and then Mirror?
- [ ] Which developments belong in the click cycle, and which only in the right-click list?

## Sources

The links in the tables lead to the pages used for each technique. The C D E G examples were worked out for this document. The closest existing tool found is [Ableton Live 12's Recombine](https://www.ableton.com/en/live-manual/12/midi-tools/), which shuffles, mirrors and rotates position, pitch, duration or velocity separately. Live's version replaces the notes in the clip, and the bracket would keep the originals until Set.
