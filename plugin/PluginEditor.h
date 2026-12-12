#pragma once

#include <array>

#include <juce_audio_processors/juce_audio_processors.h>

#include "ClipView.h"
#include "TrackStrip.h"
#include "HouseLook.h"
#include "PluginProcessor.h"
#include "StaffView.h"
#include "Widgets.h"

#include <map>
#include <set>
#include <memory>

class StaffPaperEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit StaffPaperEditor (StaffPaperProcessor&);
    ~StaffPaperEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void paintOverChildren (juce::Graphics&) override;

    // MIDI files dropped on the window become new clips
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    StaffPaperProcessor& proc;
    std::unique_ptr<staffpaper::Editor> editor;
    int editorClip = -1;
    uint64_t editorUid = 0; // 0: the editor is on one of our clips, else on that track's clip

    HouseLook look;
    StaffView staff;
    ClipView clips;

    // header: the clip's name and clip actions; window buttons on the right
    struct ClipTitle : public juce::Component
    {
        juce::String number, name;
        juce::Colour colour, ink, muted;
        std::function<void()> onClick;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override { if (onClick) onClick(); }
    } title;
    IconButton newClip { Icon::Plus }, dupClip { Icon::Duplicate }, delClip { Icon::Trash };
    IconButton splitMeasureClip { Icon::SplitStart }, splitClip { Icon::SplitClip }, splitEndClip { Icon::SplitEnd };
    IconButton undoButton { Icon::Undo }, redoButton { Icon::Redo };
    IconButton hearButton { Icon::Speaker }, hearMoveButton { Icon::Speaker };
    IconButton importButton { Icon::Import }, exportButton { Icon::Export }, dragButton { Icon::Drag };
    IconButton commandsButton { Icon::Keyboard }, settingsButton { Icon::Sliders };
    IconButton zoomOut { Icon::ZoomOut }, zoomIn { Icon::ZoomIn }, themeButton { Icon::Sun }, colourButton { Icon::None, "1" };

    // launcher row (right side): sync and transport
    IconButton tempoSync { Icon::Metronome }, meterSync, cueButton { Icon::Clip };
    IconButton playButton { Icon::Play }, stopButton { Icon::Stop };
    IconButton loopButton { Icon::Loop }; // the loop bracket of the clip shown: on or off
    juce::Slider tempoSlider;

    // main toolbar
    IconButton entryTool { Icon::Pencil }, selectTool { Icon::Arrow }, staffTool { Icon::Staff };
    IconButton customButton { Icon::Custom }; // Graham's own button bars (presets), beside the tools; right-click picks one
    bool customShown = false;              // the palette row shows the custom bar (the mouse keeps the tool's way)
    // A bar longer than the row shows the buttons that fit; unlocked, a drag sideways scrolls it a whole button
    // at a time (the buttons don't act while unlocked)
    IconButton customLock { Icon::Lock };
    bool customUnlocked = false;
    int customScroll = 0, customFits = 0;
    struct DragStrip : public juce::Component
    {
        std::function<void (int dx, bool start)> onDrag;
        void mouseDown (const juce::MouseEvent&) override { if (onDrag) onDrag (0, true); }
        void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getDistanceFromDragStartX(), false); }
    };
    DragStrip customDrag;
    int customDragFrom = 0, customStep = 44;
    IconButton insertButton { Icon::Insert };
    IconButton frameButton { Icon::None, "esc" }; // leave the entry frame, or go back into the last measure
    IconButton layerButtons[staffpaper::kLayers];
    juce::Label layerCaption;
    IconButton clefButton, grandStaffButton { Icon::GrandStaff };
    IconButton keySync { Icon::Lock };
    IconButton scoreButton { Icon::Bars };
    IconButton staffUpButton { Icon::StaffUp }, staffDownButton { Icon::StaffDown };
    IconButton gridButton { Icon::GridValue }; // the grid size, for every tool: snapping and Lengthen/Shorten
    void showGridMenu();
    void setGridSize (int g);
    IconButton tonicButton; // shows the tonic; its menu sets tonicBox
    juce::ComboBox tonicBox, scaleBox; // the key from a measure: tonic and scale (major, minor, church modes)
    int keyMeasure() const;            // the picked key change, else the measure at the insertion bar or selection
    void applyKeyFromBoxes();

    // palettes: a row of tabs, and the open palette's buttons beside them
    struct PaletteItem
    {
        staffpaper::Command cmd;
        int arg;
        juce::String text, glyph;
        float glyphSize, glyphY;
        Icon icon;
        juce::String tip;
        Icon badge = Icon::None;
        int staffLine = -1; // glyph drawn on five staff lines (clefs, time signatures)
        juce::String restGlyph; // a duration: the rest picture shown while the rest switch is on
        bool restSwitch = false; // the rest switch itself (durations then enter rests)
        bool extra = false; // not in the basic palettes: added to a custom bar from the shortcut list
    };
    struct Palette
    {
        juce::String name;
        PaletteItem tab; // the tab's own picture
        std::vector<PaletteItem> items;
        int tools; // which tools show it: 1 Entry, 2 Select, 4 Staff
    };
    bool paletteForTool (int index) const;
    int firstPaletteFor (int tool) const;
    static std::unique_ptr<IconButton> makeButton (const PaletteItem&);
    std::array<int, 3> lastPalette { -1, -1, -1 }; // the palette last open with each tool
    std::vector<Palette> palettes;
    std::vector<std::unique_ptr<IconButton>> paletteTabs, paletteButtons;
    int openPalette = 0;
    bool restEntry = false; // the notes palette's rest switch: the duration buttons enter rests

    // Every button there is, with the palette it lives in. Palette buttons show unless hidden; spare buttons
    // (commands with a picture but no palette of their own) show in "my buttons" once added. The choices are
    // made in the shortcut list and shared by every instance (a file beside the key map).
    // home: the palette a basic button sits in; extras (home -1) show only in custom tabs
    struct CatalogueItem { PaletteItem item; int home; bool spare; };
    std::vector<CatalogueItem> catalogue;
    std::set<juce::String> buttonsHidden; // basic buttons taken out of their palette
    // Graham's own tabs, as many as he likes: a name (empty: the custom picture) and the buttons in his order
    struct CustomTab { juce::String name; std::vector<juce::String> keys; };
    std::vector<CustomTab> customTabs;
    int lastCustom = 0;      // the custom tab a click in the shortcut list adds to
    int fixedPalettes = 0;   // palettes before the custom bar
    int staffPalette = -1;   // the staff tab: shows the clef, key and grand staff controls
    juce::int64 buttonsFileTime = 0;
    juce::TextEditor tabNameEditor;
    int renamingTab = -1;
    juce::uint32 lastTabClick = 0;
    void rebuildTabs();
    void tabClicked (int index);
    void showCustomMenu();
    void showPassesWindow (int now, std::function<void (int)> set); // any number of passes for a loop bracket or clip
    void setCustomShown (bool on);
    int customPalette() const { return fixedPalettes; }
    void startTabRename (int custom);
    void finishTabRename (bool keep);
    int customIndexOf (int palette) const { return palette == fixedPalettes && ! customTabs.empty() ? juce::jlimit (0, (int) customTabs.size() - 1, lastCustom) : -1; }
