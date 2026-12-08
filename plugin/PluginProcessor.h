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

    void launchClip (int index); // queue a clip on the launcher
    void clipMoved (int from, int to) { clipMove.store (from * 65536 + to); } // a clip moved in the strip: what plays follows it
    void stopClips();            // queue stop
    void returnToSong();         // back to the song clip following Bitwig's timeline

    // own transport (sync off)
    // Play and Stop start and stop every unsynced instance together (each at its own tempo).
    void ownPlay() { ownTransport (true); }
    void ownStop() { ownTransport (false); }
    void ownRewind() { rewindRequest.store (true); }
    // this track alone starts or stops (the other unsynced tracks don't follow)
    void togglePlayAlone() { ownPlaying.store (! ownPlaying.load()); }
    // Move the own playhead to a performance tick in the clip it is showing (sync off only).
    void seekTo (double tick) { seekRequest.store (std::max (0.0, tick)); }
    std::atomic<double> ownTempo { 120.0 };

    // ---- status for the UI (written by the audio thread)
    std::atomic<bool> hostPlaying { false };
    std::atomic<bool> ownPlaying { false };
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
    std::function<void()> onClipReceived;        // a clip another window sent us was added
    std::function<void()> onScoreOrder;          // another window moved our staff

    // Called on the message thread when the host loaded a new state.
    std::function<void()> onProjectReplaced;

private:
    struct Outgoing { uint64_t uid; std::string text; };
    std::deque<Outgoing> outbox; // clips waiting for a free mailbox
    struct PlaySet
    {
        std::vector<staffpaper::Sequence> sequences; // one per clip
        std::vector<double> lengthBeats;
        std::vector<bool> loop;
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
    std::atomic<int> launchRequest { -3 }; // -3 none, -2 back to song, -1 stop, >= 0 clip
    std::atomic<int> clipMove { -1 };      // from * 65536 + to, -1 none
    int activeClip = -1;      // -1 = song mode
    bool stopped = false;
    double clipStartBeat = 0;
    int pendingClip = -3;
    double pendingAt = 0;
    bool pendingOnPlay = false; // cued while stopped: starts where playback starts
    bool wasPlaying = false;

    // own transport
    std::atomic<bool> rewindRequest { false };
    std::atomic<double> seekRequest { -1.0 };
    uint32_t transportGen = 0;
    void ownTransport (bool play);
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
