// Turning played or recorded MIDI notes into a score: quantized to a grid,
// split into measures with ties, chords grouped, overlapping lines put in
// separate layers, and a grand staff when the notes need both clefs. Notes
// held for at least half the time to the next note are written up to it.
#pragma once

#include "staffpaper/Score.h"

#include <utility>
#include <vector>

namespace staffpaper
{

struct ImportNote
{
    Tick start = 0;  // in PPQ ticks from the start of the file
    Tick length = 0;
    int midi = 60;
    int velocity = 80;
};

struct ImportMeter
{
    Tick at = 0;     // where the meter starts (file ticks, PPQ)
    TimeSig sig;
};

struct ImportOptions
{
    Tick grid = PPQ / 4;                // smallest step notes snap to (a 16th)
    std::vector<ImportMeter> meters;    // empty = 4/4
    int keyFifths = 0;
    bool keepVelocities = true;         // each note keeps its own velocity (shown in the velocity lane)
};

// High or low notes get octave lines when the score is drawn, like any others.
Score scoreFromMidiNotes (std::vector<ImportNote> notes, const ImportOptions& options = {});

// Written values {value, dots} for `len` ticks starting `rel` into a measure of
// this meter, split so the beats show (used for notes and for filling rests).
std::vector<std::pair<int, int>> beatValues (Tick rel, Tick len, const TimeSig& meter);

} // namespace staffpaper
