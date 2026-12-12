// Staff Paper — the audio-thread side: plays the score as MIDI in step with
// the host (or its own transport when sync is off) and runs the clip launcher.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <deque>

#include "ClipBus.h"
#include "staffpaper/KeyMap.h"
#include "staffpaper/Playback.h"
#include "staffpaper/Project.h"

#include <array>
#include <atomic>
#include <memory>
#include <set>

// the mailbox clip index for a whole new clip (not an edit of an existing one)
constexpr int kNewClipMail = -2;
// the mailbox clip index for another track's whole clip list, changed in this window
// (clips added, deleted, renamed, reordered, play modes...): the project text, of which the clips are taken
constexpr int kClipsMail = -3;
// the mailbox clip index for another track's settings, changed in this window (tempo, start mode, time signature
// follow, hear buttons, MIDI through, song clip start)
constexpr int kSettingsMail = -4;

// Music written in a clip (rests alone don't count): such a clip keeps its own time signature when the
// track follows Bitwig's, so nothing written changes behind your back.
inline bool hasWrittenNotes (const staffpaper::Score& s)
{
    for (const auto& st : s.staves)
        for (const auto& m : st.measures)
            for (const auto& layer : m.layers)
                for (const auto& e : layer)
                    if (! e.rest && ! e.notes.empty()) return true;
    return false;
}

// The settings of one track that any window can change.
struct TrackSettings
{
    double tempo = 120.0;
    bool cueOnly = false, followMeter = true, midiThru = false, audition = true, auditionMove = false;
    double offsetBars = 0;
    uint64_t follow = 0; // the track it follows (tempo and play / stop), 0 = none
    std::string toText() const;
    bool fromText (const std::string&);
};

class StaffPaperProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    StaffPaperProcessor();
    ~StaffPaperProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override { return true; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return PLUGIN_DISPLAY_NAME; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- message-thread API (editor)
    staffpaper::Project project; // edited on the message thread only
    staffpaper::KeyMap keyMap;
    juce::String keyMapProblems;
    bool darkMode = true;
    float zoom = 9.0f;
    float noteSpacing = 1.0f; // the staff view's note spacing factor
    int tool = 0;      // 0 Entry, 1 Select, 2 Staff (always in range)
    int grid = 0;      // selection grid, see StaffView::setGrid
    int overflow = 0;  // staffpaper::Editor::Overflow: what to do when a note doesn't fit (0 = ask)
    int lengthMode = 0; // staffpaper::Editor::LengthMode: a longer or moved note pushes (0) or writes over (1)
    int deleteMode = 0; // staffpaper::Editor::DeleteMode: what deleting music does (0 = ask)

    void projectChanged();     // rebuild playback after an edit
    void reloadKeyMap();
    juce::File keyMapFile() const;

    // Launch a clip with the launch quantize. start: a clip's play button, which also starts this track's own
    // transport when it is stopped (unsynced); otherwise a launch while stopped is cued and waits for playback.
    // Its linked clips in other instances start with it.
    void launchClip (int index, bool start = false, bool withLinks = true);
    void cancelCue() { launchRequest.store (-4); } // a cued clip is not launched after all
    void clipMoved (int from, int to) { clipMove.store (from * 65536 + to); } // a clip moved in the strip: what plays follows it
    void stopClips();            // queue stop
    void returnToSong();         // back to the song clip following Bitwig's timeline

    // All play and All stop act on every open instance: an unsynced one starts or stops its own transport
    // (each at its own tempo; All stop while stopped goes back to the start), a synced one launches the clip
    // it shows or stops its launched clips.
    void allPlay() { allCommand (true); }
    void allStop() { allCommand (false); }
    void ownRewind() { rewindRequest.store (true); }
    void stopOwnAlone() { startRequest.store (-3.0); ownPlaying.store (false); } // this track only (e.g. turning sync on)
    // Start this track's own transport: at once when nothing plays anywhere (its clock then starts), else at the
    // next launch-quantize step of what plays (the other tracks' clock, or Bitwig's)
    void startOwn (double atMs = -1.0) { startRequest.store (atMs >= 0 ? atMs : -1.0); }
    std::atomic<bool> meterChanged { false }; // the clips took Bitwig's time signature: the window redraws
    std::atomic<bool> syncChanged { false }; // another window turned sync on or off here: the window refreshes
    // this track alone starts or stops (the other unsynced tracks don't follow)
    void togglePlayAlone() { if (ownPlaying.load()) stopOwnAlone(); else startOwn(); }
    // Move the own playhead to a performance tick in the clip it is showing (sync off only).
    void seekTo (double tick) { seekRequest.store (std::max (0.0, tick)); }
    std::atomic<double> ownTempo { 120.0 };

    // ---- status for the UI (written by the audio thread)
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> ownPlaying { false };
    std::atomic<bool> hostRunning { false }; // Bitwig's transport plays (read also when not synced)
    std::atomic<double> hostTempo { 120.0 };
    std::atomic<int> hostNum { 4 }, hostDen { 4 };
    std::atomic<bool> hostHasMeter { false };
    std::atomic<int> playingClip { -1 }; // -1 = song clip (or nothing)
    std::atomic<int> queuedClip { -2 };  // -2 = nothing queued, -1 = stop queued
    std::atomic<double> playheadTick { -1.0 };
    std::atomic<double> playheadTickStopped { -1.0 }; // stopped: where the playhead waits
    std::atomic<int> playheadClip { -1 };
    std::atomic<bool> silent { false };   // launcher stopped

    // MIDI-keyboard entry: notes currently held on the input
    std::vector<int> heldNotes() const;

    // Play notes once, short (message thread -> audio thread).
    void audition (const std::vector<int>& notes, int channel);

    // set when the timer gave this instance a (new) numbered colour; the editor clears it after re-theming
    bool colourChanged = false;
    juce::String trackName;
    std::function<void()> onTrackInfo; // message thread
    void updateTrackProperties (const TrackProperties&) override;

    // ---- the score of all tracks (message thread)
    ClipBus bus;
    uint64_t scoreUid = 0;   // this instance on the clip board (kept in the state)
    int64_t scoreRank = 0;   // its place in the score: lower is higher up
    std::set<uint64_t> hiddenStaves; // other tracks this window doesn't show
    std::vector<uint64_t> staffOrder; // this window's own order of the staves (empty = track order)
    void setStaffOrder (std::vector<uint64_t> order) { staffOrder = std::move (order); cacheState(); }
    void moveStaff (uint64_t uid, int64_t rank);
    void setStaffHidden (uint64_t uid, bool hidden);
    std::function<void (int clip)> onRemoteEdit; // another window changed one of our clips
    // Send a copy of a clip to another instance; it arrives there as a new clip at the end.
    void sendClip (uint64_t toUid, const staffpaper::Clip& clip);
    std::function<void()> onClipReceived;        // a clip another window sent us was added (or our clip list changed)
    // Another track's clip list, changed in this window: it takes these clips (and song clip and launch quantize).
    void sendClipList (uint64_t toUid, const staffpaper::Project& changed);
    // Play, stop or take back a cue on another track's clip (by its id), as if pressed in that track's window.
    void launchOther (uint64_t uid, uint32_t clipId, bool start);
    void stopOther (uint64_t uid) { bus.requestSeek (uid, ClipBus::kStopClips); }
    void cancelCueOther (uint64_t uid) { bus.requestSeek (uid, ClipBus::kCancelCue); }
    void songOther (uint64_t uid) { bus.requestSeek (uid, ClipBus::kBackToSong); }
    // this track's settings, and another track's, changed in this window (the newest one wins)
    TrackSettings settings() const;
    void applySettings (const TrackSettings&);
    void sendSettings (uint64_t toUid, const TrackSettings&);
    // a clip list for that track is still on its way (its clip edits wait for it, so the clip numbers agree)
    bool sendingClipsTo (uint64_t uid) const
    {
        for (const auto& o : outbox) if (o.uid == uid && o.code == kClipsMail) return true;
        return false;
    }
    std::function<void()> onScoreOrder;          // another window moved our staff

    // Called on the message thread when the host loaded a new state.
    std::function<void()> onProjectReplaced;

private:
    struct Outgoing { uint64_t uid; int code; std::string text; };
    std::deque<Outgoing> outbox; // clips waiting for a free mailbox
    struct PlaySet
    {
        std::vector<staffpaper::Sequence> sequences; // one per clip
        std::vector<double> lengthBeats;
        // its loop brackets that are on (staffpaper::playBrackets: beats in what the clip plays, in order): passes
        // (0 = on and on), direction (Backwards = against the way the clip goes there), and the notes of the passes
        // that go against it. "Backwards" in the audio code below means against the clip's way.
        struct Bracket
        {
            double start = 0, end = 0;
            int passes = 0;
            staffpaper::PlayDirection direction = staffpaper::PlayDirection::Forward;
            staffpaper::Sequence reversed;
            uint32_t id = 0;
            std::vector<double> goTo; // after its passes, each time it is done: a beat, -1 on past it, -2 stop (empty = on)
        };
        std::vector<std::vector<Bracket>> brackets;
        std::vector<double> forwardBeats;              // how much of the clip goes forwards
        std::vector<staffpaper::PlayDirection> direction; // the clip's own direction
        std::vector<bool> loop;                // its notes repeat (a custom loop too)
        std::vector<double> plays;             // how long it plays until its end counts (all its passes), 0 = on and on
        std::vector<double> passBeats;         // one pass (ping-pong: one way)
        std::vector<std::vector<int>> goTo;    // Next: the clip to go to on each pass (empty = no Next)
        int songClip = -1;
        int selectedClip = 0;  // the clip shown: what the own transport plays when nothing is launched
        double offsetBars = 0;
        bool sync = true;
        bool cueOnly = false;  // synced: Bitwig's Play starts only launched (cued) clips, not the song clip
    };
    std::atomic<PlaySet*> current { nullptr };
    std::array<std::unique_ptr<PlaySet>, 16> keepAlive; // recent sets stay valid for the audio thread
    size_t keepIndex = 0;

    staffpaper::Scheduler scheduler;
    juce::MidiBuffer out;
    double sampleRate = 44100.0;

    // launcher state (audio thread)
    std::atomic<int> launchRequest { -3 }; // -4 cancel a cue, -3 none, -2 back to song, -1 stop, >= 0 clip
    std::atomic<bool> launchStart { false }; // the launch came from a clip's play button
    std::array<uint16_t, 1024> passes {};    // how often each clip has ended since it was launched by hand
    bool autoPending = false;                // the waiting launch is a Next clip going on (or a Once clip stopping)
    std::atomic<int> clipMove { -1 };      // from * 65536 + to, -1 none
    int activeClip = -1;      // -1 = song mode
    bool stopped = false;
    double clipStartBeat = 0;
    int pendingClip = -3;
    double pendingAt = 0;
    bool pendingOnPlay = false; // cued while stopped: starts where playback starts
    bool wasPlaying = false;
    // loop brackets (audio thread): going forwards, the clip's position is beat - start - loopShift;
    // a pass that goes backwards plays the bracket [revFrom, revTo) back to front from host beat revStart
    double loopShift = 0;
    int loopPassesDone = 0;
    double loopCounted = -1;   // the start of the bracket whose passes loopPassesDone counts
    bool revActive = false;
    double revStart = 0, revFrom = 0, revTo = 0;
    double revCredit = 0;      // beats a backwards pass has already added to a clip end that waits (pendingAt)
    double cycleBeats = 0;     // the whole rounds of a looping clip before the one it is in (a custom loop counts them)
    double loopGuard = -1;     // a bracket point right here was just dealt with (clip beats): not again
    // the clip that played in the last block and which way it went: changed while it plays, it goes on from the
    // same place in the music
    int dirClip = -1;
    staffpaper::PlayDirection dirWas = staffpaper::PlayDirection::Forward;
    double dirLen = 0, dirForward = 0;
    bool dirLoop = false;        // and whether it looped
    void resetLoops() { loopShift = 0; cycleBeats = 0; loopPassesDone = 0; loopCounted = -1; revActive = false; revCredit = 0; loopGuard = -1; loopTimes.fill ({}); }
    std::array<std::pair<uint32_t, int>, 64> loopTimes {}; // how often each bracket was done (its id + 1), since the clip started

    // own transport
    std::atomic<bool> rewindRequest { false };
    std::atomic<double> seekRequest { -1.0 };
    uint32_t transportGen = 0;
    bool allPlaying = false;   // the last All play / All stop command (published with transportGen)
    double allPlayAtMs = -1;   // and when its tracks start (-1: at the next step of what plays)
    // the clock: the first start anywhere starts at once and starts it; later starts wait for its next step
    std::atomic<double> startRequest { -2.0 };   // -3 cancel, -2 none, -1 start on the clock, >= 0 start then (ms)
    std::atomic<double> clockOriginMs { -1.0 };  // this track's own transport running: when its clock started
    std::atomic<double> sharedOriginMs { -1.0 };
    std::atomic<double> runStartMs { -1.0 };     // playing: when it started (ClipBus::clockMs)
    bool leaderWasRunning = false;               // the track this one follows, at the last timer tick // the other unsynced tracks' clock (-1: none of them plays)
    double pendingStartMs = -1;  // audio thread: when this track starts
    int pendingStartClip = -3;   // with this clip (-3: the clip shown, or the cued one)
    double gridBeat = 0;         // beats since the clock started, at this track's tempo
    bool anythingPlays() const;
    bool genAdopted = false;   // the first look at the board takes its newest command without acting on it
    void allCommand (bool play);
    void applyAll (bool play, double atMs = -1);
    void launchLinked (int index, bool start);
    double ownBeat = 0;

    std::array<std::atomic<uint32_t>, 4> held {};

    // audition notes: a small lock-free queue, then note-offs counted down in samples
    struct AuditionNote { int note = 0, channel = 1; };
    static constexpr int kAuditionQueue = 128;
    juce::AbstractFifo auditionFifo { kAuditionQueue };
    std::array<AuditionNote, kAuditionQueue> auditionQueue {};
    std::array<AuditionNote, 32> auditionSounding {};
    int auditionCount = 0;
    int auditionSamplesLeft = 0;
    std::atomic<bool> midiThru { false };

    bool projectDirty = true;
    void timerCallback() override;
    void publishProject();
    void cacheState();

    juce::CriticalSection stateLock;
    juce::String cachedState;
    void applyState (const juce::String& xmlText);

    template <typename Sample>
    void process (juce::AudioBuffer<Sample>&, juce::MidiBuffer&);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StaffPaperProcessor)
};
