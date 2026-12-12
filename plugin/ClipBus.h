// The clip board: every instance of the plug-in on this computer finds the
// others through one small block of shared memory. Each instance has a slot
// where it posts its track name, colour, playhead and its project (compressed);
// anyone can read the others' slots, and drop an edited clip into another
// instance's mailbox for it to take in.
//
// Shared memory works when Bitwig runs every plug-in in its own process and
// between the CLAP and VST3 builds. Only the message thread touches it, a few
// times a second; the audio thread never does.
#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <string>
#include <vector>

class ClipBus
{
public:
    ClipBus();
    ~ClipBus();

    // Who this instance is: a lasting id (kept in the plug-in's state) and its
    // place in the score (lower = higher up; the time the instance was made).
    void setIdentity (uint64_t uid, int64_t rank);
    uint64_t uid() const { return myUid; }
    bool shared() const { return isShared; } // false: only instances in this process see each other

    // Another live instance already uses this id (a duplicated track): pick a new one.
    bool uidTakenByOther (uint64_t uid) const;

    struct Status
    {
        juce::String trackName;
        uint32_t colour = 0;
        int playClip = -1;     // the clip that is sounding (or -1)
        double playTick = -1;  // performance position in it (-1 = not playing)
        double playTickStopped = -1; // own transport, stopped: where the playhead waits (-1 = none)
        bool synced = true;    // the tempo follows Bitwig
        // the own transports of all unsynced instances start and stop together: the newest command wins
        uint32_t transportGen = 0;
        bool transportPlaying = false;
        int launchedClip = -1;  // its launcher: the playing clip (-1 none, -2 stopped)
        int queuedClip = -2;    // the cued clip (-2 none)
        bool running = false;   // playing: Bitwig's transport (synced) or its own
        double clockOriginMs = -1; // its own transport running: when its clock started (ClipBus::clockMs), else -1
        double allPlayAtMs = -1;   // the newest All play: when every track starts (-1: at the next measure of what plays)
        double ownTempo = 120;     // its own BPM (the tempo while not synced)
        double bpm = 120;          // the tempo it plays at now (Bitwig's, a leader's, or its own)
        double runStartMs = -1;    // playing: when it started (ClipBus::clockMs), else -1
    };
    // The time every instance on this computer agrees on (ms, also across processes).
    static double clockMs() { return juce::Time::getMillisecondCounterHiRes(); }
    void publishStatus (const Status&);          // also the heartbeat; call a few times a second
    void publishProject (const std::string& text);

    struct Peer
    {
        uint64_t uid = 0;
        int64_t rank = 0;
        Status status;
        uint32_t gen = 0; // changes whenever the project text does
    };
    std::vector<Peer> peers() const; // the other live instances
    bool readProject (uint64_t uid, uint32_t& gen, std::string& text) const;

    // The place in the score: anyone may move anyone.
    void setRank (uint64_t uid, int64_t rank);
    int64_t sharedRank() const; // this instance's rank as it is on the board now

    // Move another instance's own playhead (a performance tick in the clip it is showing); anyone may.
    void requestSeek (uint64_t toUid, double tick);
    bool takeSeek (double& tick); // a request for this instance since the last call
    // Start or stop another instance's own transport on its own (the others keep going); travels as a seek.
    static constexpr double kToggleAlone = -4.0;
    static constexpr double kStopClips = -5.0;  // stop its launched clip (with its launch quantize)
    static constexpr double kCancelCue = -6.0;  // take back its cued clip
    static constexpr double kBackToSong = -7.0; // back to its song clip
    // its numbered colour (kSetColour - n, n = 1..19) and selection colour (kSetSelection - n, 0 = from the track's)
    static constexpr double kSetColour = -200.0;
    static constexpr double kSetSelection = -300.0;
    // its playhead's and loop brackets' colour (minus n, 0 = from the track's)
    static constexpr double kSetPlayheadColour = -500.0;
    static constexpr double kSetLoopColour = -600.0;
    static constexpr double kSetSync = -400.0; // kSetSync - 1: follow Bitwig's transport and tempo; kSetSync: its own

    // Notes to sound once on another track (typed on its staff here).
    void requestAudition (uint64_t toUid, const std::vector<int>& notes, int channel);
    bool takeAudition (std::vector<int>& notes, int& channel);

    // Edits for another instance's clip (clip >= 0), or the special mails below. False when its mailbox is still full.
    bool sendEdit (uint64_t toUid, int clip, const std::string& scoreText);
    // An edit someone sent us. Call finishEdit() once it is applied and published.
    bool peekEdit (int& clip, std::string& scoreText) const;
    void finishEdit();

    static int64_t nowMs();

private:
    uint32_t lastSeekGen = 0;
    uint32_t lastAuditionGen = 0;
    struct Board;
    struct Slot;
    Board* board = nullptr;
    bool isShared = false;
    size_t mappedSize = 0;
    int slotIndex = -1;
    uint64_t myUid = 0;
    int64_t myRank = 0;
    uint32_t myGen = 0;

    Slot* mine() const;
    const Slot* find (uint64_t uid) const;
    void claim();

    JUCE_DECLARE_NON_COPYABLE (ClipBus)
};
