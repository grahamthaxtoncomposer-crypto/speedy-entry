// Staff Paper — turning the score into timed MIDI notes, and playing them in
// step with the host transport.
#pragma once

#include "staffpaper/Score.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace staffpaper
{

struct NoteEvent
{
    Tick start = 0;
    Tick length = 0;  // how long it sounds
    Tick written = 0; // its written length (where the next note would start): playing backwards turns on this
    uint8_t note = 60;
    uint8_t velocity = 80;
    uint8_t channel = 1; // 1..16
};

struct Sequence
{
    std::vector<NoteEvent> events; // sorted by start
    Tick length = 0;               // total length in ticks (unrolled repeats)
};

// Measure indices in performance order (repeats and endings unrolled).
std::vector<int> playbackOrder (const Score& s);

// The velocity every entry plays at, indexed [staff][measure][layer][entry]
// (rests get 0). Dynamics set fixed levels from where they are written; accents,
// staccato and slurs adjust them; a hand-set velocity (Entry::velocity) wins.
using VelocityTable = std::vector<std::vector<std::array<std::vector<int>, kLayers>>>;
VelocityTable computeVelocities (const Score& s);

// Flatten the score into notes: ties merged, articulations and slurs applied.
Sequence buildSequence (const Score& s);

// Measures from..to in performance ticks [start, end): from the first time measure `from` plays to the end
// of measure `to` after that (repeats unrolled). fromTick: it starts that far into `from`; toTick: it ends that
// far into `to` (0 = at its end). False when empty.
bool measureRange (const Score& s, int from, int to, Tick& start, Tick& end, Tick fromTick = 0, Tick toTick = 0);

// The loop brackets that are on, in performance ticks, in order.
struct LoopSpan
{
    Tick start = 0, end = 0;
    int passes = 0; // 0 = until switched off
    PlayDirection direction = PlayDirection::Forward;
    int index = 0;  // which of the score's brackets
};
std::vector<LoopSpan> loopSpans (const Score& s);

// The notes of [from, to) back to front, from tick 0 (length to - from): a note written at t for d ticks
// starts at to - t - d. Notes that start before `from` are left out.
Sequence reverseSequence (const Sequence& seq, Tick from, Tick to);

// What playing the clip plays, its direction applied: Forward as written, Backwards the whole clip back to
// front, PingPong forwards and then backwards (twice as long).
Sequence playSequence (const Score& s);

// The brackets that are on, placed on what playSequence plays (so a clip that goes backwards meets them from
// their ends, and a ping-pong clip meets each twice). `direction` is seen from there: Forward = the way the clip
// is going at that point, Backwards = against it, PingPong = with it first, then against it, and so on. So a
// bracket always plays its own direction in the written music, whichever way the clip goes.
struct PlayBracket
{
    Tick start = 0, end = 0;
    int passes = 0; // 0 = until switched off
    PlayDirection direction = PlayDirection::Forward;
    Sequence against; // its notes the other way round, from tick 0 (empty when direction is Forward)
    // after its passes: where playing goes each time it is done (the last entry holds): a tick in what the clip
    // plays, kOn (on past it) or kStop (the clip stops). Empty = on past it.
    static constexpr Tick kOn = -1, kStop = -2;
    std::vector<Tick> goTo;
    uint32_t id = 0;
};
std::vector<PlayBracket> playBrackets (const Score& s);

// The clip played once through with its loop brackets written out (a bracket "until switched off" goes
// round once; brackets that go to each other for ever are written once round) and its direction applied: what a
// MIDI file of the clip holds.
Sequence performedSequence (const Score& s);

// Real-time scheduler: no allocation after construction.
class Scheduler
{
public:
    Scheduler();

    struct Block
    {
        bool playing = false;
        double beat = 0;           // host position at the first sample, in quarter notes
        double beatsPerSample = 0; // tempo / 60 / sampleRate
        int numSamples = 0;
        bool loopActive = false;
        double loopStart = 0, loopEnd = 0;
        double offsetBeats = 0;    // host beat where the score's tick 0 sits
        bool loopSequence = false; // clip mode: the sequence repeats every `sequenceLoopBeats`
        double sequenceLoopBeats = 0;
    };

    // out(sampleOffset, noteOn, channel 1..16, note, velocity)
    using Out = std::function<void (int, bool, int, int, int)>;

    void process (const Sequence* seq, const Block& b, const Out& out);
    void allNotesOff (int sampleOffset, const Out& out);
    void reset() { wasPlaying = false; count = 0; }

private:
    struct Sounding
    {
        uint8_t note, channel;
        double offBeat; // host beats
    };
    static constexpr int kMaxSounding = 512;
    Sounding sounding[kMaxSounding];
    int count = 0;
    bool wasPlaying = false;
    double expectedBeat = 0;

    void segment (const Sequence* seq, const Block& b, double start, double end, int sampleBase, const Out& out);
};

} // namespace staffpaper
