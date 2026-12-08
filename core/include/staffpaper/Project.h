// Staff Paper — a project: clips (each a score) plus launcher settings,
// and saving/loading as text.
#pragma once

#include "staffpaper/Score.h"

#include <string>
#include <vector>

namespace staffpaper
{

// When a launched clip starts: the same steps as the selection grid (Free = at once,
// 128th ... double whole note, a measure), or when the playing clip reaches its end.
enum class LaunchQuantize
{
    Free,
    N128, N64, N32, N16, N8, Quarter, Half, Whole, DoubleWhole,
    Measure,
    Clip,
    Count
};
const char* launchQuantizeName (LaunchQuantize);

struct Clip
{
    std::string name = "Clip";
    uint32_t colour = 0; // 0 = the track's colour
    bool loop = true;
    Score score;
};

struct Project
{
    std::vector<Clip> clips;
    int selectedClip = 0;    // the clip shown in the staff view
    int songClip = 0;        // the clip that follows Bitwig's timeline when nothing is launched (-1 = none)
    LaunchQuantize quantize = LaunchQuantize::Measure;
    bool followHostTempo = true;
    bool followHostMeter = true;
    bool cueOnly = false;    // synced: Bitwig's Play starts only cued (launched) clips, not the song clip
    double offsetBars = 0;   // song clip: where bar 1 of the score sits in Bitwig (in bars)
    bool midiThru = false;   // pass incoming MIDI to the instrument
    bool audition = true;    // play each note once as it is entered
    bool auditionMove = false; // play the pitch at the insertion bar as it moves up or down
    int colourNumber = 0;               // this track's numbered colour (1..19), 0 = not chosen yet
    int selectNumber = 0;               // the selection's numbered colour, 0 = the track's colour

    static Project makeDefault();
    Clip& current() { return clips[(size_t) selectedClip]; }

    std::string toText() const;
    static bool fromText (const std::string& text, Project& out, std::string* error = nullptr);
};

// Plain-text score encoding (also used to copy a clip).
std::string scoreToText (const Score&);
bool scoreFromText (const std::string&, Score& out, std::string* error = nullptr);

} // namespace staffpaper
