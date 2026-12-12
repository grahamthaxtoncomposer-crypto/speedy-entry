// The clip strip: the clips laid out left to right like Bitwig's launcher
// slots, with a stop button, the "song" clip that follows the timeline,
// launch quantize, and a slot for a new clip.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "staffpaper/Project.h"
#include "Widgets.h"
#include "CustomLoopMenu.h"

#include <functional>

class ClipView : public juce::Component, private juce::TextEditor::Listener
{
public:
    struct Theme
    {
        juce::Colour bg, slot, text, dim, line, trackColour, playing;
    };

    ClipView (staffpaper::Project& project);

    void setTheme (const Theme& t) { theme = t; repaint(); }
    void setStatus (int playing, int queued, bool hostPlaying, double playingProgress);

    std::function<void (int, bool start)> onLaunch; // clip index; start = its play button (starts a stopped track)
    std::function<void()> onStop;           // stop the launched clip
    std::function<void()> onCancelCue;      // a cued clip is not launched after all
    std::function<void()> onSong;
    std::function<void (int)> onSelect;     // show the clip in the staff view
    std::function<void()> onProjectEdited;  // structure changed (add, delete, rename...)
    std::function<void (int, const juce::MouseEvent&)> onDragOut; // drag a clip as MIDI (out of the strip)
    std::function<void (int from, int to)> onClipMoved;           // a clip was dragged to another place in the strip
    // the other open instances a clip can be sent to (id, name), and sending one (move = take it away here)
    std::function<std::vector<std::pair<uint64_t, juce::String>>()> sendTargets;
    std::function<void (int clip, uint64_t toUid, bool move)> onSendTo;
    AskPasses askPasses; // the window for any number of passes
    // the clips of the other open instances that a clip can be linked to
    struct LinkTrack
    {
        uint64_t uid;
        juce::String name;
        std::vector<std::pair<uint32_t, juce::String>> clips; // id, name
    };
    std::function<std::vector<LinkTrack>()> linkTargets;
    static juce::String nameOf (const staffpaper::Project&, int i); // the clip's own name, or "Clip n"

    // The colour a clip is drawn in: its own, or the track's when it follows the track.
    juce::Colour clipColour (int i) const;
    void scrollToSelected();
    // Show another track's clips (nullptr = our own again). selected = the clip edited there.
    void showForeign (const staffpaper::Project* p, int selected, juce::Colour trackColour);
    bool showingForeign() const { return foreign; }
    std::function<void (int)> onSelectForeign; // a click on one of those clips
    std::function<void (const staffpaper::Project&)> onForeignEdited; // those clips were changed here
    int rightReserve = 0; // room on the right for the window's own buttons

    // clip actions (also used by the window's buttons)
    void addClip();
    void duplicateClip (int i);
    void deleteClip (int i);
    void moveClip (int from, int to); // to = its index afterwards
    void toggleLoop (int i);
    void setMode (int i, staffpaper::PlayMode, staffpaper::PlayDirection = staffpaper::PlayDirection::Forward);
    void cycleMode (int i); // Loop, Loop backwards, Loop ping-pong, Once, Next, Custom
    void startRename (int i);
    // The name to show: the clip's own, or "Clip n".
    juce::String displayName (int i) const;
    bool hasOwnName (int i) const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    staffpaper::Project& ownProject;
    staffpaper::Project* prj;          // the clips shown: our own, or the edited track's copy
    staffpaper::Project foreignCopy;
    bool foreign = false;
    juce::Colour foreignColour;
    Theme theme;
    int playing = -1, queued = -2;
    bool hostPlaying = false;
    double progress = 0;
    int dragFrom = -1;
    bool dragStarted = false; // dragged out of the strip as MIDI
    bool wasShown = false;    // the clip pressed was already the one shown: a click cues it
    int cuedByClick = -1;     // the clip the last click cued (a double-click to rename takes it back)
    bool reordering = false;  // dragged along the strip: dropAt = the gap it goes into (0..size)
    int dropAt = -1, dragX = 0;
    int gapAt (int x) const;
    static constexpr int kHoldMs = 300; // how long a clip is held before it can be moved
    float scroll = 0;

    int hover = -1;
    bool hoverPlay = false, hoverMode = false; // the mouse is on the hovered clip's play button / play mode
    int renaming = -1;
    IconButton song { Icon::None, "SONG" }, quantize { Icon::GridValue, "Q" };
    juce::TextEditor nameEditor;

    static constexpr int kSlot = 58, kGap = 4, kPad = 6;
    juce::Rectangle<int> slotsArea() const;
    juce::Rectangle<int> slotArea (int i) const; // i >= size() are empty slots
    juce::Rectangle<int> launchButton (int i) const;
    juce::Rectangle<int> modeButton (int i) const;   // the play mode picture (and its arrows), bottom right
    int slotAt (juce::Point<int>) const; // -1 = none; >= size() = an empty slot
    int visibleSlots() const;
    void showClipMenu (int i);
    void showQuantizeMenu();
    void finishRename (bool keep);
    void changed();        // the clips shown were changed: tell their track
    void selectSlot (int); // show a clip (ours, or the other track's)
    void textEditorReturnKeyPressed (juce::TextEditor&) override { finishRename (true); }
    void textEditorEscapeKeyPressed (juce::TextEditor&) override { finishRename (false); }
    void textEditorFocusLost (juce::TextEditor&) override { finishRename (true); }
};
