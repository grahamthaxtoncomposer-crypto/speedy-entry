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

// What a clip does when it gets to its end: starts again, stops, or goes on to another clip
// (the next one in the list, or the one picked in "Go to"), which chains clips into a song.
enum class PlayMode
{
    Once,
    Loop,
    Next,
    Custom, // the clip's own `custom` loop: its passes, then where it goes
    Count
};

// A clip in another instance that starts when this one is launched.
struct ClipLink
{
    uint64_t track = 0; // the other instance's id on the clip board
    uint32_t clip = 0;  // that clip's id
};

struct Clip
{
    std::string name = "Clip";
    uint32_t colour = 0; // 0 = the track's colour
    PlayMode mode = PlayMode::Loop;
    uint32_t id = 0;     // lasting id (0 = not given yet; Project::fixIds gives one)
    // Next: where it goes each time it ends (1st pass, 2nd pass...): a clip's id, kGoNext (the next clip in
    // the list) or kGoStop (it stops); past the last pass the last one holds. Empty = the next one in the list.
    std::vector<uint32_t> goTo;
    static constexpr uint32_t kGoStop = 0;
    static constexpr uint32_t kGoNext = 0xffffffffu;
    CustomLoop custom; // (nowhere picked = the next clip in the list)
    std::vector<ClipLink> links;
    Score score;

    // it goes round until it is stopped
    bool loops() const { return mode == PlayMode::Loop || (mode == PlayMode::Custom && custom.passes == 0); }
    // how many passes it plays before its end counts (0 = it loops)
    int passes() const { return mode == PlayMode::Loop ? 0 : mode == PlayMode::Custom ? custom.passes : 1; }
    bool goesOn() const { return mode == PlayMode::Next || (mode == PlayMode::Custom && custom.passes > 0); }
    const std::vector<uint32_t>& goToList() const { return mode == PlayMode::Custom ? custom.goTo : goTo; }
    // changes its play mode and direction; a custom loop keeps its direction for the next time it is picked
    void setMode (PlayMode m, PlayDirection d = PlayDirection::Forward);
    void nextMode(); // Loop, Loop backwards, Loop ping-pong, Once, Next, Custom, and round again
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
    uint64_t followTrack = 0;           // follows that track's tempo and play / stop (its uid), 0 = none
    int selectNumber = 0;               // the selection's numbered colour, 0 = automatic (from the track's)
    int playheadNumber = 0;             // the playhead's numbered colour, 0 = automatic (from the track's)
    int loopNumber = 0;                 // the loop brackets' numbered colour, 0 = automatic (from the track's)

    static Project makeDefault();
    Clip& current() { return clips[(size_t) selectedClip]; }
    // Every clip gets a lasting id that no other clip here has (new, copied or imported clips).
    // True when one changed.
    bool fixIds();
    int indexOfId (uint32_t id) const; // -1 = none
    // The clip a Next clip goes to when it ends for the (pass + 1)th time (-1 = none: it stops).
    int nextAfter (int clip, int pass = 0) const;
    // The clips in the order they play when this one is launched: through its Next clips and Go to passes until
    // one stops (or loops: it is in once). A route that would go round for ever is written once round.
    std::vector<int> route (int start) const;

    std::string toText() const;
    static bool fromText (const std::string& text, Project& out, std::string* error = nullptr);
};

// Plain-text score encoding (also used to copy a clip).
std::string scoreToText (const Score&);
bool scoreFromText (const std::string&, Score& out, std::string* error = nullptr);

} // namespace staffpaper