public:
    static juce::String buttonKey (staffpaper::Command, int arg);
    const CatalogueItem* catalogueItem (staffpaper::Command, int arg) const;
    bool buttonShown (const CatalogueItem&) const;
    void toggleButton (staffpaper::Command, int arg);
    void showButtonMenu (staffpaper::Command, int arg, std::function<void()> done);
    std::vector<int> pictureArgs (staffpaper::Command) const;
    std::unique_ptr<IconButton> pictureFor (staffpaper::Command, int arg) const;
private:
    juce::File buttonsFile() const;
    void loadButtonChoices();
    void saveButtonChoices();
    bool paletteHasButtons (int index) const;
    std::vector<int> separators; // x positions of the group lines in the toolbars

    // status bar
    juce::String lastKey, lastCommand;
    // the hint line at the bottom left: the name and shortcut of the control under the pointer
    juce::String hint;
    void updateHint();
    juce::String notice; // a one-off message (e.g. after a drop), cleared by the next key
    bool dropHover = false;
    int importMidiFile (const juce::File&); // clips added

    // overlays
    std::unique_ptr<juce::Component> overlay;

    std::unique_ptr<juce::FileChooser> chooser;

    // ---- the full score: other tracks' staves, and editing another track's clip here
    struct PeerProject
    {
        uint32_t gen = 0;
        staffpaper::Project project;
        bool ok = false;
    };
    std::map<uint64_t, PeerProject> peerProjects;
    std::vector<ClipBus::Peer> peerList;
    TrackStrip tracks; // the small numbered track buttons above the clips
    void updateTrackStrip();
    struct Remote
    {
        bool active = false;
        uint64_t uid = 0;     // the track whose clip we are editing
        int clip = 0;
        juce::String label, clipName;
        staffpaper::Score score; // our copy; every edit is sent to its track
        std::string sent;
        bool pending = false;
        int64_t lastSend = 0;
        uint32_t seenGen = 0;
    } remote;
    juce::String othersSignature;
    void updateClipStrip();
    bool panelsDark = true;
    uint64_t stripUid = 0;
    uint32_t stripGen = 0;
    int stripClip = -1;
    juce::Colour stripColour;
    int timerTicks = 0;
    int pendingForeignSelect = -1; // a clip added to the other track's strip, to show once its list is sent

    staffpaper::Score& shownScore();
    juce::String ownLabel() const;
    static int shownClipOf (const staffpaper::Project&, const ClipBus::Status&);
    void refreshPeers();
    void refreshOthers (bool force = false);
    void editTrack (uint64_t uid, int clip);
    void editOwnTrack();
    void sendRemote();
    void showStaffMenu (uint64_t key, juce::Rectangle<int> area);
    void showTracksMenu();
    struct Row { uint64_t key; juce::String label; int64_t rank; };
    std::vector<Row> scoreRows() const; // every track, top to bottom in this window's order
    // Track order = the order the tracks were added (oldest first); this window may have its own order.
    int64_t displayRank (uint64_t key, int64_t rank) const;
    juce::String trackLabel (uint64_t key, const juce::String& name) const; // the DAW's name, else "Track n"
    void moveStaff (uint64_t key, int dir);
    void resetStaffOrder();

    void bindEditor();
    void selectClip (int index);
    void edited();
    void applyTheme();
    juce::Colour accentColour() const;
    void refreshToolbar();
    void showCommandsWindow();
    void showSettings();
    // A track's colour and selection colour (any track: this window's own or another): uid 0 = the track shown here.
    void showColourMenu (uint64_t uid = 0, juce::Rectangle<int> screenArea = {});
    void refreshColourButton(); // the colour button shows the colour of the track shown here
    // Any track's sync to Bitwig (this window's own or another's), set from here.
    bool trackSynced (uint64_t uid) const;
    void setTrackSynced (uint64_t uid, bool synced);
    // the settings of the track shown here (this window's own, or the other track being edited here)
    TrackSettings shownSettings() const { return settingsOf (remote.active ? remote.uid : proc.scoreUid); }
    void changeShownSettings (const std::function<void (TrackSettings&)>& change) { changeSettings (remote.active ? remote.uid : proc.scoreUid, change); }
    // any track's settings (this window's own, or another track's)
    TrackSettings settingsOf (uint64_t uid) const;
    void changeSettings (uint64_t uid, const std::function<void (TrackSettings&)>& change);
    // following another track: its tempo and play / stop
    uint64_t leaderOf (uint64_t uid) const { return settingsOf (uid).follow; }
    void setLeader (uint64_t uid, uint64_t leader);
    bool wouldCircle (uint64_t uid, uint64_t leader) const;
    // the loop bracket of a track's clip in this view (the one shown, or the one its staff shows)
    const staffpaper::Score* loopScore (uint64_t key, int& shift) const;
    juce::String loopHint (StaffView::LoopPart, const StaffView::LoopBracket*) const; // the hint line over a bracket and its buttons
    void runLoopCommand (staffpaper::Command);
    void changeLoop (uint64_t key, const std::function<void (staffpaper::Score&)>& change);
    void toggleLoop (uint64_t key);       // the loop button: the bracket at the insertion bar on/off, else a new one
    void addLoop (uint64_t key);          // a new bracket: over the selection, else 4 measures from the insertion bar
    void showLoopMenu (uint64_t key, int index, juce::Rectangle<int> screenArea); // one bracket's menu
    void showLoopMenu (uint64_t key, juce::Rectangle<int> screenArea);            // all of them
    void addBracketItems (juce::PopupMenu& m, uint64_t key, int index);
    void addLoopItems (juce::PopupMenu& m, uint64_t key);
    // a track's numbered colours: picked in the colour panel or the settings, 0 = automatic (from the track's own)
    enum class ColourOf { Track, Selection, Playhead, Loop };
    int colourNumberOf (uint64_t key) const;               // the track's own
    int pickedColour (uint64_t key, ColourOf what) const;  // as picked, 0 = automatic
    int shownColour (uint64_t key, ColourOf what) const;   // as drawn
    void pickColour (uint64_t key, ColourOf what, int n);
    std::function<juce::String (int)> coloursTaken (uint64_t key); // which other track has a colour
    staffpaper::Clef clefTarget (juce::String& where);
    void showClefMenu();
    void showOverflowWindow();
    void showMoveLayersWindow();
    void showMeterWindow();
    void moveNotesToNextTrack (bool up);
    std::optional<uint64_t> neighbourTrack (bool up) const;
    void showDeleteWindow();
    void showKeyMenu();
    void setTool (int tool);         // 0 Entry, 1 Select, 2 Staff
    void moveToNextTrack (bool up); // Shift+Up/Down past this track's own staves
    void buildPalettes();
    void showPalette (int index);
    juce::String keysFor (staffpaper::Command, int arg) const;
    juce::String tipFor (const juce::String& what, staffpaper::Command, int arg = 0) const;
    void runCommand (staffpaper::Command, int arg = 0);
    void exportMusicXml();
    bool exportAsMxl = false;
    void exportMidi();
    void sendClipTo (int clip, uint64_t toUid, bool move);
    void showFileMenu();
    void splitCurrentClip (int measureEdge); // -1 start of the measure, 0 at the insertion bar, +1 end of the measure
    void chooseImport();
    int importMusicXmlFile (const juce::File&); // clips added
    int addImportedClips (std::vector<staffpaper::Clip>); // clips added here
    juce::String importNote;
    void reportImport (int added, int failed, const juce::String& extra = {});
    void startMidiDrag (int clipIndex);
    juce::File writeMidiFile (int clipIndex); // a clip of the track shown here (ours, or the one edited here)
    staffpaper::Project shownProject() const; // the clips of the track shown here, with the edits made here
    int shownClip() const;
    void timerCallback() override;
    double writtenTickFromPerformance (int clip, double tick) const;
    static double writtenTick (const staffpaper::Score&, double tick);
    static double performanceTick (const staffpaper::Score&, double written); // its first time through
    // the playheads: one per track in the view, each in its own colour and at its own timing
    struct ShownTrack { int clip = 0; int shift = 0; juce::Colour colour; }; // their measure = ours + shift
    std::map<uint64_t, ShownTrack> shownTracks;
    void updatePlayheads();
    void movePlayhead (uint64_t key, double viewTick);
    const staffpaper::Score* trackScore (uint64_t key, int clip) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StaffPaperEditor)
};
